# R6 USB/PTP developer tools

Tools for working on the EOS R6 (1.9.0) port from a PC over USB: call ML or Canon functions by symbol or address, read and write camera memory, move files with verification, flash `autoexec.bin`, take screenshots, restart the camera. They talk to ML's CHDK-style PTP handler (`src/ptp-chdk.c`, operation code 0x9999). For the user side of file transfer see [docs/r6/USB-PTP.md](../../../docs/r6/USB-PTP.md).

## Tools

Over USB, Python (`ogptp.py` and the scripts built on it, pyusb):

| Tool | What it does |
|---|---|
| `ogptp.py` | Core library, `class ML`: `call(symbol or address, *args)` (up to 6 args), `mem`, `u32`, `setmem`, `download`, `addr`, `key`, `shot`, `remote`. CLI steps: `call`, `peek`, `tail`, `get`, `key` (fake button presses), `shot`, `op` (raw PTP operation), `wait`; `--remote` first gives Canon remote mode with LV on the camera screen. |
| `camreboot.py` | Restarts the camera through `prop_request_change(PROP_REBOOT)`, as ML's "Format card, keep ML" does. Refuses while recording. |
| `ogls.py` | Lists a card folder (`A:/DCIM` by default) through `FIO_FindFirstEx` / `FIO_FindNextEx`. |
| `menushot.py` | Drives ML's menu (`open`, `sel TAB ENTRY`, `close`) and takes screenshots that it downloads and removes from the card. `dual N` sets Canon's HDMI display mode. |

Over USB, shell (`ptpcam`):

| Tool | What it does |
|---|---|
| `ptp_flash.sh BIN SYM` | Backs up the current `A:/AUTOEXEC.BIN`, uploads `autoexec.bin` and `R6_190.sym`, downloads both back and compares. Must print `VERIFIED` twice. |
| `ptp_putfiles.sh LOCAL CAMPATH ...` | Uploads files, each verified by download. A file whose transfer is a multiple of 512 bytes would hang the R6: it goes up under another name and `camput.py` renames it on the card. |
| `ptp_dl.sh PATH [DRIVES]` | Downloads `DRIVE:/PATH` (drive A by default) to `$OUT` (default `/tmp`). |
| `ptp_getshot.sh NAME [DIR]` | Downloads one file from the card root, e.g. `VRAM1.BMP`. |
| `ptp_getlogs.sh DIR NAME ...` | Downloads files from `A:/ML/LOGS`. |
| `ptp_m.sh ADDR LEN ...` | Hex dump of camera memory. |

No camera needed, they read the source tree and the built binaries:

| Tool | What it does |
|---|---|
| `helpwidth.py TREE BIN...` | Width in px of every menu help/warning line built for R6 (FONT_MED). `LIMIT=660` lists lines that look cut on the R6 LCD. |
| `menuwidth.py TREE BIN...` | Menu entry rows and submenu titles (FONT_LARGE) that do not fit. |
| `measure.py TREE "text"...` | Width of any text in FONT_MED. |

## Requirements

