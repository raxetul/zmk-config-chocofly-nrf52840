/*
 * Host OS detection on USB enumeration.
 *
 * The keyboard reads every SETUP packet on EP0 through a linker wrap of
 * usb_dc_ep_read(). It counts the wLength values of GET_DESCRIPTOR(STRING)
 * requests. Apple hosts probe the 2-byte string header (wLength 2); Linux
 * asks only with wLength 255; Windows adds a wLength 4 language probe.
 * Rule: Apple = (any wLength 2) and (no wLength 4). Some time after the host configures
 * the keyboard, the module selects the base layer:
 *
 *   Apple pattern  -> CONFIG_CHOCOFLY_OS_DETECT_MAC_LAYER
 *   anything else  -> CONFIG_CHOCOFLY_OS_DETECT_OTHER_LAYER
 *
 * The layer stays until the USB state leaves HID (unplug / host gone).
 * If no SET_CONFIGURATION was seen (e.g. a powered hub with no computer
 * upstream), the module does nothing.
 */

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/drivers/usb/usb_dc.h>

#include <zmk/event_manager.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/usb.h>
#include <zmk/keymap.h>

LOG_MODULE_REGISTER(chocofly_os_detect, CONFIG_ZMK_LOG_LEVEL);

#define EP0_OUT 0x00
#define SETUP_LEN 8

#define REQ_TYPE_STD_DEV_IN 0x80
#define REQ_TYPE_STD_DEV_OUT 0x00
#define REQ_SET_ADDRESS 0x05
#define REQ_GET_DESCRIPTOR 0x06
#define REQ_SET_CONFIGURATION 0x09
#define DESC_TYPE_STRING 0x03

static atomic_t cnt_str;  /* all GET_DESCRIPTOR(STRING) requests */
static atomic_t cnt_02;   /* ... with wLength == 2   */
static atomic_t cnt_04;   /* ... with wLength == 4   */
static atomic_t cnt_ff;   /* ... with wLength == 255 */
static atomic_t configured; /* SET_CONFIGURATION(!=0) seen in this enumeration */
static atomic_t decided;    /* layer already selected for this enumeration */

/* Sequence of string-request wLength values, for the diagnostic log. */
#define SEQ_MAX 16
static uint16_t seq[SEQ_MAX];
static atomic_t seq_n;

static const char *last_result = "pending";

static void reset_counters(void) {
    atomic_clear(&seq_n);
    atomic_clear(&cnt_str);
    atomic_clear(&cnt_02);
    atomic_clear(&cnt_04);
    atomic_clear(&cnt_ff);
    atomic_clear(&configured);
    atomic_clear(&decided);
}

static void observe_setup(const uint8_t *b) {
    const uint8_t bm_request_type = b[0];
    const uint8_t b_request = b[1];
    const uint16_t w_value = sys_get_le16(&b[2]);
    const uint16_t w_length = sys_get_le16(&b[6]);

    if (bm_request_type == REQ_TYPE_STD_DEV_OUT && b_request == REQ_SET_ADDRESS) {
        /* A new enumeration starts. Strings come after SET_ADDRESS. */
        reset_counters();
        LOG_DBG("SET_ADDRESS %u: new enumeration, counters cleared", w_value);
        return;
    }

    if (bm_request_type == REQ_TYPE_STD_DEV_OUT && b_request == REQ_SET_CONFIGURATION &&
        w_value != 0) {
        atomic_set(&configured, 1);
        LOG_DBG("SET_CONFIGURATION %u", w_value);
        return;
    }

    if (bm_request_type == REQ_TYPE_STD_DEV_IN && b_request == REQ_GET_DESCRIPTOR &&
        (w_value >> 8) == DESC_TYPE_STRING) {
        atomic_inc(&cnt_str);
        const atomic_val_t i = atomic_inc(&seq_n);
        if (i < SEQ_MAX) {
            seq[i] = w_length;
        }
        if (w_length == 0x02) {
            atomic_inc(&cnt_02);
        } else if (w_length == 0x04) {
            atomic_inc(&cnt_04);
        } else if (w_length == 0xFF) {
            atomic_inc(&cnt_ff);
        }
        LOG_DBG("GET_DESCRIPTOR STRING idx=%u wIndex=0x%04x wLength=%u", w_value & 0xFF,
                sys_get_le16(&b[4]), w_length);
    }
}

/* Linker wrap: -Wl,--wrap=usb_dc_ep_read (see CMakeLists.txt). */
int __real_usb_dc_ep_read(uint8_t ep, uint8_t *const data, const uint32_t max_data_len,
                          uint32_t *const read_bytes);

