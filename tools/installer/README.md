# Card installer

A small program for Windows, Mac and Linux that prepares SD cards for Magic Lantern on the EOS R6 (firmware 1.9.0), one step at a time, for people who are not used to computers. It unlocks the camera, prepares a card, updates a card and repairs one.

It runs as the normal user and shows its page in the browser, from `127.0.0.1` only. For the one write that needs more rights (the flags in the first sectors of the card) it starts itself again with the system's own permission window. An update of a card that works never asks.

Before every write it checks that the card is still the one the user chose. A card pulled in the middle of an update still starts the camera: the old symbol file goes first and the new one comes last, and without it Magic Lantern loads no modules, so never those of another version.

## Build

Needs only [Go](https://go.dev/dl/) 1.27 or later, on any system:

```
go run ./build 0.1.0
```

`dist/` gets the files for Windows, Mac (Intel and Apple silicon in one app) and Linux, and their checksums. The Mac app is signed "ad hoc", without a developer account; the Windows program is not signed.

## Your own fork

To make the program install the releases of your own repository, change one file, [`project/project.json`](project/project.json), and build:

| Field | What |
|---|---|
| `repo` | your repository on GitHub, `owner/name` |
| `zip_prefix` | how the name of your release zip starts, up to the version: `magiclantern-eosr-R6-1.9.0-v` finds `magiclantern-eosr-R6-1.9.0-v0.6.3.zip` |
| `guide`, `troubleshooting` | the pages the program links to, inside your repository |
| `app_id`, `data_folder` | names of your own, so that two versions of the program on one computer don't share their permissions and backups |

All the links in the program come from there. The newest release is asked to GitHub, with the SHA-256 that GitHub gives for the zip. The file is built into the program: changing it later needs a new build.

Look also at these, they belong to the releases of this project:

- `internal/mlfiles/versions.json`: commit and version of the releases published so far. Empty it (`{}`) if yours are others: the newer ones are learned from your tags.
- `internal/mlfiles/modules.txt`: names of modules that an update may remove when they are no longer in the zip. Add yours.

The camera is **not** in that file. Firmware 1.9.0, its signature in the unlock script, the checks of `autoexec.bin` and the name of the symbol file belong together: for another camera all of them have to change, and be tried on it.

## Where things are

| Folder | What |
|---|---|
| `internal/app/web/texts.en.json` | every text of the page, to translate |
| `internal/app/web/page.js`, `pictures.js` | the screens and the drawings |
| `internal/app` | the local web server and the jobs |
| `internal/cardfiles` | what is on a card, copying a release to it, the unlock script |
| `internal/mlfiles` | releases: GitHub, the zip, which version an `autoexec.bin` is |
| `internal/bootsector` | the flags and the exFAT checksum, in memory; the tests compare it with `edit_card_flags.py` |
| `internal/helper` | the part with administrator rights, with all its checks |
| `internal/disk` | finding, opening, unmounting cards, one file for each system |

For a new release nothing has to change here: the newest one is found on GitHub by the name of its zip, and the names of versions come from the tags. When a module with a new name is added to the project, add it to `internal/mlfiles/modules.txt`.

## Tests

- **Linux**, everything on image files and loop devices: `sudo test/linux/run.sh <go program> <folder with release zips> <your user>`. The zips of v0.6.2 and v0.6.3 are needed.
- **Every screen in a browser**: `test/linux/serve.py` and `test/ui/ui.mjs`; how to start them is at the top of each file.
- **Mac**, on disk images: `test/macos/test.py`.
- **Windows**, on virtual disks: `test/windows/test.ps1`.

The programs for the tests are built with `-tags testdevices`: only they accept image files as cards. Never publish one of those.

## Licence

GPL version 2 or later, like Magic Lantern: see [`COPYING`](COPYING). The program contains parts of Go, whose licence is in `internal/app/web/licences.txt` and behind the link **Licences** in the program.
