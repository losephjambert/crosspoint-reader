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
- Optionally backs up the latest Writer snapshot to a dedicated private GitHub repository when a changed Writer session
  closes.
- Keeps BLE disabled until Writer needs it. After BLE has started, leaving Writer restarts the X4 to return all BLE memory
  to Reader mode. This is expected and does not affect the draft on microSD.

Writer prevents automatic sleep while an editor or keyboard-pairing screen is open. On the button-only X4, use the
button labeled **Drafts** to close and save a draft, then use **Reader mode** from the Drafts screen. Writer restarts the
X4 after Bluetooth has been used so Reader regains all BLE memory. On touch-capable devices, the Home gesture provides
the same save-and-return behavior.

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

## Cloud Backup

Cloud Backup protects Writer drafts when both the X4 and its microSD card are lost or destroyed. It is deliberately a
one-way backup, not bidirectional sync:

- The X4 is the normal source of truth.
- A changed Writer session publishes one Git commit to branch `xteink-writer-backup` in a private repository.
- A network failure never prevents a local save or sleep. The Drafts screen shows that backup is still pending.
- Files edited through GitHub are not merged back into the X4.
- Restore is an explicit disaster-recovery action and never overwrites a non-empty `/Writer` directory.

A Writer session starts when Writer opens and ends when you leave Writer for Reader/Home or put the device to sleep.
Moving between **Drafts**, **Keyboard**, pairing, and the editor remains one session. An unchanged session does not turn on
Wi-Fi or create a commit.

### Set up Cloud Backup

Cloud Backup requires firmware built with a GitHub App client ID and installation URL. Official builds may provide the
project App. A self-built firmware without those public identifiers keeps Writer fully local and explains that setup is
unavailable.

Before setup, create a dedicated, initialized private GitHub repository—for example, create a private repository with a
README. Then:

1. Open **Writer > Drafts > Cloud backup**, or **Settings > System > Cloud backup**.
2. Choose **Install GitHub App**, scan the QR code, and grant the App access to only that dedicated repository.
3. Choose **Connect GitHub**, review the on-device privacy warning, connect to Wi-Fi, scan GitHub's device-flow QR code,
   and enter the code shown on the X4.
4. Select the private repository. The X4 immediately stages the initial backup.

Only private, non-archived repositories with write access are offered. The App needs only **Contents: read/write** and
GitHub's mandatory **Metadata: read** permission. It does not need webhooks, repository administration, or a client secret
on the device.

If the selected repository already contains an Xteink Writer backup, the initial empty-device upload stops with **Cloud
copy changed**. Return to Cloud Backup settings and choose **Restore cloud backup**. This refusal is intentional: a fresh
or damaged card is never interpreted as permission to erase the cloud copy.

### Normal backup and conflicts

After a changed session closes, the X4 reboots into a clean-memory backup activity, tries the last saved Wi-Fi network,
refreshes its short-lived GitHub access token, and publishes the snapshot. Back means **Continue · back up later**. An
automatic close never opens a Wi-Fi picker; after its connection deadline it records **No Wi-Fi · backup pending** and
continues home or to sleep.

The managed branch is updated with `force=false`. If another device or GitHub changed the managed `Writer/` snapshot, the
X4 stops instead of overwriting it. **Use this X4 as source** appears only for that conflict, requires two confirmations,
and creates a normal descendant commit. The displaced cloud snapshot remains in Git history.

### Restore after device or card loss

On a replacement X4 with a fresh writable card:

1. Install the same firmware and authorize the GitHub App.
2. Select the existing backup repository.
3. Open Cloud Backup settings and choose **Restore cloud backup**.
4. Confirm that `/Writer` is empty, then leave the device powered until restore completes.

Restore fixes the backup branch to one immutable commit, validates every filename, count, size, Git blob ID, and SHA-256
hash, checks available card space, and downloads into `/.writer/restore.tmp`. Only after the entire snapshot validates are
files promoted into `/Writer`. Download and promotion progress is journaled so an interrupted restore can resume; an
existing different local file is never overwritten. Choosing **Continue · restore later** pauses the journal without
discarding progress; choosing **Restore cloud backup** again resumes it.

### Privacy, credentials, and disconnect

Draft contents and filenames are not end-to-end encrypted. GitHub, repository members, and the owner of an installed
GitHub App are part of the trust boundary. Use a repository dedicated to this X4; Contents permission applies to the whole
repository, not only `Writer/`. Deleted drafts remain recoverable in Git history until that history is rewritten from a
computer.

The X4 stores only a bounded refresh token in its flash NVS. Eight-hour access tokens stay in RAM for one network
operation. Tokens are never written to the SD card or repository, but this firmware does not enable flash encryption, so a
physical attacker with flash-read access may recover the refresh token.

**Disconnect GitHub** makes a best-effort unauthenticated request to GitHub's credential-revocation endpoint, then removes
the local token and backup metadata whether or not the network succeeds. It does not delete cloud files or uninstall the
App. To revoke the entire authorization or remove repository access, use GitHub's **Settings > Applications > Authorized
GitHub Apps** and **Settings > Applications > Installed GitHub Apps** pages.

### Configure a self-owned GitHub App

Forks and local installers can avoid trusting a project-owned App. Register a GitHub App under an account or organization
you control with these settings:

- Enable **Device Flow** and expiring user-to-server tokens.
- Set repository permissions to **Contents: Read and write** and **Metadata: Read-only** only.
- Disable webhooks.
- Allow installation by the intended users and select **Only select repositories** during installation.
- Do not generate or distribute an App private key for this firmware.

Create the gitignored `platformio.local.ini` next to `platformio.ini`:

```ini
[writer_cloud]
client_id = Iv1.your_public_client_id
install_url = https://github.com/apps/your-app-slug/installations/new
```

Rebuild the firmware normally. These two values are public identifiers, not secrets. Never add a client secret, private
key, user token, or refresh token to `platformio.local.ini`, build flags, source control, or a firmware image.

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
the current full-screen e-paper update path.

Cloud Backup's host tests cover strict state/manifests, SHA-256, change and conflict decisions, HTTP origin policy, device
flow and repository parsers, and resumable-operation serialization. The full X4 firmware build is below the 95% app-slot
ceiling. Real GitHub authorization, maximum-size upload/restore, power-cut recovery, TLS wrong-host rejection, heap floor,
battery cost, and replacement-device recovery remain hardware release gates; do not treat an untested cloud commit as a
verified disaster-recovery backup. Use the [Cloud Backup hardware QA checklist](./writer-cloud-backup-qa.md) for that gate.
