# EOS R6 (firmware 1.9.0) documentation

Back to the [main README](../../README.md).

## Guides

| Page | What's inside |
|---|---|
| [INSTALL](INSTALL.md) | Step by step, for Windows, Mac and Linux |
| [INSTALL-DETAILS](INSTALL-DETAILS.md) | How it works: boot flag, card flags, all the tools |
| [USAGE](USAGE.md) | Buttons, every feature, updating |
| [GYROFLOW](GYROFLOW.md) | Gyro data for Gyroflow: on the camera, in Gyroflow, and how the gyrolog module works |
| [TROUBLESHOOTING](TROUBLESHOOTING.md) | Hangs at power-on, Err 70, missing files, going back to stock |
| [OVERHEAT](OVERHEAT.md) | How the R6 overheat protection and the 29:59 limit work, and what the heat timer changes |
| [USB-PTP](USB-PTP.md) | File transfer over USB |

## Research and developer notes

What was found while porting Magic Lantern to the R6, the first DIGIC X camera with open gate. Written for
developers, with firmware addresses for R6 1.9.0. No Canon code is reproduced.

| Page | What's inside |
|---|---|
| [OPEN-GATE-INTERNALS](OPEN-GATE-INTERNALS.md) | How open gate 4K works on DIGIC X: sensor readout, LiveView pipeline, BUF_A / HEAD BUFFER FULL, encoder and MP4 at 4096x2736, in-camera playback |
| [VIDEO-UNLOCKS](VIDEO-UNLOCKS.md) | How ALL-I, true 24.00p and clips up to 1:59:59 were unlocked: menu tables, CameraConductor, writer limits |
| [HIDDEN-FEATURES](HIDDEN-FEATURES.md) | Canon features in the R6 firmware but hidden: 4K DCI (why Canon's own setting fails, and another way to 4096x2160), pre-recording, FHD 24.00p |
| [RAW](RAW.md) | RAW video: how the crmraw module feeds Canon's CRM encoder, the CRM file and its metadata, Canon's playback chain, LiveView raw tap, data rates |
| [PORTING-NOTES](PORTING-NOTES.md) | ML internals on the R6: patch_mmu, dials and the CameraConductor, redraw while recording, menu text widths, property handlers of modules, time zone, task stacks |
| [Developer tools over USB](../../tools/r6/ptp/README.md) | Python / shell tools: call functions, read memory, upload and flash, screenshots, restart |
