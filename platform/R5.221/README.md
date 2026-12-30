# EOS R5, firmware 2.2.1

State, installation and use: [docs/r5](../../docs/r5/README.md).

It uses the normal `platform/Makefile`, but starts differently from the other cameras: a task of its own starts Magic Lantern when Canon's
screen is up, the files are on the card and the last start did not crash (`CONFIG_ML_START_LATER`).
`platform/R5.152` is a separate, older port for another firmware; its addresses do not fit here.

    make ARM_BINPATH=<folder of arm-none-eabi-gcc>       # -> build/autoexec.bin, build/magiclantern.zip

`make clean` first when you switch to or from the [USB development build](../../docs/r5/USB-PTP.md) (`CONFIG_PTP=y`). The build fails when
program and data need more memory than Canon can spare.

| File | Content |
|---|---|
| `start.c` | Runs in Canon's init task and starts the task below |
| `ml.c`, `gui.h` | Start of Magic Lantern, buttons, memory for its screen layer, temperature sensors |
| `features.h`, `internals.h` | What is built in, and why |
| `../../src/faceyuv.c` | The LiveView image for the overlays, shared with the R6 |
| `modules.included` | Modules in the zip: `file_man`, `lua` |
| `function_overrides.c`, `property_whitelist.h` | What this camera lacks or refuses: no calls by name, no changes of camera settings |
| `stubs.S`, `consts.h` | Firmware addresses |
| `usb.c`, `shim.h` | USB for development, only with `CONFIG_PTP=y`; a small replacement for `dryos.h` for it and `start.c` |
