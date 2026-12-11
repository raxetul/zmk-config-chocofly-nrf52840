# Bluetooth, battery and encryption

The keyboard works over USB and over Bluetooth LE. It reports its battery level over BLE and accepts only authenticated, encrypted BLE links.

## Settings (`config/chocofly.conf`)

| Kconfig | Value | Effect |
| --- | --- | --- |
| `CONFIG_ZMK_BLE` | `y` | BLE HID keyboard |
| `CONFIG_ZMK_BLE_EXPERIMENTAL_FEATURES` | `y` | ZMK experimental BLE connection and security options |
| `CONFIG_ZMK_BATTERY_REPORTING` | `y` | BLE Battery Service. The host shows the level |
| `CONFIG_ZMK_BLE_PASSKEY_ENTRY` | `y` | Pairing with a 6-digit passkey typed on the keyboard |
| `CONFIG_BT_SMP_SC_ONLY` | not set | With it, macOS closes the link 142 ms after connect (reason `0x13`) and pairing never finishes (tested 2026-12-11) |

## Security level

| Level | Meaning | Allowed |
| --- | --- | --- |
| L1 | no encryption | 🔴 no (HID reports need encryption) |
| L2 | encrypted, unauthenticated (Just Works) | 🟡 only with a host that has no display or keyboard |
| L3 | encrypted, authenticated, legacy pairing | 🟡 only with a host that has no LE Secure Connections |
| L4 | encrypted (AES-CCM), authenticated LE Secure Connections | 🟢 macOS: verified 2026-12-11 (`Security changed … level 4`). Expected with Android, Windows, Linux |

The passkey stops a man-in-the-middle during pairing. Bonded keys are kept for later reconnects.

## Pair a host

```mermaid
sequenceDiagram
    participant You
    participant Host
    participant KB as Keyboard
    You->>KB: hold MO 4, press 1..5 = BT 0..4 (select a free profile)
    You->>Host: Bluetooth settings, select "ER Chocofly"
    Host->>You: show a 6-digit passkey
    You->>KB: type the 6 digits on the number row, then Enter
    KB-->>Host: LE Secure Connections pairing, level 4
```

1. Hold `MO 4` (right thumb) to open `ble_layer`.
2. Press the `1` … `5` keys (`BT 0` … `BT 4`) to select a profile.
3. On the host, open the Bluetooth settings and select **ER Chocofly**.
4. Type the passkey that the host shows on the number row. Type it slowly: the keyboard counts a digit when you release the key. Type a leading `0` too.
5. Press Enter.

To pair the profile again, select it and press `BT_CLR`. Then remove **ER Chocofly** from the host's Bluetooth list and pair again.

## `ble_layer` keys

| Key (hold `MO 4`) | Default-layer key | Binding | Effect |
| --- | --- | --- | --- |
| top row, column 1 | `ESC` | `&bt BT_CLR` | clear the bond of the active profile |
| top row, columns 2–6 | `1` … `5` | `&bt BT_SEL 0` … `4` | select BLE profile 0–4 |
| top row, last column | `BACKSPACE` | `&tog 1` | `TOG LIN`: toggle `linux_layer` by hand |
| 2nd row, column 1 | `TAB` | `&out OUT_TOG` | toggle output between USB and BLE |
| 2nd row, last column | `DEL` | `&bootloader` | reboot into the UF2 bootloader (firmware upload mode), same as a double-tap on reset |

## Upload firmware

1. Hold `MO 4` and press `DEL`. The keyboard reboots into the bootloader.
2. The `NICENANO` drive mounts. Copy the `.uf2` file to it.
3. The keyboard reboots into the new firmware.

## Check the security level

1. Connect USB for the log only, and pair over BLE.
2. Run `cat /dev/cu.usbmodem*` on the Mac.
3. Look for the ZMK `Security changed` line. It must show level 4.

## Drops on battery power (fixed)

On battery power the Mac lost the link every 1–27 s, also with no key pressed.
The Mac log showed "Connection timed out" (`reason 708`). On USB power (charger,
battery switched off) there were 0 drops in 10 min. The cell measured above 4 V.

| Power source | 32 MHz crystal (HFXO) | Drops |
| --- | --- | --- |
| USB power | On all the time (the USB driver holds it) | 0 in 10 min |
| Battery | Stopped and started around each radio event | Many, also at idle |

Hypothesis: the HFXO starts more slowly than the BLE controller expects
(`BT_CTLR_XTAL_THRESHOLD=1500` µs), so the keyboard misses connection events.

Test: `CONFIG_CHOCOFLY_HFXO_ALWAYS_ON=y` ([src/hfxo_on.c](../src/hfxo_on.c)) keeps
the HFXO on at all times. It costs extra battery current.

```mermaid
flowchart LR
    A[Battery only] --> B{HFXO kept on?}
    B -- no --> C[Crystal starts late] --> D[Missed events] --> E[Mac: timeout]
    B -- yes --> F[Events on time] --> G[Link stays up]
```

| Test firmware | Result |
| --- | --- |
| `0f7abaf`, HFXO switched per event | 13 drops in about 4 min, also at idle |
| `259165f`, HFXO always on | 1 drop in 10 min (at the change from USB to battery), 2026-12-11 |

## Limits

- OS detection works only over USB (see [os-detection.md](os-detection.md)). Over BLE the base layer stays layer 0. Use `TOG LIN` on a Linux or Android host.
- When USB is connected, ZMK sends keys over USB. Use `OUT TOG` to send over BLE.
- Hosts that paired before this change must remove the keyboard and pair again.
