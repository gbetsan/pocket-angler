---
name: upload
description: Build Pocket Angler and upload/launch it on a USB-connected Flipper Zero (ufbt launch). Use when the user asks to upload, install, push, deploy, or launch the game on the Flipper over USB.
---

# Upload Pocket Angler to a USB-connected Flipper

Uploads the freshly built `.fap` to `/ext/apps/Games/pocket_angler.fap` on the
Flipper's SD card and starts it. USB only (ufbt does not talk over BLE).

## 1. Preflight

Run these checks before uploading:

```bash
ls /dev/cu.usbmodem*                          # Flipper USB serial device must exist
ls .venv/bin/ufbt 2>/dev/null || command -v ufbt   # ufbt in .venv, else on PATH
```

- No `/dev/cu.usbmodem*` device: ask the user to plug the Flipper in with a
  data-capable USB-C cable and power it on. Do not guess a port.
- If an upload fails with a port-busy / open error, ask the user to quit
  qFlipper (it holds the USB serial port).

## 2. Build + upload + launch

```bash
make launch
```

`make launch` runs `.venv/bin/ufbt launch` (or `ufbt` on PATH), which rebuilds
`src/*.c`, runs `APPCHK`, installs to `/ext/apps/Games/pocket_angler.fap`, and
asks the firmware to start the app. Use a generous timeout (e.g. 180 s) for the
first build.

Use `make build` instead when the user only wants the artifact
(`dist/pocket_angler.fap`) without touching the device.

## 3. Reading the result

Success looks like:

```
[INFO] Installing ".../pocket_angler.fap" to /ext/apps/Games/pocket_angler.fap
<100%, chunk  4 of  4 @ ...
[INFO] Closing current app, if any
```

The upload and the launch are separate steps. If the upload reaches 100% and
the next line is:

```
[ERROR] Unexpected response: Application "<Name>" has to be closed manually
```

then **the file is installed** — only the auto-launch failed because another
app is open on the Flipper. Report that the upload succeeded, ask the user to
press Back on the Flipper to close `<Name>`, and then either rerun
`make launch` or tell them to open **Apps → Games → Pocket Angler** from the
main menu.

Other failures:

- `APPCHK` / API mismatch: the `.fap` does not match the firmware's API
  version — rebuild with the ufbt SDK matching the installed firmware.
- `No device found` / timeout: recheck the cable, port, and qFlipper.

## 4. Do not touch save data

Saves live in `/data/pocket_angler/` (`save_a.bin`, `save_b.bin`) and are
independent of the `.fap`; re-uploading never overwrites them. Do not delete or
reset that directory unless the user explicitly asks.

## Phone / off-laptop note

If the user is away from the laptop, mention that the official Flipper Mobile
App installs from the official catalog over Bluetooth (no custom repo URL
support), and that the iOS app's File Manager cannot upload `.fap` files.