- Linux, or Windows with WSL2 and [usbipd-win](https://github.com/dorssel/usbipd-win) to pass the camera into WSL (`usbipd attach --wsl --busid <BUSID>`; re-attach after every replug or camera restart).
- Python 3 with `pyusb` (libusb-1.0) for the Python tools; Pillow is optional (`shot` also writes a PNG).
- USB access: run as root, or add a udev rule for Canon (vendor 04a9, R6 product 32f5).
- An ML build with PTP on the card, and its `.sym`:

      cd platform/R6.190
      make CONFIG_PTP=y CONFIG_PTP_CHDK=y

  Build every test build with PTP, or the next upload over USB is not possible. The matching symbol file is `build/R6_190.sym` (also `ML/modules/R6_190.sym` in the zip).
- For the shell tools: `ptpcam` from `tools/ptpcam` of this repo (`make` there; 32-bit, needs the libusb 0.1 compat library). Other ptpcam builds read 512-byte packets and freeze the R6 (it sends 1024-byte USB 3 packets): see USB-PTP.md. Set `PTPCAM=/path/to/ptpcam` to use a binary elsewhere.
- Only one PTP client at a time: close EOS Utility, photo import tools, gphoto2, and don't run ptpcam and the Python tools together.

## Setup

    export OGPTP_SYM=$PWD/platform/R6.190/build/R6_190.sym   # .sym of the build ON THE CARD
    export OGPTP_SHOTS=$HOME/shots                           # where screenshots go (default: .)
    cd tools/ptpcam && make && cd -

Without `OGPTP_SYM` the Python tools download `ML/MODULES/R6_190.SYM` from the card at the first symbol lookup. With `sudo`, pass the variables explicitly (`sudo OGPTP_SYM=... python3 ...`, `sudo PTPCAM=... ./ptp_flash.sh ...`) or use `sudo -E`.

With the camera on, ML running and the cable plugged in, Canon shows its PC connection screen and LiveView stops; `ogptp.py --remote` brings LV back to the camera screen.

## Examples

    T=tools/r6/ptp
    python3 $T/ogptp.py call get_ms_clock
    python3 $T/ogptp.py peek lv
    python3 $T/ogptp.py --remote key menu wait 1000 shot menu1
    python3 $T/ogptp.py tail ML/LOGS/OPENGATE.LOG 40
    python3 $T/ogls.py A:/DCIM --last 5
    python3 $T/menushot.py remote open sel Movie "Shutter angle" wait 1 shot angle close
    $T/ptp_flash.sh platform/R6.190/build/autoexec.bin platform/R6.190/build/R6_190.sym
    $T/ptp_putfiles.sh modules/opengate/opengate.mo A:/ML/MODULES/OPENGATE.MO
    python3 $T/camreboot.py
    LIMIT=660 python3 $T/helpwidth.py . platform/R6.190/build/autoexec.bin modules/*/*.mo

From Python:

    import sys; sys.path.insert(0, "tools/r6/ptp")
    import ogptp
    m = ogptp.ML()
    print(hex(m.call("get_ms_clock")))
    print(m.mem(m.addr("build_version"), 32))

## Safety

- `call`, `setmem` and `ptp_m.sh` run with no checks. A wrong address, wrong arguments, a function that blocks or must not run in Canon's PTP task, or a read from an unmapped/I/O address can hang the camera (ERR 70). Then remove the battery.
- The `.sym` must match the build on the card: with a stale one, every symbol points to the wrong place.
- Flash only an `autoexec.bin` and `.sym` built together, from a source you trust. Keep the backup that `ptp_flash.sh` writes (`$BACKUP`, default `./AUTOEXEC.BIN.backup-DATE`), and a known good build: a broken `autoexec.bin` hangs the camera at power-on; then remove the battery and copy a good build to the card with a card reader (see [TROUBLESHOOTING.md](../../../docs/r6/TROUBLESHOOTING.md)).
- The new build only loads at the next power-on (or `camreboot.py`).
- An upload of whole 512-byte packets (16 bytes + card path + file) hangs the camera. The shell tools check it; your own uploads have to.
- Keep transfers small: GetMemory reads are split into 128 KiB pieces; files above ~512 KB may fail (USB-PTP.md).
- USB drains the battery; don't run these tools while recording.

---

**R6 research notes:** [Open gate internals](../../../docs/r6/OPEN-GATE-INTERNALS.md) · [Video unlocks](../../../docs/r6/VIDEO-UNLOCKS.md) ·
[Hidden Canon features](../../../docs/r6/HIDDEN-FEATURES.md) · [RAW video](../../../docs/r6/RAW.md) ·
[Porting notes](../../../docs/r6/PORTING-NOTES.md) · [All R6 docs](../../../docs/r6/README.md)