int __wrap_usb_dc_ep_read(uint8_t ep, uint8_t *const data, const uint32_t max_data_len,
                          uint32_t *const read_bytes) {
    int ret = __real_usb_dc_ep_read(ep, data, max_data_len, read_bytes);

    if (ret == 0 && ep == EP0_OUT && data != NULL && max_data_len == SETUP_LEN &&
        (read_bytes == NULL || *read_bytes == SETUP_LEN)) {
        observe_setup(data);
    }

    return ret;
}

static void select_layer(bool apple) {
    const uint8_t mac = CONFIG_CHOCOFLY_OS_DETECT_MAC_LAYER;
    const uint8_t other = CONFIG_CHOCOFLY_OS_DETECT_OTHER_LAYER;

    if (apple) {
        zmk_keymap_layer_deactivate(other);
        if (mac != 0) {
            zmk_keymap_layer_activate(mac);
        }
    } else {
        if (mac != 0) {
            zmk_keymap_layer_deactivate(mac);
        }
        zmk_keymap_layer_activate(other);
    }
}

static void revert_layer(void) {
    const uint8_t mac = CONFIG_CHOCOFLY_OS_DETECT_MAC_LAYER;

    zmk_keymap_layer_deactivate(CONFIG_CHOCOFLY_OS_DETECT_OTHER_LAYER);
    if (mac != 0) {
        zmk_keymap_layer_deactivate(mac);
    }
}

static void log_summary(void) {
    char buf[SEQ_MAX * 6 + 1];
    size_t pos = 0;
    const atomic_val_t n = MIN(atomic_get(&seq_n), SEQ_MAX);

    buf[0] = '\0';
    for (atomic_val_t i = 0; i < n && pos < sizeof(buf); i++) {
        pos += snprintk(&buf[pos], sizeof(buf) - pos, "%u ", seq[i]);
    }

    LOG_INF("host OS: %s (configured=%ld strings=%ld w2=%ld w4=%ld w255=%ld seq=[ %s])",
            last_result, (long)atomic_get(&configured), (long)atomic_get(&cnt_str),
            (long)atomic_get(&cnt_02), (long)atomic_get(&cnt_04), (long)atomic_get(&cnt_ff),
            buf);
}

static void decide_work_handler(struct k_work *work) {
    ARG_UNUSED(work);

    if (atomic_get(&decided)) {
        return; /* keep a manual TOG LIN until the next enumeration */
    }

    if (!atomic_get(&configured)) {
        last_result = "no host";
        log_summary();
        return;
    }

    /*
     * Pattern (QMK os_detection, VERIFY with the seq= log line):
     *   Linux/Android: every string request has wLength 255
     *   Windows:       wLength 4 (language probe) and 255
     *   macOS:         two wLength 2 probes, one 255
     *   iOS/iPadOS:    two wLength 2 probes, no 255
     */
    const bool apple = (atomic_get(&cnt_02) > 0) && (atomic_get(&cnt_04) == 0);

    last_result = apple ? "Apple" : "other";
    log_summary();

    select_layer(apple);
    atomic_set(&decided, 1);
}

static K_WORK_DELAYABLE_DEFINE(decide_work, decide_work_handler);

/* Repeat the summary at 5 s, 15 s and 30 s after boot: boot lines are lost
 * before the host opens the log serial port. */
static void report_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(report_work, report_work_handler);
static const uint16_t report_delays_s[] = {10, 15};
static uint8_t report_idx;

static void report_work_handler(struct k_work *work) {
    ARG_UNUSED(work);

    log_summary();
    if (report_idx < ARRAY_SIZE(report_delays_s)) {
        k_work_schedule(&report_work, K_SECONDS(report_delays_s[report_idx++]));
    }
}

static int os_detect_init(void) {
    k_work_schedule(&report_work, K_SECONDS(5));
    return 0;
}

SYS_INIT(os_detect_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);

static int os_detect_listener(const zmk_event_t *eh) {
    const struct zmk_usb_conn_state_changed *ev = as_zmk_usb_conn_state_changed(eh);

    if (ev == NULL) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    if (ev->conn_state == ZMK_USB_CONN_HID) {
        if (!atomic_get(&decided)) {
            k_work_reschedule(&decide_work, K_MSEC(CONFIG_CHOCOFLY_OS_DETECT_DELAY_MS));
        }
    } else {
        /* Unplugged, or power only: back to the default layer. */
        k_work_cancel_delayable(&decide_work);
        if (atomic_get(&decided)) {
            LOG_INF("host gone: back to the default layer");
        }
        atomic_clear(&decided);
        revert_layer();
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(chocofly_os_detect, os_detect_listener);
ZMK_SUBSCRIPTION(chocofly_os_detect, zmk_usb_conn_state_changed);
