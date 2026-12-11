/*
 * Keep the 32 MHz crystal oscillator (HFXO) on at all times.
 *
 * On USB power the USB driver keeps the HFXO on. On battery the BLE
 * controller stops it between radio events and starts it again before
 * the next one. If the crystal starts more slowly than the controller
 * expects, the keyboard misses connection events and the host reports
 * a supervision timeout. This file tests that hypothesis.
 */

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/sys/onoff.h>
#include <zephyr/drivers/clock_control.h>
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(chocofly_hfxo, LOG_LEVEL_INF);

static struct onoff_client hfxo_cli;

static int hfxo_always_on(void) {
    struct onoff_manager *mgr =
        z_nrf_clock_control_get_onoff((clock_control_subsys_t)CLOCK_CONTROL_NRF_SUBSYS_HF);

    if (mgr == NULL) {
        return -ENODEV;
    }

    sys_notify_init_spinwait(&hfxo_cli.notify);
    int err = onoff_request(mgr, &hfxo_cli);
    if (err < 0) {
        LOG_ERR("HFXO request failed: %d", err);
        return err;
    }

    LOG_INF("HFXO kept on");
    return 0;
}

SYS_INIT(hfxo_always_on, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
