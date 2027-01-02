# Troubleshooting

Back to [README](../../README.md).

**First rule:** if the camera does not respond, **take the battery out**. Wait a few seconds and put it back. Then repair the card on a computer, or use a different card: without ML on it, the camera starts as it always did.

**Still stuck?** [Write here](https://github.com/simoneluconi/magiclantern-eosr/issues) with the ML version, the movie mode, what you did before it happened, and the files in `ML/LOGS` on the card. Please don't ask the official Magic Lantern team: this is an unofficial version, and they can't help with it.

## Starting the camera

### The camera hangs when you switch it on (black screen, does not respond)

Most likely the card is ready to start ML, but `autoexec.bin` is missing or damaged: it was never copied, it was deleted, or the card was pulled out of the computer too early.

1. Take the battery out.
2. Put the card in the computer and open the [install and update tool](INSTALL.md#the-easy-way-with-the-tool): it finds what is missing and repairs the card. By hand: check the card for errors (`chkdsk` or `fsck`), copy the whole ML zip again and eject the card.

If it started right after an update and the card is fine, tell us which version it was.

### The card light blinks steadily and nothing else happens

The camera's firmware is not 1.9.0. Take the battery out and use a card without ML. This happens up to v0.5.17. Newer versions stay off and the camera starts normally; there the light blinks only when ML does not recognise the camera at all.

### The ML menu does not open with Trash

- Check that the camera is still on firmware **1.9.0**: on any other version ML stays off.
- Check that the ML files are on the card. The [tool](INSTALL.md#the-easy-way-with-the-tool) does it for you.
- If this camera never ran ML, check that it was [unlocked](INSTALL.md#part-1-unlock-the-camera).
- Close any Canon screen that uses the button itself.

### "Missing symbol file: ML/MODULES/R6_190.sym"

That file is missing, or comes from another version than `autoexec.bin`. Update the card again with the tool, or copy the **whole** zip again (see [USAGE.md](USAGE.md#updating-ml)).

### No BOOTFLAG.TXT after unlocking the camera

The script did not run. Use **slot 2** and a card of **32 GB or less** formatted in the camera, and check the two files on it. See [INSTALL.md](INSTALL.md#part-1-unlock-the-camera).

## Err 70, or the camera freezes while using ML

Take the battery out. Then tell us what you did before it happened: menu item, mode, card, and anything connected over USB. Say how the camera came back (battery out, card out), and add the files in `ML/LOGS`:

- `CRASHnn.LOG` and `CRASHnn.BIN`: saved by themselves at an Err 70, with Canon's own log before it.
- `FREEZEnn.LOG` and `FREEZEnn.BIN`: saved by themselves when the menus and buttons stop responding for 8 seconds.
- `DEBUG.LOG`: if there is no crash or freeze file, turn on **Debug > Debug logs** and do it again. It says which modules and settings were on, and what happened up to the freeze.

If you were copying files over USB, see [USB-PTP.md](USB-PTP.md): some programs freeze the camera.

## Files missing, or the computer finds errors on the card

On Windows, always eject the card before you pull it out.

A crash followed by taking the battery out can also damage the card's file system, and a damaged card can cause more Err 70s. After such a crash, check the card on a computer (`chkdsk E:` without `/f` only reports). If it shows errors, copy your files off and format the card in the camera: **Format card, keep ML** puts ML back ([USAGE.md](USAGE.md#formatting-an-ml-card-in-the-camera)).

## "Cannot playback movie"

- **On a clip over 30 minutes:** Canon's player opens it only while **MOV/MP4 time limit** is above 29:59. Set it again, or play the clip on a computer: the file is fine.
- **On a RAW take:** the camera lists CRM files but cannot play them. Play them on a computer.

## Open gate stays on "Waiting"

A message on the screen ("Open gate waits: ...") and the entry's help line say what is missing: a 4K UHD setting at 23.98p, 25p or 29.97p (for 24.00p, the 24.00p entry too), movie crop off, Canon's **Movie digital IS** off. In photo mode it waits for movie mode; once the camera is set, it turns on by itself (Canon's menu shows for a moment).

## RAW video: REC does nothing, or the take stops early

- **"RAW refused"** with a reason: the message says what to change. **Last take** in the RAW video submenu repeats it.
- **"59.94p: set Movie Servo AF to Disable"**: it's in Canon's AF menu.
- **"RAW: 5.3K 3:2 needs Movie > Open gate 4K on"**, or **"5.3K 3:2 and 5.5K 17:9 record at 23.98p or 25p"**: turn open gate on, or choose another **Format** or frame rate.
- **"RAW: Standby: Low res. is ON"**: at 50p and 59.94p, set Canon's *Standby: Low res.* to OFF.
- **"RAW: too dark, live view slowed"**: the shutter is slower than one frame. Set a faster shutter, or add light.
- **REC records Canon's movie instead of RAW**: 24.00p is on. Turn it off for RAW.
- **"RAW: starting..."** shows while the take gets ready. Press REC again to cancel it (**"RAW cancelled"**).
- **"Restart for new size"**: a new **Format** takes effect after the camera is turned off and on.
- **"Buffer full, saved"**: the card is slower than the take. At 50p and 59.94p this is expected after about 30 s on a V60 card; at 23.98p and 25p use a faster card, or a smaller format. 5.5K 17:9 and 5.3K 3:2 need about 150 MB/s.
- **"Restart required"** (the take is saved), or **"RAW: not enough free memory"** (after using open gate): turn the camera off and on before the next take.
- **Bad rows at the top or bottom of a 3:2 clip on the computer**: clips recorded in 5496x3656, before v0.5.17, are too big for Canon's decoder in Premiere Pro and DaVinci Resolve. The recording itself is fine. New clips are 5328x3552, which fits in Premiere; in Resolve it is not confirmed yet.

Each take's `MVI_nnnn.TXT` in the card root has the details; add it when you report a problem.

## Going back

Use a card without ML: the camera works as it always did, Canon's firmware was never changed. To lock the camera again too, [turn the boot flag off](INSTALL-DETAILS.md#turning-the-boot-flag-off-again).
