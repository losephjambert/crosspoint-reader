# Xteink X4 Writer Deck

This firmware turns the Xteink X4 into a two-mode device:

- **Reader** is the normal CrossPoint experience.
- **Writer** is a distraction-free Markdown editor driven by a Bluetooth Low Energy keyboard.

This is deliberately one firmware with two modes, not two independently selectable firmware images. Although the X4's
flash layout has two OTA app slots, they are designed for safe updates and rollback rather than a user-facing boot menu.
Keeping Reader and Writer together preserves CrossPoint's recovery and update path and avoids maintaining two copies of
settings and SD-card state.

## What Writer mode does

- Creates numbered drafts in `/Writer/Draft-001.md` through `/Writer/Draft-999.md` on the microSD card.
- Lists up to 64 Markdown documents from `/Writer`.
- Organizes the Writer library into **Drafts** and **Keyboard** tabs.
- Renames drafts in place while keeping the `.md` extension under Writer's control.
- Edits plain UTF-8 Markdown with a US keyboard layout.
- Supports a 32 KiB safe editing limit per document. Larger files are opened with a warning and are never modified.
- Autosaves after a short idle period, no more often than every 7 seconds while typing, and at least every 30 seconds.
- Writes through a temporary file and backup before replacing the current document. On the next open, an interrupted save
  is recovered from the complete-sized temporary file or backup.
- Keeps BLE disabled until Writer needs it. After BLE has started, leaving Writer restarts the X4 to return all BLE memory
  to Reader mode. This is expected and does not affect the draft on microSD.
- Powers down the e-paper controller's analog and clock rails after each Writer refresh while preserving the fast waveform.

Writer follows the configured automatic-sleep timeout. Button activity and BLE keyboard input reset the inactivity clock,
so continuous typing keeps the editor awake; an untouched draft can sleep normally. On the button-only X4, use the button
labeled **Drafts** to close and save a draft, then use **Reader mode** from the Drafts screen. Writer restarts the X4 after
Bluetooth has been used so Reader regains all BLE memory. On touch-capable devices, the Home gesture provides the same
save-and-return behavior.

The X4 estimates battery percentage from cell voltage rather than a fuel-gauge chip. The firmware caches that estimate for
UI rendering, leaves it unchanged while USB power is raising the cell voltage, and updates it no more than once every five
minutes after the display and foreground work have been quiet for ten seconds. Removing USB power re-seeds the estimate
from the first settled battery-only sample. During that discharge session, each lower settled sample replaces the displayed
estimate directly; higher readings are ignored until the next real recharge. Navigation and charging-voltage recovery
therefore cannot walk the displayed percentage down or up one step per screen.

## Keyboard controls

| Key | Action |
| --- | --- |
| Character keys, Enter, Tab | Insert text; Tab inserts four spaces |
| Arrow keys | Move the cursor |
| Home / End | Start / end of the current line |
| Ctrl+Home / Ctrl+End | Start / end of the document |
| Backspace / Delete | Delete before / after the cursor |
| Caps Lock | Toggle letter case |
| Ctrl+S | Save now |
| Ctrl+N | Save and create a new numbered draft |
| Ctrl+Q or Escape | Save and return to Drafts |

The first version intentionally supports the standard US HID keyboard mapping. Layout-specific dead keys, compose keys,
IME input, mouse reports, rich-text rendering, selecting text, clipboard operations, and undo are not yet implemented.

## First use

1. Insert a writable microSD card.
2. From the CrossPoint home screen, open **Writer**.
3. Move to the **Keyboard** tab, choose the keyboard row, and put the keyboard in pairing mode.
4. Select the keyboard. If a six-digit code appears, type it on the keyboard and press Enter.
5. Return to the **Drafts** tab and choose **New draft**.

The selected keyboard is remembered in `/.writer/keyboard.cfg` on the microSD card. To pair another keyboard, reopen the
Bluetooth keyboard screen and select it from the scan results.

