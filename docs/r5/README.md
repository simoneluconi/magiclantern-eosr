# EOS R5 (firmware 2.2.1) documentation

Back to the [main README](../../README.md). For the original EOS R5 only, not the R5 C or R5 Mark II. Written with the help of AI.

An early port: Magic Lantern's menu, LiveView overlays, status pages and two modules. It never writes camera settings and does not patch
Canon's code. The code is in [platform/R5.221](../../platform/R5.221/README.md).

| Page | What's inside |
|---|---|
| [INSTALL](INSTALL.md) | Boot flag, card, first start, updating, going back |
| [USAGE](USAGE.md) | The menu, overlays, what to avoid |
| [PORTING-NOTES](PORTING-NOTES.md) | How start, menu and drawing work on the R5, with firmware addresses |
| [USB-PTP](USB-PTP.md) | A development build with USB: update, screenshots, reading memory |

## State

Tested on one R5 on 2026-12-28 with an RF 100-500mm, with both builds: the normal one, started from a card written in a card reader, and
the [development build with USB](USB-PTP.md), which most of the results come from.

| Feature | State |
|---|---|
| Magic Lantern's menu | Works with the camera's buttons, on the screen and in the viewfinder |
| Overlays: cropmarks, spotmeter, false colour, waveform, vectorscope | Work in photo and movie mode, on the screen and in the viewfinder |
| Debug menu: shutter count, task list, eight temperature sensors, free memory, screenshot | Works, read only |
| Modules: File Manager, Lua | Both load; the File Manager lists the card, a Lua script starts and prints. About 4.4 MB of 5 MB stay free with both |
| Settings | Saved on the card in `ML/SETTINGS` |
| Debug log | Works, also across a normal switch-off |
| Colour scheme of the menu | Works |
| Red REC frame | Works on the screen without icons; Canon's REC stays visible |
| Temperature and focal length on Canon's screens | Work in photo and movie mode, on the screen and in the viewfinder; see the limitations below |
| Boot flag scripts | Enable: works. Disable: never run on an R5 |
| Not tested | Red REC frame in the viewfinder and on Canon's screens with icons, other lenses, long LiveView sessions, a card in the CFexpress slot |

Not in this port: anything that changes camera settings or takes pictures, zebras, focus peaking and histogram (Canon has them), interval and
bulb timer, processor load and battery percentage, and the R6's video features, which patch Canon's code.

## Known limitations

**In the viewfinder, Magic Lantern's text covers some of Canon's.** The rear screen showed this only shortly after a recording
ended, on the screen without icons.

- On the screen without icons, Magic Lantern's bottom bar covers Canon's distance scale in photo mode with manual focus, and in movie mode
  the recording time and the stabiliser icon.
- With "Info on Canon screens", the temperature and focal length are on the numbers of the distance scale in movie mode with manual focus.
