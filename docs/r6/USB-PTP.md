# Advanced: file transfer over USB (PTP)

Back to [README](../../README.md). **For experienced users only.** A mistake here can leave the card without a working `autoexec.bin`, and the camera then hangs at power-on (see [TROUBLESHOOTING.md](TROUBLESHOOTING.md)). To update a card, the [install and update tool](INSTALL.md#the-easy-way-with-the-tool) is safer.

With the camera connected over USB you can copy files to and from the ML card without taking it out. Canon's normal USB connection keeps working alongside. Your own builds need `make CONFIG_PTP=y CONFIG_PTP_CHDK=y`.

## What you need

- **`ptpcam` from this repository** ([`tools/ptpcam`](../../tools/ptpcam)). Build it on Linux; it needs the libusb 0.1 compatibility library, 32-bit. **Other ptpcam builds can freeze the camera until you take the battery out**: they read 512-byte packets, and the R6 (USB 3) sends 1024.
- Linux, or Windows with WSL and [usbipd-win](https://github.com/dorssel/usbipd-win). You may need root, or a udev rule.
- No other program using the camera: close photo import tools, EOS Utility and gphoto2.

## Commands

The card in slot 1 is drive `A:`, the one in slot 2 is `B:`.

    ptpcam --chdk=version
    ptpcam --chdk="download A:/ML/SETTINGS/magic.cfg magic.cfg"
    ptpcam --chdk="upload magic.cfg A:/ML/SETTINGS/magic.cfg"

- `download <path on camera> <file on computer>`
- `upload <file on computer> <path on camera>`

> **An upload freezes the camera when 16 + the length of the path on the camera + the file size is a multiple of 512.** The scripts in [`tools/r6/ptp`](../../tools/r6/ptp/README.md) take care of it: use `ptp_putfiles.sh` to upload, it also checks each file.

## Updating ML over USB (careful)

With the ML card in slot 1, [`ptp_flash.sh`](../../tools/r6/ptp/README.md) saves the `autoexec.bin` of the card, uploads the new one **and** the `R6_190.sym` of the same build, downloads both again and compares them. Restart the camera only if it says `VERIFIED` twice. If the modules changed too, upload them with `ptp_putfiles.sh` before the restart.

## Limits

- Files larger than about 512 KB may fail and are not recommended.
- The USB connection drains the battery.
- If the camera freezes (Err 70), take the battery out and tell us what you ran.