To rename a draft on the button-only X4, highlight it in **Drafts**, hold the button labeled **Open** for one second,
edit the prefilled name, and choose OK. Do not enter a path; Writer keeps every draft in `/Writer` and supplies `.md`
automatically. Empty names, duplicate names, FAT-reserved names, and unsafe filename characters are rejected without
changing the original file.

## Build and verify

The firmware is based on CrossPoint Reader v1.5.0 and pins NimBLE-Arduino 2.5.0. From the repository root:

```bash
pio run -e default
```

The application image is written to `.pio/build/default/firmware.bin`. Before flashing a build you changed yourself, run:

```bash
cmake -S test -B build/test
cmake --build build/test --parallel
ctest --test-dir build/test --output-on-failure
pio check -e default
pio run -e default
```

## Safe X4 install

Do not flash until all of these are true:

- The device is an Xteink X4.
- USB flashing works without the Xteink Unlocker, or the device is a Developer Edition known to remain recoverable.
- The battery is charged, the USB cable carries data, and the microSD contents are backed up.
- You have made and verified a full 16 MB flash backup from this exact device.

> **Do not use the Xteink Unlocker to install this custom Writer build on a USB-locked device.** The Unlocker supports only
> its named official firmware choices. A custom build that fails before OTA is available can leave a re-locked device with
> no USB recovery path.

### 1. Find the serial port

Connect and wake the X4. On macOS it normally appears as `/dev/cu.usbmodem...`; on Linux it is commonly `/dev/ttyACM0`.
Use the exact device path in place of `PORT` below.

### 2. Read the flash twice

Install esptool into an available Python environment:

```bash
python3 -m pip install esptool
python3 -m esptool --chip esp32c3 --port PORT --baud 921600 read-flash 0x0 0x1000000 x4-backup-a.bin
python3 -m esptool --chip esp32c3 --port PORT --baud 921600 read-flash 0x0 0x1000000 x4-backup-b.bin
shasum -a 256 x4-backup-a.bin x4-backup-b.bin
```

Both files must be exactly 16,777,216 bytes and their SHA-256 hashes must match. Keep one copy somewhere outside this
repository. If reading fails or the hashes differ, stop and fix the connection before writing anything.

### 3. Flash only after the backup is verified

The least surprising path is CrossPoint's web flasher:

1. Open <https://crosspointreader.com/#flash-tools> in a Chromium-based browser.
2. Select X4 and **Custom .bin**.
3. Choose `.pio/build/default/firmware.bin`.
4. Keep USB connected until verification completes and the X4 reboots.

Do not flash this branch through its upstream OTA updater: that updater follows official CrossPoint releases and does not
publish Writer builds.

## Recovery

If Writer itself fails, remove the microSD card and copy `/Writer` to a computer before troubleshooting. A draft save may
temporarily leave `.writer.tmp` or `.writer.bak` beside the `.md` file; the firmware normally reconciles those on reopen.

For a bootable, USB-accessible X4, return to the latest official CrossPoint release with the same web flasher. Keep the
full-device backup for recovery of device-specific state. Directly restoring the entire 16 MB dump is a last resort because
it overwrites both app slots, settings, and every flash partition; follow CrossPoint's
[bricked-device recovery guide](./fix-bricked-xteink.md) if normal USB flashing is unavailable.

## Current verification status

Host unit tests, static analysis, and the full ESP32-C3 firmware build cover the software path. A direct-from-Xteink X4
and NuPhy BLE keyboard were used to verify pairing, subscription to five HID input reports, typing, autosave, reopening an
80-byte draft, and the Writer-to-Reader restart path. The editor retained about 30 KB of free heap, and the restart restored
about 119 KB on the home screen. X4 fast refreshes measured about 505 ms, which is a visible typing-latency limitation of
the current full-screen e-paper update path. Automatic sleep from an untouched draft has been verified on hardware; the
panel-rail shutdown and resulting awake-idle drain still need a device run. Sudden-power-loss recovery remains untested on
hardware.
