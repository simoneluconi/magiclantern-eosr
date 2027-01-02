# Card installer

A small program for Windows, Mac and Linux that prepares SD cards for Magic Lantern, one step at a time, for people who are not used to computers. It unlocks the camera, prepares a card, updates a card and repairs one. Now it knows one camera, the EOS R6 with firmware 1.9.0; others can be added.

It runs as the normal user and shows its page in the browser, from `127.0.0.1` only. For the one write that needs more rights (the flags in the first sectors of the card) it starts itself again with the system's own permission window. An update of a card that works never asks.

Before every write it checks that the card is still the one the user chose. A card pulled in the middle of an update still starts the camera: the old symbol file goes first and the new one comes last, and without it Magic Lantern loads no modules, so never those of another version.

## Build

Needs only [Go](https://go.dev/dl/) 1.27 or later, on any system:

```
go run ./build 1.2.3
```

The version is the one of the release it goes with, without `v`. Without a version the program says `dev`: a build to try, which never updates itself.

`dist/` gets the files for Windows, Mac (Intel and Apple silicon in one app) and Linux, and their checksums. The Mac app is signed "ad hoc", without a developer account; the Windows program is not signed.

## It updates itself

At the start the program looks at the newest release of `repo`. If the tag is a higher version than its own (`0.10.0` is higher than `0.9.0`) and the release has the file for this system and `SHA256SUMS.txt`, the page shows one line with a button. Without an answer from GitHub it says nothing. So every release must have:

- a tag that is the version, `v1.2.3` or `1.2.3`
- the three files and `SHA256SUMS.txt` from `dist/`, with their names unchanged, built with that version

If nothing has changed in the program, the files of the release before can be uploaded again: the program sees that they are the same and offers nothing.

On a click it downloads the file, checks it against `SHA256SUMS.txt` and against what GitHub says, writes the new program in a folder next to itself and asks it for its version. Only then the two change places. The new one starts, and takes over the address of the page; the old one ends when it has got an answer from it, and goes back to how it was if none comes. What was left is removed, at the next start too. It's a job like the others: never together with a card.

| System | How they change places |
|---|---|
| Linux | one step: there is a whole program under that name at every moment |
| Windows | a program that runs can't be overwritten, but it can be renamed: it becomes `… (old).exe` until it has ended |
| Mac | the whole app, in one step, or with two renames on a disk that can't do that. An app that the Mac runs from a temporary place, as after a download that was never moved, can't be replaced |

Where that isn't possible, the page gives the download instead. Later versions must keep `--version`, `--after-update`, `handoff.json` and the answer of `api/info`, because the older ones use them (`internal/app/program.go`).

## Your own fork

To make the program install the releases of your own repository, change one file, [`project/project.json`](project/project.json), and build:

| Field | What |
|---|---|
| `repo` | your repository on GitHub, `owner/name` |
| `guide`, `troubleshooting` | the pages the program links to, inside your repository |
| `program` | start of the names of the published files: `-Windows.exe`, `-Mac.zip` and `-Linux.tar.gz` follow. The Mac app has the same name, with spaces |
| `app_id`, `data_folder` | names of your own, so that two versions of the program on one computer don't share their permissions and backups |

All the links in the program come from there. The file is built into the program: changing it later needs a new build. If your releases or your camera are others, look at the camera's folder too.

## Another camera, or another firmware

Each camera with one firmware has a folder in [`cameras/`](cameras/), called as its platform in Magic Lantern: [`cameras/R6.190`](cameras/R6.190/). To add one, add a folder; no code has to change as long as the camera is unlocked in the same way, or needs no unlocking. The program then asks which camera and which firmware the user has, and recognises the cards by themselves.

| File | What |
|---|---|
| `camera.json` | `name` and `firmware` as the camera shows them; `zip_prefix`, how the name of the release zip starts, up to the version; `symbols`, the symbol file; `autoexec`, how its `autoexec.bin` is recognised: the lines `Camera   :` and `Firmware :` in it, the first bytes in hex, and `xor` if the build ends with the checksum word. `repo` only if its releases are in another repository |
| `unlock` in `camera.json`, and the folder `unlock/` | how the camera is made to start from a card, once. Leave it out if nothing is needed. The method `script` puts the files of `unlock/` on a FAT32 card of 32 GB or less marked `SCRIPT`; `answer` is the file the camera writes, `begins`, `ok` and `mismatch` what it says in it |
| `texts.en.json` | the texts that are different for this camera: where to find the firmware, the steps on the camera, what to press. Anything from `internal/app/web/texts.en.json` can be changed here. `{camera}` and `{firmware}` become its name and number |
| `versions.json` | commit and version of the releases published so far, `{}` for none: the newer ones are learned from the tags |
| `modules.txt` | names of all modules ever shipped: only these may be removed by an update |

Two firmwares of one camera are two folders with the same `name`. Who updates the camera's firmware can update the same card.

A camera that is unlocked in **another way** needs a new method: in `cameras/cameras.go` and in the jobs of `internal/app/app.go`. In `cameras/testports` there is a made-up camera with two firmwares and nothing to unlock, for the tests.

Before publishing a new camera try everything on a real one: a wrong `unlock` or a card marked to start without a whole `autoexec.bin` can stop it at power-on, until the battery is taken out.

## Where things are

| Folder | What |
|---|---|
| `internal/app/web/texts.en.json` | every text of the page, to translate |
| `internal/app/web/page.js`, `pictures.js` | the screens and the drawings |
| `cameras` | what is special for each camera |
| `internal/app` | the local web server and the jobs |
| `internal/cardfiles` | what is on a card, copying a release to it, the unlock script |
| `internal/mlfiles` | releases: GitHub, the zip, which version an `autoexec.bin` is |
| `internal/bootsector` | the flags and the exFAT checksum, in memory; the tests compare it with `edit_card_flags.py` |
| `internal/selfupdate` | putting a newer version of this program in its place |
| `internal/helper` | the part with administrator rights, with all its checks |
| `internal/disk` | finding, opening, unmounting cards, one file for each system |

For a new release nothing has to change here: the newest one is found on GitHub by the name of its zip, and the names of versions come from the tags. When a module with a new name is added to the project, add it to the camera's `modules.txt`.

## Tests

- **Linux**, everything on image files and loop devices: `sudo test/linux/run.sh <go program> <folder with release zips> <your user>`. The zips of v0.6.2 and v0.6.3 are needed.
- **Every screen in a browser**: `test/linux/serve.py` and `test/ui/ui.mjs`; how to start them is at the top of each file.
- **Mac**, on disk images: `test/macos/test.py`.
- **Windows**, on virtual disks: `test/windows/test.ps1`.
- **The update of the program itself**, on all three, with the real packages: `test/update.py`.

The programs for the tests are built with `-tags testdevices`: only they accept image files as cards. Never publish one of those.

## Licence

GPL version 2 or later, like Magic Lantern: see [`COPYING`](COPYING). The program contains parts of Go, whose licence is in `internal/app/web/licences.txt` and behind the link **Licences** in the program.
