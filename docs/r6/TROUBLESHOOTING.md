# Troubleshooting

Back to [README](../../README.md).

**First rule:** if the camera does not respond, **remove the battery**. Wait a few seconds and put it back. Then fix the card on a PC, or start with a different card.

**Still stuck?** [Open an issue](https://github.com/simoneluconi/magiclantern-eosr/issues) with the ML version, the movie mode, what you did before it happened, and the files in `ML/LOGS`. Please don't ask the Magic Lantern team: this is an unofficial build, and they can't help with it.

## The camera hangs at power-on (black screen, does not respond)

Most likely cause: the boot flag is on, and the card has `BOOTDISK` but no readable `autoexec.bin`. Typical reasons:

- `autoexec.bin` was never copied, or it was deleted, or the copy was incomplete.
- The filesystem is damaged, for example because the card was pulled from a Windows PC without "Safely remove".

What to do:

1. Remove the battery.
2. On a PC, check the card. Run `chkdsk` or `fsck`, copy the full ML zip again, flush and eject safely.
3. Or, to just use the camera: put in a card **without** the ML flags. It boots normally.

## The card access LED blinks steadily and nothing else happens

ML found a firmware other than R6 1.9.0. Up to v0.5.17 the LED always blinks then, and the camera does not continue. Newer versions stay off and start Canon's firmware, as without ML; the LED blinks only when ML does not recognise the camera's boot loader. Remove the battery and boot with a card without ML, or update or downgrade the firmware to exactly 1.9.0.

## "Missing symbol file: ML/MODULES/R6_190.sym"

The symbols file is missing or unreadable. It must come from the same build as `autoexec.bin`. Copy the **whole** zip again (see [USAGE.md](USAGE.md#updating-ml)).

## ML menu does not open with Trash

- Check that the camera is still on firmware **1.9.0**: on any other version ML stays off.
- Check that `autoexec.bin` is on the card root and that the card has both `EOS_DEVELOP` and `BOOTDISK`.
- Check that the boot flag is on (`BOOTFLAG.TXT` from step 1 said `EnableBootDisk() called`).
- Make sure you are not inside a Canon dialog that captures the button.

## Canon Basic script does nothing (no BOOTFLAG.TXT)

Use **slot 2**, an **SDHC card of 32 GB or less, FAT32**, with the `SCRIPT` flag. Check that `script.req` contains `for DC_scriptdisk` and that `extend.m` is on the card root. Press ▶, then SET. See [INSTALL.md](INSTALL.md#part-1-unlock-the-camera).

## ERR 70, or the camera freezes while using ML

Remove the battery. Then report what you did before it happened: menu item, mode, card, and any USB activity, with the files in `ML/LOGS`:

- `CRASHnn.LOG` and `CRASHnn.BIN`: saved by themselves at an Err 70, with Canon's own log before it.
- `FREEZEnn.LOG` and `FREEZEnn.BIN`: saved by themselves when the menus and buttons stop responding for 8 seconds.
- `DEBUG.LOG`: if there is no crash or freeze file, turn on **Debug > Debug logs** and do it again. It says which modules and settings were on, and what happened up to the freeze.

If you were using USB/PTP, check that your `ptpcam` is the fixed version (see [USB-PTP.md](USB-PTP.md)).

## "Cannot playback movie" on a long clip

Canon's player rejects clips over 30 minutes unless ML patches it. ML does that only while **MOV/MP4 time limit** is above 29:59. If you set it back to 29:59, long clips recorded earlier show the message again. The camera carries on normally, and the file is fine: play it on a PC, or set the limit above 29:59 again.

## Err 70 at the end of a long recording

With the time limit above 29:59 this should not happen. Note the movie mode and when it stopped, and report it. With **29:59 (Canon)** selected, ML changes nothing in the movie writer.

## RAW video: REC does nothing, or the take stops early

- **"RAW refused"** with a reason: the module says what to change (for example *59.94p: set Movie Servo AF to Disable*, or a frame rate it does not record). **Last take** in the RAW video submenu repeats it.
- **"RAW: 5.3K 3:2 needs Movie > Open gate 4K on"**, or **"5.3K 3:2 and 5.5K 17:9 record at 23.98p or 25p"**: turn open gate on, or pick a smaller **Format** / another frame rate.
- **"RAW: Standby: Low res. is ON"**: at 50p and 59.94p Canon's *Standby: Low res.* halves the live view rate. Set it OFF to record RAW.
- **"RAW: too dark, live view slowed"**: the shutter is slower than one frame, so the live view runs slower. Set a faster shutter, or add light.
- **"RAW: starting..."** shows while the take gets ready. Press REC again to cancel it (**"RAW cancelled"**).
- **"Restart for new size"**: a new **Format** takes effect after the camera is turned off and on.
- **"Buffer full, saved"**: the card is slower than the take. At 50p and 59.94p this is expected after about 30 s on a V60 card; at 23.98p and 25p use a faster card, or a smaller format. 5.5K 17:9 and 5.3K 3:2 need about 150 MB/s.
- **Bad rows at the top or bottom of a 3:2 RAW clip on the computer**: clips recorded in 5496x3656, before v0.5.17, are too big for Canon's decoder in Premiere Pro and DaVinci Resolve. The recording itself is fine. New clips are 5328x3552, which fits in Premiere; in Resolve it is not confirmed yet.
- **"Restart required"**: a Canon resource did not come back after an error. Turn the camera off and on before the next take. The take itself is saved.
- **"RAW: not enough free memory"**: open gate keeps some memory until power-off. If it shows after using open gate, turn the camera off and on.
- With 24.00p on, REC records Canon's movie instead. With open gate on, REC records RAW when RAW video is on.
- Each take's `MVI_nnnn.TXT` in the card root has the details; attach it when you report a problem.

## A RAW take says "Cannot play back movie" on the camera

That is expected: Canon's player on the R6 lists CRM files but cannot play them. Play them on a computer.

## Open gate stays on "Waiting"

A message on screen ("Open gate waits: ...") and the entry's help line say what is missing: a 4K UHD setting at 25p, 29.97p or 23.98p (24.00p with the 24.00p entry), movie crop off, Canon's **Movie digital IS** off. In photo mode it waits for movie mode; once the camera is set, it turns on by itself (Canon's menu shows for a moment).

## A new ML build does not start after an update

Remove the battery and put the card in a PC. On the R6 the memory ML may reserve at start-up is small: a build that reserves too much stops the camera before Canon's start-up completes (screen off, or lit but black). Report which build it was.

## Files missing or the card shows errors on the PC

On Windows this usually means unflushed writes: always use "Safely remove".

A crash followed by a battery pull can also damage the file system: on the R6 two files ended up sharing the same clusters (a log file held movie data). In testing, a run of Err 70s happened on such a card and stopped after it was formatted. After such a crash, check the card on a PC (`chkdsk E:` without `/f` only reports). If it shows errors, copy your files off and format the card in the camera: **Format card, keep ML** puts ML back ([USAGE.md](USAGE.md#formatting-an-ml-card-in-the-camera)).

## Going back to stock

Turn the boot flag off ([INSTALL-DETAILS.md](INSTALL-DETAILS.md#turning-the-boot-flag-off-again)) and/or use cards without the flags. Canon's firmware itself was never changed.
