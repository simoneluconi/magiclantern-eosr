# Installing on the EOS R5 (2.2.1)

Back to [the R5 docs](README.md). Check first that the camera shows firmware **2.2.1**. The steps are those of the
[R6 guide](../r6/INSTALL.md), which explains the card flags in more detail; here is what is different on the R5.

You need an **SDHC card of 32 GB or less** with nothing important on it, a card reader, and Python 3 on Windows with administrator rights.
**Take the CFexpress card out** for all steps: Magic Lantern was only tested on the SD card.

## 1. Boot flag (once, stays set in the camera)

The script calls Canon's `EnableBootDisk()`, which writes one word to flash. With the flag on, a card marked `BOOTDISK` without a valid
`autoexec.bin` **hangs the camera at power-on**: take the battery out, then the card. Cards without that mark start normally.

1. Format the SD card in the camera. This erases it.
2. In Windows, note the drive letter of the card (`X:` below). Check it twice: the next step writes to the boot sector of that drive.
3. Open a terminal **as Administrator** in a folder holding `edit_card_flags.py` (from [`tools/card-flags`](../../tools/card-flags)) and run:

       python edit_card_flags.py --script --dry-run X:
       python edit_card_flags.py --script --backup boot-backup.bin X:

   The first must say `Identified FAT32 partition`, the second `Written and verified`. Without any option the tool sets all flags,
   which is not wanted here.
4. Copy `extend.m` and `script.req` from [`tools/r5/bootflag-enable`](../../tools/r5/bootflag-enable) to the root of the card. Eject it with
   "Safely remove hardware".
5. Charged battery, card in the SD slot, no USB cable. Power on, press **Playback**, then **SET** once.
6. After 30 seconds switch off. `BOOTFLAG.TXT` on the card must show `boot flag after: 0xffffffff` and `finished`. If it says
   `signature mismatch`, the firmware is not 2.2.1: stop here.

[`tools/r5/bootflag-disable`](../../tools/r5/bootflag-disable) turns the flag off again. It has not been run on an R5 yet.

## 2. Prepare the card

1. Build, or take a zip for the R5:

       cd platform/R5.221
       make ARM_BINPATH=<folder of arm-none-eabi-gcc>       # -> build/magiclantern.zip

   Built with the Arm GNU toolchain 15.3.rel2.
2. Remove `script.req` and `extend.m` from the card. Unpack `magiclantern.zip` to its root: `autoexec.bin` and the folder `ML`.
3. As Administrator: `python edit_card_flags.py --eos-develop --bootdisk --backup boot2.bin X:`
4. Eject with "Safely remove hardware".

## 3. First start

1. Card in the SD slot, power on. The camera looks completely normal.
2. Wait about 15 seconds: Magic Lantern starts later than on other cameras. Then press **Erase** on the shooting screen: the menu opens.
3. Leave the camera on for at least 40 seconds, then switch it off normally.

If the camera stays dark for more than 20 seconds: battery out, card out, battery in.

## Updating

Replace `autoexec.bin` **and** the folder `ML` from the same zip; `ML/SETTINGS` can stay. Modules are linked with the symbol file in
`ML/MODULES`, and one from another build has wrong addresses.

## If the menu does not open

- Magic Lantern looks for its files for 30 seconds. Without the folder `ML` it stays off.
- If the camera does not get through Magic Lantern's start, the file `R5MENU.TRY` stays on the card, and the next start leaves Magic Lantern
  out, once. Switch the camera off and on again after 40 seconds.

## Going back

Without the card the camera is Canon's. If something hangs: battery out, card out, battery in.
