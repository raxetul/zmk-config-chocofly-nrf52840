# Host OS detection and base layer

The keyboard finds the host OS each time a host enumerates it over USB, and selects the base layer.

| Host | Layer | Keymap node | Tested |
| --- | --- | --- | --- |
| Apple (macOS, maybe iPadOS) | 0 | `macos_layer` | macOS 🟢 (2026-12-06) |
| Other (Linux, Android, Windows, …) | 1 | `linux_layer` | Android 🟢 (2026-12-06) |
| No host (power only, or a hub with no computer upstream) | 0, no change | — | — |

The layer stays until the USB state leaves HID (unplug, or the host goes away).
`TOG LIN` on `ble_layer` stays a manual override until the next replug.

## Default layer per host

ZMK always keeps layer 0 on. On a non-Apple host the module also turns layer 1 on and keeps it on.
`&mo 2/3/4` turn their layer on only while you hold the key. On release, the keyboard falls back to the base layer of that host.

```mermaid
flowchart BT
    subgraph mac["Apple host"]
        direction BT
        M0["layer 0 macos_layer<br/>BASE: CTRL thumb row, GUI thumb"]
        M2["layer 2 lower_layer (hold &mo 2)"]
        M3["layer 3 raise_layer (hold &mo 3)"]
        M4["layer 4 ble_layer (hold &mo 4)"]
        M0 --> M2 --> M3 --> M4
    end
    subgraph other["Other host (Linux, Android, Windows)"]
        direction BT
        O0["layer 0 macos_layer<br/>always on, fully covered"]
        O1["layer 1 linux_layer<br/>BASE: GUI thumb row, CTRL thumb"]
        O2["layer 2 lower_layer (hold &mo 2)"]
        O3["layer 3 raise_layer (hold &mo 3)"]
        O4["layer 4 ble_layer (hold &mo 4)"]
        O0 --> O1 --> O2 --> O3 --> O4
    end
```

| Key (left hand) | Apple base (layer 0) | Other base (layer 1) |
| --- | --- | --- |
| Bottom row, inner column | `LCTRL` | `LGUI` |
| Thumb, second key | `LGUI` (Cmd) | `LCTRL` |

- The highest active layer with a binding for a key wins.
- An `&trans` key on layers 2–4 falls through to the base layer of the host.
- `raise_layer` has fixed `LG(…)` (GUI) shortcuts. They send GUI on every host.

## Flow

```mermaid
flowchart TD
    A[Power on / plug in] --> B{ZMK USB state}
    B -- NONE / POWERED --> R[Back to layer 0]
    B -- HID --> C[Wait CONFIG_CHOCOFLY_OS_DETECT_DELAY_MS]
    C --> D{SET_CONFIGURATION seen?}
    D -- no --> N[No host: no change]
    D -- yes --> E{"string requests: at least one wLength 2<br/>and no wLength 4?"}
    E -- yes --> M[Apple: layer 0]
    E -- no --> L[Other: activate layer 1]
    M --> H[Hold until unplug]
    L --> H
    H --> R
```

## How it works

```mermaid
sequenceDiagram
    participant Host
    participant Stack as Zephyr USB stack
    participant Wrap as __wrap_usb_dc_ep_read
    participant Mod as os_detect.c
    Host->>Stack: SETUP SET_ADDRESS
    Stack->>Wrap: usb_dc_ep_read(EP0, 8 bytes)
    Wrap->>Mod: clear counters
    Host->>Stack: SETUP GET_DESCRIPTOR(STRING, wLength)
    Stack->>Wrap: usb_dc_ep_read(EP0, 8 bytes)
    Wrap->>Mod: count wLength 2 / 4 / 255
    Host->>Stack: SETUP SET_CONFIGURATION
    Wrap->>Mod: configured = 1
    Stack-->>Mod: zmk_usb_conn_state_changed(HID)
    Mod->>Mod: after delay: decide and set the layer
```

- `CMakeLists.txt` links with `-Wl,--wrap=usb_dc_ep_read`. The module sees each 8-byte EP0 SETUP packet. It does not patch Zephyr or ZMK.
- `SET_ADDRESS` marks a new enumeration and clears the counters.
- The decision runs once per enumeration. A suspend or resume does not run it again.

## Settings

| Kconfig | Default | Meaning |
| --- | --- | --- |
| `CONFIG_CHOCOFLY_OS_DETECT` | `n` (set to `y` in `config/chocofly.conf`) | Enable the module |
| `CONFIG_CHOCOFLY_OS_DETECT_DELAY_MS` | `750` | Time after the HID state before the decision |
| `CONFIG_CHOCOFLY_OS_DETECT_MAC_LAYER` | `0` | Layer for Apple hosts |
| `CONFIG_CHOCOFLY_OS_DETECT_OTHER_LAYER` | `1` | Layer for other hosts |

## Tune the rule

The rule (`at least one wLength 2` and `no wLength 4` = Apple) comes from the QMK `os_detection` method.
The first rule (`no wLength 255`) was wrong: macOS also sends one wLength 255 request.

| Host | wLength 2 | wLength 4 | wLength 255 | Source |
| --- | --- | --- | --- | --- |
| macOS | 3 | 0 | 2 | measured 2026-12-06, `seq=[ 2 18 2 24 2 34 255 255 ]` |
| Linux / Android | 0 | 0 | all | QMK table; Android result 🟢 by key test |
| Windows | — | ≥ 1 | ≥ 2 | QMK table, not tested |
| iOS / iPadOS | 2 | 0 | 0 | QMK table, not tested |

- macOS reads the 2-byte header of each string, then the full string (18, 24, 34 bytes). The 2-byte probe is the Apple marker.
- Both macOS wLength 255 requests are for string index 0 (the language list).

Real hosts can differ. The firmware prints the `host OS:` line again 5 s, 15 s and 30 s after boot,
with the counters and the `seq=[ … ]` list of wLength values, because the boot lines are lost
before the host opens the serial port. To check a host:

1. Build with the `zmk-usb-logging` snippet (already set in `build.yaml`).
2. Connect the keyboard to the host.
3. Open the log serial port within 30 s (macOS: `cat /dev/cu.usbmodem*`; use `cu`, not `tty`, which waits for carrier).
4. Read the `host OS:` line and its `seq=[ … ]` list.
5. If the result is wrong, change the `apple` expression in `decide_work_handler()` in `src/os_detect.c`.
