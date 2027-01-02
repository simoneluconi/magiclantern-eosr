# Magic Lantern Webcam

A Canon camera as a webcam, over the USB cable, on Windows, Mac and Linux. It needs Magic Lantern on the camera, with the module `usbcam` ([modules/usbcam](../../modules/usbcam)). The module works on the EOS R6 with firmware 1.9.0; other cameras can be added.

A double click opens one page in the browser. It finds out by itself what is missing, shows one step at a time, and goes on when it's done. Other programs, like OBS, get the picture from an address on this computer. Nothing to install: no driver, no administrator rights.

## Build

[Go](https://go.dev/dl/) 1.27 or later, on any system:

```
go run ./build 1.2.3
```

`dist/` gets one file for Windows, one for the Mac (Intel and Apple silicon) and one for Linux, and their checksums. The Mac app is signed "ad hoc", the Windows program is not signed.

## How it works

| Part | What |
|---|---|
| `internal/camera` | the camera's commands (PTP), and the way to them on each system |
| `internal/app/engine.go` | follows the camera and the person's choices; the only part that talks to the camera |
| `internal/app/server.go` | the page, and the pictures for other programs |
| `internal/app/web` | the page; all its texts are in `texts.en.json` |
| `cameras` | drawings and words of each camera |
| `project` | names and links of this project |

The way to the camera:

| System | Through |
|---|---|
| Windows | Windows' own camera driver (WPD), which passes our commands on |
| Linux | the USB device file. The program asks the desktop to let the camera go, and, if it's needed, for the permission to use it, once |
| Mac | the Mac's own camera service (ImageCaptureCore), which passes our commands on |

Each picture is a JPEG made by the camera: the program hands it on as it is.

The module answers one PTP operation, `0x9998`: parameter 1 is `1` for the state, lines of `name=value`, or `2` to change something. So the program knows no address of the camera, and works with every build of Magic Lantern that has the module. The same question, asked again and again, tells the module that the program is there. When it stops, the module puts the person's own camera settings back. The larger picture is there only while somebody takes the pictures, this program or another one.

Only this computer can reach the program. The page has a secret in its address that changes at every start. The address for OBS stays the same, so that OBS finds it again, and has a secret of its own. Requests that come from other web sites are refused.

## Another camera

The camera does the work: its module needs a file for it first, see [PORTING.md](../../modules/usbcam/PORTING.md). It tells the program which sizes and frame rates there are, and the program shows only those. Without more, the page already works, with general words and no drawing of the camera.

For the rest add a folder to `cameras`, called as the platform of Magic Lantern (`R6.190`):

| File | What |
|---|---|
| `camera.json` | its name, its name over USB (the program's log shows it), firmware, USB product number |
| `texts.en.json` | what the page says differently: where the dial is, which button opens Magic Lantern's menu, and a page for each word that the module's `blocked()` can give |
| `camera.svg` | the back of the camera. What can be pointed at has the class `part` |
| `dial.svg` | the mode dial on movie |

`go test ./cameras` checks them.

## Your own fork

Change `project/project.json`: the repository, its guide, the page with the install tool, the program's name.

## Tests

- `go test ./internal/camera ./cameras ./project`, and with a pretend camera `go test -tags fakecam ./internal/app`
- Every screen in a browser: `go build -tags fakecam -o fake . && python test/ui/ui.py ./fake shots`
