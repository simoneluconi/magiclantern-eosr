# Development build with USB on the EOS R5

Back to [the R5 docs](README.md). For developers. The normal build has no USB part of its own.

    cd platform/R5.221
    make clean
    make CONFIG_PTP=y ARM_BINPATH=<folder of arm-none-eabi-gcc>

This adds one PTP operation, 0x9999, to Canon's USB connection. It is not the CHDK code of the R6 build (`CONFIG_PTP_CHDK=y` is refused here): it
starts before Magic Lantern and works without it, so a build that does not start can still be replaced. It can read memory and files, press
buttons in Magic Lantern's menu, and write `B:/AUTOEXEC.BIN` and files below `B:/ML/`, nothing else. The first installation goes through the
card reader, see [INSTALL](INSTALL.md).

## The PC tool

[`tools/r5/usb/r5usb.py`](../../tools/r5/usb/r5usb.py) needs `pyusb` and `libusb`, and root or a udev rule. The camera shows as VID:PID `04a9:32f4`.
In WSL attach it first, from PowerShell as Administrator:

    usbipd list
    usbipd bind --busid <BUSID>           # once; add --force if it warns about USBPcap
    usbipd attach --wsl --busid <BUSID>   # after every power-on

| Command | What it does |
|---|---|
| `info` | driver version and state |
| `menu [open\|close\|up\|down\|left\|right\|set\|info\|message]` | state of Magic Lantern, or one button for its menu |
| `menu screenshot FILE.png` | what the camera's screen shows |
| `temperature` | all sensors |
| `errors` | Canon's error history; id 101 is an assert (Err 70) |
| `read ADDRESS SIZE FILE`, `get B:/NAME FILE` | copy memory or a file from the card |
| `update autoexec.bin` | replace the build on the card. It is read back and compared first; the old one stays as `AUTOEXEC.OLD` |
| `install-ml FOLDER` | write the `ML` folder of a build to the card; only files that differ |

Updating, both steps before the restart, and both files from a build with `CONFIG_PTP=y` (otherwise USB is gone afterwards):

    python tools/r5/usb/r5usb.py update platform/R5.221/build/autoexec.bin
    unzip platform/R5.221/build/magiclantern.zip 'ML/*' -d /tmp/r5
    python tools/r5/usb/r5usb.py install-ml /tmp/r5/ML

## What to avoid

The camera stopped taking USB commands until it was restarted when a transfer was cut off (do not `kill -9` the tool), or when two programs
talked to it at once.

## For new code

- Our own operations have numbers from 0x5200 on, listed at the top of `platform/R5.221/usb.c`.
- The PTP functions send synchronously on 2.2.1, and their callback may be NULL.
- USB 3 packets have 1024 bytes: read a multiple of that.
