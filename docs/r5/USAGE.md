# Using the port on the EOS R5 (2.2.1)

Back to [the R5 docs](README.md).

## The menu

The erase button opens and closes Magic Lantern's menu on the shooting screen and in the viewfinder, about 15 seconds after switching on.
Everywhere else it stays Canon's. Dials and SET move in the menu, half-pressing the shutter closes it.

| Page | On the R5 |
|---|---|
| Overlay | Cropmarks, spotmeter, false colour, waveform, vectorscope |
| Movie > Movie Tweaks | REC/STBY notify: red frame while recording, or a REC / STBY text |
| Display | Info on Canon screens: temperature, focal length |
| Modules | File Manager and Lua, off at first; a change needs a restart |
| Debug | All temperature sensors, free memory, shutter count, task list, screenshot, debug logs |

**Overlays** show only on Canon's INFO screen without icons: press INFO in LiveView until Canon's icons are gone (in the viewfinder until only
the exposure strip below the image is left). Cropmarks are for movie mode only, unless changed in their submenu.

**Red frame** and **Info on Canon screens** also show on Canon's screens with icons. Both are off at first.

**Debug logs** writes what Magic Lantern does to `ML/LOGS/DEBUG.LOG`. Switch it on before you report a problem.

**Lua** scripts can draw, read values and wait for buttons. What would change the camera is refused: settings, taking pictures, Canon's
functions by name.

## Switching off

Switch the camera off normally. After a power cut the next start says "Camera was not shut down cleanly" and leaves the modules out, once. Do
not take the battery out in the first 40 seconds after switching on: the next start then leaves Magic Lantern out, once.

With a computer connected, Canon locks the camera's buttons. Unplug the cable to use Magic Lantern's menu.
