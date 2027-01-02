# Installing Magic Lantern on the EOS R6

Take it one step at a time. You don't need to know anything about programming: you copy some files to a memory card and type a few commands, which are all written here.

There are three parts:

1. **Unlock the camera.** You do this only once.
2. **Prepare the card** that Magic Lantern will run from.
3. **Switch on.**

Magic Lantern stays on the card. Your camera's own software is not replaced, and with a normal card in, the camera works as it always did.

## Before you start

- [ ] Your camera is an **EOS R6**. Not the R6 Mark II, and not the R6 V.
- [ ] Its firmware is **1.9.0**. On the camera: **MENU**, the **wrench** tab, **Firmware**. With any other number, stop here: this version won't work.
- [ ] You have a memory card of **32 GB or less**. An old, slow one is fine. It's only for part 1.
- [ ] You have the card you want to use with Magic Lantern. Any SD card works, and it can be the same one.
- [ ] You have a computer with a card reader: Windows, Mac or Linux.
- [ ] The battery is charged.

> **Copy your photos and videos off both cards first.** You are going to format them, and formatting erases everything.

## Get the computer ready

You need two things: **Python**, a free program, and a folder with the files.

**1. Python**

- **Windows:** download it from [python.org/downloads](https://www.python.org/downloads/) and open the file. In the first window, tick **Add python.exe to PATH** at the bottom, then click **Install Now**.
- **Mac:** nothing to do now. The first time, the Mac may offer to install its "command line developer tools": click **Install** and wait for it to finish.
- **Linux:** it's already there.

**2. The files**

Make a new folder called **`ml`**: on Windows directly in drive `C:`, on a Mac or Linux in your home folder. Put these in it:

- The small tool that prepares the cards: open [edit_card_flags.py](../../tools/card-flags/edit_card_flags.py) and click the **Download raw file** button (an arrow pointing down, above the text on the right).
- The same way, [script.req](../../tools/r6/bootflag-enable/script.req) and [extend.m](../../tools/r6/bootflag-enable/extend.m).
- Magic Lantern itself: from the [latest release](https://github.com/simoneluconi/magiclantern-eosr/releases/latest), the file that starts with `magiclantern-eosr-R6`.

**3. Open the window where you type the commands**

- **Windows:** click Start, type `cmd`, **right-click** on **Command Prompt**, choose **Run as administrator** and answer **Yes**. Then type this and press Enter:
  ```
  cd C:\ml
  ```
- **Mac:** open **Terminal** (it's in Applications > Utilities). Then type this and press Enter:
  ```
  cd ~/ml
  ```
- **Linux:** open a terminal and type the same as on a Mac.

Keep this window open until the end.

## Part 1: unlock the camera

You do this once. Afterwards the camera is able to start Magic Lantern from a card.

**1. Format the small card in the camera.** Use the card of 32 GB or less. On the camera: **MENU**, the **wrench** tab, **Format card**.

**2. Put the card in the computer and prepare it.**

*Windows*

1. Open **File Explorer > This PC** and look at the letter of your card, for example **E:**. Be sure it's the card: check its size.
2. Type this, with your card's letter in place of `E`, and press Enter:
   ```
   python edit_card_flags.py --script E:
   ```

*Mac*

1. Type this and press Enter:
   ```
   diskutil list
   ```
   You get a list of disks. Find your card: it's the one with the right size, and its line usually says `EOS_DIGITAL`. At the end of that line there is a name such as **disk4s1**. That's the name you need.
2. Type these three lines one at a time, with your card's name in place of `disk4s1`:
   ```
   diskutil unmount /dev/disk4s1
   sudo python3 edit_card_flags.py --script /dev/disk4s1
   diskutil mount /dev/disk4s1
   ```
   The second one asks for your Mac's password. Nothing appears while you type it: that's normal. Press Enter at the end.

*Linux*

1. Type `lsblk` and find your card by its size. You need a name such as **sdb1**.
2. Type these two lines one at a time, with your card's name in place of `sdb1`. Then open the card again in your file manager.
   ```
   sudo umount /dev/sdb1
   sudo python3 edit_card_flags.py --script /dev/sdb1
   ```

On every computer, the last line must say **`Written and verified`**. If it says something else, look at [If something goes wrong](#if-something-goes-wrong).

**3. Copy two files to the card.** From your `ml` folder, copy **`script.req`** and **`extend.m`** to the card. Don't put them inside a folder: they go next to the `DCIM` folder.

**4. Eject the card**, and wait until the computer says you can remove it.

**5. On the camera:**

1. With the camera **off**, put the card in **slot 2**. The numbers are next to the slots. It doesn't work in slot 1.
2. Switch the camera on.
3. Press the **Playback** button (▶).
4. Press **SET**.
5. Wait ten seconds. The screen may not change: that's normal.
6. Switch the camera off.

**6. Check that it worked.** Put the card back in the computer. There is a new file, **`BOOTFLAG.TXT`**. Open it. You should read:

```
EnableBootDisk() called
```

The camera is unlocked. You won't need to do this again.

## Part 2: prepare the card for Magic Lantern

**1. Format the card in the camera**, as before. If you use the same card as in part 1, format it again.

**2. Put it in the computer and copy Magic Lantern to it.** Open the release file (the zip) from your `ml` folder. Inside there are a file called **`autoexec.bin`** and a folder called **`ML`**. Copy both to the card, next to the `DCIM` folder.

> Do this **before** the next step. A card that is ready to start but has no `autoexec.bin` makes the camera freeze when you switch it on.

**3. Eject the card. Then take it out and put it in again.** This makes sure everything has really been written.

**4. Make the card able to start.**

*Windows.* Check the letter again, then type, with your letter in place of `E`:
```
python edit_card_flags.py --eos-develop --bootdisk E:
```

*Mac.* The name may have changed: look it up again with `diskutil list`. Then type, one line at a time:
```
diskutil unmount /dev/disk4s1
sudo python3 edit_card_flags.py --eos-develop --bootdisk /dev/disk4s1
diskutil mount /dev/disk4s1
```

*Linux.* Look up the name again with `lsblk`. Then type, one line at a time, and open the card again in your file manager:
```
sudo umount /dev/sdb1
sudo python3 edit_card_flags.py --eos-develop --bootdisk /dev/sdb1
```

Again, the last line must say **`Written and verified`**.

**5. Look at the card once more.** `autoexec.bin` and the `ML` folder must still be there. If they aren't, copy them again.

**6. Eject the card**, and wait until the computer says you can remove it.

## Part 3: switch on

1. With the camera **off**, put the card in. Slot 1 or slot 2, both work.
2. Switch the camera on. It looks the same as always.
3. Press the **Trash** button. The Magic Lantern menu opens.

That's it. What to do next is in [Using Magic Lantern on the R6](USAGE.md).

## If something goes wrong

| What you see | What to do |
|---|---|
| The camera doesn't react, or the screen stays black | Take the **battery** out, wait a few seconds, put it back, and use another card. Then do part 2 again, from the start. |
| Windows: `'python' is not recognized` | Install Python again and tick **Add python.exe to PATH**. Then close the command window and open it again. |
| Windows: `Cannot open E:` | The command window isn't open as administrator. Close it and open it again with **Run as administrator**. |
| Windows asks to **format the disk** | Click **Cancel**. Take the card out and put it in again. |
| Mac: `Operation not permitted` | Open System Settings > Privacy & Security > Full Disk Access and turn on **Terminal**. Then close Terminal and open it again. |
| Mac: `Resource busy` | Type the `diskutil unmount` line again, then the one after it. |
| `is not a valid filesystem` | You may have picked the wrong disk. Check the letter or the name. If it's right, format the card in the camera again. |
| `can't open file 'edit_card_flags.py'` | The window isn't in the right folder, or the file isn't in it. Type the `cd` line again and look inside your `ml` folder. |
| There is no `BOOTFLAG.TXT` on the card | The card was not in **slot 2**, it's bigger than 32 GB, or one of the two files is missing. Check that they are called exactly `script.req` and `extend.m`, without `.txt` at the end, and do part 1 again. |
| `BOOTFLAG.TXT` says `signature mismatch` | The firmware is not 1.9.0. Nothing was changed on the camera. |
| The Trash button doesn't open the menu | Do part 2 again. If it still doesn't, see [Troubleshooting](TROUBLESHOOTING.md). |

Still stuck? [Write here](https://github.com/simoneluconi/magiclantern-eosr/issues), and say at which step you are and what you see. A photo of the screen helps.

## Later on

- **A new version is out:** see [Updating ML](USAGE.md#updating-ml). You don't need parts 1 and 2 again.
- **You format the card in the camera:** choose **Format card, keep ML** and Magic Lantern stays on it.
- **You want to go back:** use a card without Magic Lantern. To lock the camera again as it was, see [Turning the boot flag off again](INSTALL-DETAILS.md#turning-the-boot-flag-off-again).

How all this works, and the other tools, is in [Installation details](INSTALL-DETAILS.md).
