Magic Lantern for the Canon EOS R6
==================================

[![Latest version](https://img.shields.io/github/v/release/simoneluconi/magiclantern-eosr?label=latest%20version&color=ff5a46)](https://github.com/simoneluconi/magiclantern-eosr/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/simoneluconi/magiclantern-eosr/total?label=downloads&color=565b64)](https://github.com/simoneluconi/magiclantern-eosr/releases)
[![Camera: EOS R6, firmware 1.9.0](https://img.shields.io/badge/camera-EOS%20R6%20%C2%B7%20firmware%201.9.0-565b64)](docs/r6/INSTALL.md)
[![License: GPL v2](https://img.shields.io/badge/license-GPL%20v2-565b64)](COPYING)

<a href="https://simoneluconi.github.io/magiclantern-eosr/#start"><img src="https://img.shields.io/badge/new-install%20and%20update%20tool-ff5a46?style=for-the-badge&labelColor=1d1f23" alt="New: install and update tool" height="42"></a>

**It sets up your card step by step, on Windows, Mac and Linux.** Already using Magic Lantern? It updates your card and keeps your settings.

**Canon RAW video up to 5.5K (5.3K in 3:2, with open gate), open gate 4K in 3:2 and 4:3, gyro data for Gyroflow, anamorphic preview, shutter angle, fine shutter, ALL-I, true 24.00p, two-hour clips, 40 MP pixel shift photos and more, on the original EOS R6 (firmware 1.9.0).**

Magic Lantern (ML) is free software that adds features to Canon cameras. It starts from the memory card
and runs next to Canon's firmware, which stays as it is. This is an unofficial version for the R6, with many
new features made for it, for video and photos.

> **A community project, still experimental.** It is separate from the official Magic Lantern:
> for questions and problems, write [here](https://github.com/simoneluconi/magiclantern-eosr/issues).
> The R6 code was written with the help of AI (it started from andrewpoison's LLM-assisted port and
> was extended with Claude), and every such commit says so. It has been tested on one camera, comes
> with no warranty (GPL, see [`COPYING`](COPYING)), and is not for work that matters yet.

<p align="center"><img src="docs/r6/img/cover.png" alt="Magic Lantern on the EOS R6: 5.5K RAW, open gate 4K, 4K DCI at 50p and 60p, clips up to 1:59:59, 24.00p, gyro data, anamorphic desqueeze, next to the camera's recording screen" width="100%"></p>

<p align="center"><img src="docs/r6/img/screens.png" alt="Four screens of the R6 with Magic Lantern: temperature, focal length and battery % on Canon's recording screen with the red frame; ML's bars while recording; the Movie menu; the info page used with an HDMI monitor" width="100%"></p>

## What's new on the R6

| | Feature | What you get |
|---|---|---|
| 🎥 | [**RAW&nbsp;video**](docs/r6/USAGE.md#movie--raw-video-crm) | **Canon RAW (.CRM)** movies with sound, from Canon's own RAW encoder, 23.98p to 59.94p. Up to **5.5K**: 5496x2904 at full sensor width, or **5328x3552, nearly the whole sensor in 3:2**, with open gate. *Module, experimental.* |
| 🎞️ | [**Open&nbsp;gate&nbsp;4K**](docs/r6/USAGE.md#movie--open-gate-4k-and-2400p) | Record the **whole sensor height**: 4096x2736 in 3:2, or 3840x2880 in 4:3 for anamorphic lenses. *Module, experimental.* |
| 🎦 | [**4K&nbsp;DCI&nbsp;at&nbsp;50p/60p**](docs/r6/USAGE.md#movie--4k-dci) | **4096x2160** from the **full sensor width**, at 50p and 59.94p. *Module, experimental.* |
| 🧭 | [**Gyro&nbsp;data&nbsp;for&nbsp;Gyroflow**](docs/r6/GYROFLOW.md) | The camera's **gyroscope and zoom** saved next to every clip, to stabilize it in Gyroflow. *Module, experimental.* |
| 🔬 | [**Pixel&nbsp;shift&nbsp;photos**](docs/r6/USAGE.md#shoot--pixel-shift) | **40 MP photos** with about twice the detail: the sensor moves between 8 shots, and a [web page](https://simoneluconi.github.io/magiclantern-eosr/pixelshift/) merges them (you'll find an example there). *Module, experimental.* |
| 🔭 | [**Anamorphic&nbsp;preview**](docs/r6/USAGE.md#display--anamorphic) | See your anamorphic lens **desqueezed** on the screen, in the viewfinder and on HDMI, also while recording. 1.25x to 2x. |
| 📐 | [**Shutter&nbsp;angle<br>and&nbsp;fine&nbsp;shutter**](docs/r6/USAGE.md#movie--shutter) | The shutter as on cinema cameras, **360° to 45°**, or the **speeds between Canon's**, one sensor line at a time, to clear the bands of LED lights and screens. In the menu or with the main dial, also while recording. The fine shutter works for [**photos**](docs/r6/USAGE.md#shoot--fine-shutter) too, with the bands shown live. |
| 🎬 | [**True&nbsp;24.00p**](docs/r6/USAGE.md#movie--open-gate-4k-and-2400p) | Cinema 24.00 fps in 4K UHD, with Canon's own 24.00p setting. *Module, experimental.* |
| ✂️ | [**ALL-I**](docs/r6/USAGE.md#movie--all-i) | Canon's own **For editing (ALL-I)**, hidden on the R6: 4K UHD and FHD up to 30p, also in Canon Log. *Module.* |
| ⏱️ | [**Clips&nbsp;up&nbsp;to&nbsp;1:59:59**](docs/r6/USAGE.md#movie--movmp4-time-limit) | **Two hours** in one clip up to 30p, and play it back on the camera. |
| 🌡️ | [**Heat&nbsp;timer**](docs/r6/USAGE.md#movie--heat-timer) | **2x, 3x or 4x**: slows Canon's time-based 4K limit, and a **reset** gives you the full time again. The real temperature sensors still protect the camera. |
| 🖥️ | [**REC&nbsp;with&nbsp;HDMI&nbsp;+&nbsp;screen**](docs/r6/USAGE.md#movie--movie-tweaks--rec-with-hdmi--screen) | Record to the card with the image on the camera screen and an HDMI monitor at once. |
| 📋 | [**Info&nbsp;screen&nbsp;with&nbsp;HDMI**](docs/r6/USAGE.md#display--info-screen-with-hdmi) | Clean picture on the HDMI monitor, your settings in big text on the camera screen. |
| 🔢 | [**Info&nbsp;on&nbsp;Canon&nbsp;screens**](docs/r6/USAGE.md#display--info-on-canon-screens) | Temperature, live focal length and exact battery % on Canon's own INFO screens, each with its ON/OFF. |
| 💾 | [**Format,&nbsp;keep&nbsp;ML**](docs/r6/USAGE.md#formatting-an-ml-card-in-the-camera) | Format the card from Canon's menu and ML is put back for you ("Format card, keep ML"). |
| 🗑️ | [**Erase&nbsp;on&nbsp;both&nbsp;cards**](docs/r6/USAGE.md#prefs--image-review-settings--erase-on-both-cards) | Recording to both cards? Erase a clip in playback and its copy on the other card goes too. |
| 🎯 | [**Face-only&nbsp;AF**](docs/r6/USAGE.md#focus--face-only-af) | In video, the focus stays put while nobody is in the frame, and follows again as soon as someone is back. |
| 📸 | [**REC&nbsp;in&nbsp;photo&nbsp;mode**](docs/r6/USAGE.md#movie--movie-tweaks--rec-in-photo-mode) | Press REC while shooting photos and the clip uses **your movie settings, manual exposure included**. Press it again and you're back to photos. |
| 🔁 | [**Movie&nbsp;Restart**](docs/r6/USAGE.md#movie--movie-tweaks--movie-restart) | At the time limit the camera saves the clip and starts the next one by itself. |
| 🔴 | [**Red&nbsp;REC&nbsp;frame**](docs/r6/USAGE.md#movie--movie-tweaks--recstby-notify) | A red frame around the screen while you record, on every INFO screen, as thick and as see-through as you like. |
| 💡 | [**Tally&nbsp;light**](docs/r6/USAGE.md#movie--movie-tweaks--tally-light) | The front lamp shows that you're recording, bright or faint, and can blink when the card or the battery is running out. |
| 🖼️ | [**Cropmarks**](docs/r6/USAGE.md#overlay--cropmarks) | Framing guides on the LiveView, including your own bitmaps. |

Each name opens its part of the guide. *Module* marks a feature that you [load first](docs/r6/USAGE.md#three-things-to-know-first).

## Also included

- **Histogram, waveform, vectorscope, false color and spotmeter**, in photo and movie mode, also while recording, with open gate too. The **RATE** button can switch them on and off while you film.
- **Vertical info**: hold the camera vertically and ML's info turns with it, for photos and movies.
- **ML's bars and menu**, also while recording: temperature, heat timer, battery in %.
- **Bluetooth with USB**: the phone stays linked (GPS, remote shutter) while the camera is connected to a computer. *Module.*
- **Red display** for night and astro, motion detect, screenshots, Lua scripts, file manager, file transfer over USB.

Zebras, focus peaking, the intervalometer, the bulb timer and silent shooting
(Canon's electronic shutter) are left to Canon, which already does them well. Not available:
dual ISO, MLV raw video, and Lua scripts that change camera settings.

## Getting started

Your camera must be on firmware **1.9.0** (**MENU**, the **wrench** tab, **Firmware**).

1. **Download the [install and update tool](docs/r6/INSTALL.md#the-easy-way-with-the-tool)** and follow it. The first time
   it also unlocks the camera: for that you need a card of 32 GB or less.
2. **Switch the camera on** and press the **Trash** button: that's the ML menu.

You can also do it [by hand](docs/r6/INSTALL.md#by-hand).

## Guides

- [Installing](docs/r6/INSTALL.md)
- [Using ML on the R6](docs/r6/USAGE.md): buttons, every feature, updating
- [Gyro data for Gyroflow](docs/r6/GYROFLOW.md): stabilize your clips in post, zoom included
- [Troubleshooting](docs/r6/TROUBLESHOOTING.md)
- [Overheating and the 29:59 limit](docs/r6/OVERHEAT.md)
- [File transfer over USB](docs/r6/USB-PTP.md), for experienced users

On the camera, press **INFO** on a menu entry for its help page.

## Research and developer notes

How the R6 extras work inside, and what was found along the way. For developers and the curious;
firmware addresses are for R6 1.9.0. All R6 docs are listed in [docs/r6](docs/r6/README.md).

| Notes | What's inside |
|---|---|
| [Open gate internals](docs/r6/OPEN-GATE-INTERNALS.md) | Open gate 4K on DIGIC X: sensor readout, LiveView pipeline, buffers, encoder and playback at 4096x2736 |
| [Video unlocks](docs/r6/VIDEO-UNLOCKS.md) | How ALL-I, true 24.00p and clips up to 1:59:59 were unlocked |
| [Hidden Canon features](docs/r6/HIDDEN-FEATURES.md) | 4K DCI (why Canon's own setting fails, and another way to 4096x2160), pre-recording, FHD 24.00p |
| [RAW video](docs/r6/RAW.md) | How the RAW module feeds Canon's CRM encoder, the CRM file, Canon's playback chain, the LiveView raw tap and data rates |
| [Porting notes](docs/r6/PORTING-NOTES.md) | patch_mmu, dials and the CameraConductor, redraw while recording, menu text widths |
| [Developer tools](tools/r6/ptp/README.md) | Drive the camera over USB: call functions, read memory, flash, screenshots |

## Problems and ideas

[Write here](https://github.com/simoneluconi/magiclantern-eosr/issues). For a problem, say which version you have and what you did, step by step, and
add the files in `ML/LOGS` on the card. If the camera froze, say how it came back (battery out, card out).

## Thanks

- The **Magic Lantern** developers, for ML and the DIGIC X groundwork: [magiclantern.fm](https://www.magiclantern.fm/)
- **andrewpoison**, for the first R6 1.9.0 port
- **Lucian Paraian**, for the [R6 RAW recorder](https://github.com/LucianParaian/magiclantern-r6-raw) behind the RAW video module
- **lclevy**, for the [Canon Basic examples](https://github.com/lclevy/cbasic_examples) behind the boot flag scripts
- The **CHDK** project, for the PTP protocol and `ptpcam`

GPL v2, like Magic Lantern. Canon and EOS are trademarks of Canon Inc.; this project is not
affiliated with Canon.
