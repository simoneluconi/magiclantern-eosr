# Installation details

How the installation on the EOS R6 (1.9.0) works, and the other tools. To install Magic Lantern, follow the [installation guide](INSTALL.md).

Back to [README](../../README.md). See also [TROUBLESHOOTING.md](TROUBLESHOOTING.md).

Two things make the camera start ML from a card:

- the camera's **boot flag**, a setting inside the camera, turned on once with a small Canon Basic script;
- two markings on the card, the **card flags**, next to the ML files.

ML itself runs only on firmware **1.9.0**.

## The boot flag

The script is in [`tools/r6/bootflag-enable/`](../../tools/r6/bootflag-enable/): [`script.req`](../../tools/r6/bootflag-enable/script.req), a text file containing exactly `for DC_scriptdisk`, and [`extend.m`](../../tools/r6/bootflag-enable/extend.m), which turns the boot flag on only if the firmware is R6 1.9.0 and writes the result to `BOOTFLAG.TXT` on the card.

- Scripts ran **only from card slot 2**, and only from a card of **32 GB or less formatted FAT32** (the camera formats these cards that way) with the `SCRIPT` flag.
- No `BOOTFLAG.TXT` on the card: the script did not run. `signature mismatch, boot flag NOT changed`: the firmware is not 1.9.0.

> **Important:** once the boot flag is on, a card with `BOOTDISK` but no `autoexec.bin` **makes the camera hang at power-on**. Some guides set `EOS_DEVELOP` and `BOOTDISK` on the script card too: `SCRIPT` alone is enough.

### Turning the boot flag off again

Do [part 1 of the guide](INSTALL.md#part-1-unlock-the-camera) again with the two files from [`tools/r6/bootflag-disable/`](../../tools/r6/bootflag-disable/). This script writes no `BOOTFLAG.TXT`. After that, the camera ignores ML cards.

## The card flags

The camera recognises special cards by short text markings at fixed places in the card's boot sector:

| Flag | Purpose | FAT32 offset | exFAT offset |
|---|---|---|---|
| `SCRIPT` | run a Canon Basic script | 0x1F0 | not supported |
| `EOS_DEVELOP` | ML boot card | 0x47 | 0x82 |
| `BOOTDISK` | ML boot card | 0x5C | 0x7A |

On exFAT, the flags go into both the main boot region (sectors 0-11) and the backup boot region (sectors 12-23). The boot-region checksum in sectors 11 and 23 must then be recomputed (bytes 106, 107 and 112 are skipped). If you don't recompute it, the card can become unreadable.

The ML card can be any SD card, FAT32 or exFAT (cards larger than 32 GB become exFAT when the camera formats them), in slot 1 or 2. The flags stay when you update ML.

## The tools

Double-check the drive letter or device name every time. Writing to the wrong disk can destroy its data.

- **The [install and update tool](../../tools/installer)** does all the steps, flags included, and checks that the card is still the same one before every write. Its source, its tests and how to adapt it to a fork are in that folder.
- **[`edit_card_flags.py`](../../tools/card-flags/edit_card_flags.py)**, the one in the guide, for Windows, Mac and Linux. It works on FAT16, FAT32 and exFAT, and takes the card's partition: `E:` on Windows (as Administrator), `/dev/disk4s1` on a Mac, `/dev/sdX1` on Linux. Use the version in this repository: older ones compute the exFAT checksum wrongly.
- **Other Windows scripts** in [`tools/r6/`](../../tools/r6/), to run as Administrator. They save a backup of the sectors they change and read them back to verify. How to start each one is at the top of its file.
  - `write_script_flag.py` writes `SCRIPT` on a FAT32 card, and also into the sector just before the partition, where Canon looks on larger cards.
  - `write_boot_flags.py` writes `EOS_DEVELOP` and `BOOTDISK` on FAT32, `write_exfat_boot_flags.py` on exFAT. They refuse to run if `autoexec.bin` is not on the card yet.

## Good to know

- **On Windows, eject the card before you pull it out or write the flags**, and wait until Windows says it can be removed. In testing, data not written yet was lost: that damaged the card's file system, and the card then hung the camera at power-on. Writing the flags disconnects the card for a moment, so check afterwards that `autoexec.bin` and the `ML/` folder are still complete.
- A read-only `chkdsk E:` should report no problems. Errors that show up only in "System Volume Information" appear to be harmless.
- macOS leaves small hidden files whose names start with `._` on the card: ML ignores them.
