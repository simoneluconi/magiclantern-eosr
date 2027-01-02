<div align="center">

# Magic Lantern for the Canon EOS R6

**RAW video, open gate 4K, gyro data, 40 MP photos and much more, on the original EOS R6.**

[![Latest version](https://img.shields.io/github/v/release/simoneluconi/magiclantern-eosr?label=latest%20version&color=ff5a46)](https://github.com/simoneluconi/magiclantern-eosr/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/simoneluconi/magiclantern-eosr/total?label=downloads&color=565b64)](https://github.com/simoneluconi/magiclantern-eosr/releases)
[![Camera: EOS R6, firmware 1.9.0](https://img.shields.io/badge/camera-EOS%20R6%20%C2%B7%20firmware%201.9.0-565b64)](docs/r6/INSTALL.md)
[![License: GPL v2](https://img.shields.io/badge/license-GPL%20v2-565b64)](COPYING)

<a href="https://simoneluconi.github.io/magiclantern-eosr/#start"><img src="https://img.shields.io/badge/new-install%20and%20update%20tool-ff5a46?style=for-the-badge&labelColor=1d1f23" alt="New: install and update tool" height="42"></a>

It sets up your card step by step, on Windows, Mac and Linux.<br>
Already using Magic Lantern? It updates your card and keeps your settings.

[Features](#features) &nbsp;•&nbsp; [Getting started](#getting-started) &nbsp;•&nbsp; [Guides](#guides) &nbsp;•&nbsp; [Problems and ideas](#problems-and-ideas)

</div>

<p align="center"><img src="docs/r6/img/cover.png" alt="Magic Lantern on the EOS R6: 5.5K RAW, open gate 4K, 4K DCI at 50p and 60p, clips up to 1:59:59, 24.00p, gyro data, anamorphic desqueeze, next to the camera's recording screen" width="100%"></p>

**Magic Lantern (ML)** is free software that adds features to Canon cameras. It starts from the memory card and runs next to Canon's firmware, which stays as it is. This is an unofficial version for the R6, with many new features made for it.

> [!IMPORTANT]
> **A community project, still experimental.** It comes with no warranty: not for work that matters yet.
> It is separate from the official Magic Lantern, so [write here](https://github.com/simoneluconi/magiclantern-eosr/issues) for questions and problems.

## Features

<table>
<tr>
<td width="33%" valign="top"><b>🎥 <a href="docs/r6/USAGE.md#movie--raw-video-crm">RAW video</a></b><br>Canon RAW with sound, up to <b>5.5K</b>, or 5.3K in 3:2</td>
<td width="33%" valign="top"><b>🎞️ <a href="docs/r6/USAGE.md#movie--open-gate-4k-and-2400p">Open gate 4K</a></b><br>The <b>whole sensor height</b>, in 3:2 or 4:3</td>
<td width="33%" valign="top"><b>🎦 <a href="docs/r6/USAGE.md#movie--4k-dci">4K DCI</a></b><br>4096x2160 at <b>50p and 60p</b>, full sensor width</td>
</tr>
<tr>
<td valign="top"><b>🧭 <a href="docs/r6/GYROFLOW.md">Gyro data</a></b><br>Saved next to every clip, to stabilize it in <b>Gyroflow</b></td>
<td valign="top"><b>🔬 <a href="docs/r6/USAGE.md#shoot--pixel-shift">Pixel shift</a></b><br><b>40 MP photos</b>, merged on a <a href="https://simoneluconi.github.io/magiclantern-eosr/pixelshift/">web page</a></td>
<td valign="top"><b>🔭 <a href="docs/r6/USAGE.md#display--anamorphic">Anamorphic preview</a></b><br>Desqueezed live, <b>1.25x to 2x</b>, also on HDMI with open gate</td>
</tr>
<tr>
<td valign="top"><b>📐 <a href="docs/r6/USAGE.md#movie--shutter">Shutter angle</a></b><br>360° to 45°, or a <b>fine shutter</b> against LED bands</td>
<td valign="top"><b>🎬 <a href="docs/r6/USAGE.md#movie--open-gate-4k-and-2400p">True 24.00p</a></b><br>The real <b>cinema rate</b>, in 4K</td>
<td valign="top"><b>⏱️ <a href="docs/r6/USAGE.md#movie--movmp4-time-limit">Two-hour clips</a></b><br>Up to <b>1:59:59</b> in one clip, up to 30p</td>
</tr>
</table>

<sub>RAW video, open gate, 4K DCI, gyro data, pixel shift and 24.00p are <i>modules</i>: you <a href="docs/r6/USAGE.md#three-things-to-know-first">load them first</a>, from the ML menu.</sub>

**And there's more.** Open a list, then click a name for its guide:

<details>
<summary><b>For filming</b>: ALL-I, heat timer, Movie Restart, face-only AF…</summary>
<br>

| Feature | What you get |
|---|---|
| [**ALL-I**](docs/r6/USAGE.md#movie--all-i) <sub><i>module</i></sub> | Canon's own *For editing (ALL-I)*, hidden on the R6: 4K and FHD up to 30p |
| [**Heat timer**](docs/r6/USAGE.md#movie--heat-timer) | Canon's 4K time limit runs 2x, 3x or 4x slower, and you can reset it. The temperature sensors still protect the camera |
| [**Movie Restart**](docs/r6/USAGE.md#movie--movie-tweaks--movie-restart) | At the time limit, the next clip starts by itself |
| [**Face-only AF**](docs/r6/USAGE.md#focus--face-only-af) | The focus stays put while nobody is in the frame |
| [**REC in photo mode**](docs/r6/USAGE.md#movie--movie-tweaks--rec-in-photo-mode) | Press REC while taking photos: the clip uses your movie settings |
| [**REC with HDMI + screen**](docs/r6/USAGE.md#movie--movie-tweaks--rec-with-hdmi--screen) | Record to the card with the image on both the camera and the monitor |
| [**Tally light**](docs/r6/USAGE.md#movie--movie-tweaks--tally-light) | The front lamp shows that you're recording, and warns when the card or the battery runs out |

</details>

<details>
<summary><b>On the screen</b>: histogram, waveform, false color, red REC frame, cropmarks…</summary>
<br>

| Feature | What you get |
|---|---|
| [**Exposure tools**](docs/r6/USAGE.md#overlays) | Histogram, waveform, vectorscope, false color and spotmeter, also while recording |
| [**RATE button**](docs/r6/USAGE.md#prefs--rate-button) | Switches the tool you choose on and off while you film |
| [**Info on Canon screens**](docs/r6/USAGE.md#display--info-on-canon-screens) | Temperature, focal length and battery % next to Canon's icons |
| [**Info screen with HDMI**](docs/r6/USAGE.md#display--info-screen-with-hdmi) | A clean picture on the monitor, your settings in big text on the camera |
| [**Vertical info**](docs/r6/USAGE.md#display--vertical-info) | Hold the camera vertically and ML's info turns with it |
| [**Red REC frame**](docs/r6/USAGE.md#movie--movie-tweaks--recstby-notify) | You always see that you're recording |
| [**Cropmarks**](docs/r6/USAGE.md#overlay--cropmarks) and [**frame guide**](docs/r6/USAGE.md#overlay--frame-guide) | Framing lines over the image, your own included |
| [**Red display**](docs/r6/USAGE.md#display--red-display-and-colour-schemes) | The whole screen in red, for night and astro |

</details>

<details>
<summary><b>Photos, cards and tools</b>: fine shutter for photos, format and keep ML, Lua…</summary>
<br>

| Feature | What you get |
|---|---|
| [**Fine shutter for photos**](docs/r6/USAGE.md#shoot--fine-shutter) | Clears the bands of LED lights and screens, shown live |
| [**Motion detect**](docs/r6/USAGE.md#shoot--motion-detect) | Takes a photo when something changes in the image |
| [**Format, keep ML**](docs/r6/USAGE.md#formatting-an-ml-card-in-the-camera) | Format the card in the camera and ML is put back for you |
| [**Erase on both cards**](docs/r6/USAGE.md#prefs--image-review-settings--erase-on-both-cards) | Erase a clip, and its copy on the other card goes too |
| [**Bluetooth with USB**](docs/r6/USAGE.md#debug--bluetooth-with-usb) <sub><i>module</i></sub> | The phone stays linked while the camera is connected to a computer |
| [**Lua scripts, file manager**](docs/r6/USAGE.md#modules-lua-scripts-and-the-file-manager) <sub><i>module</i></sub> | Small programs and a card browser, on the camera |

</details>

<p align="center"><img src="docs/r6/img/screens.png" alt="Four screens of the R6 with Magic Lantern: temperature, focal length and battery % on Canon's recording screen with the red frame; ML's bars while recording; the Movie menu; the info page used with an HDMI monitor" width="100%"></p>

## Getting started

1. **Check the firmware** on the camera: it must be **1.9.0**.
2. **Get the [install and update tool](https://simoneluconi.github.io/magiclantern-eosr/#start)** and follow its steps.
3. **Switch the camera on** and press <kbd>Trash</kbd>: that's the ML menu.

> [!TIP]
> The first time, use a card of **32 GB or less**. On the camera, <kbd>INFO</kbd> on a menu entry opens its help page.

## Guides

| I want to… | Read |
|---|---|
| **Install or update** | [Installing](docs/r6/INSTALL.md), with the tool or by hand |
| **Learn the buttons and the features** | [Using ML on the R6](docs/r6/USAGE.md) |
| **Stabilize my clips** | [Gyro data for Gyroflow](docs/r6/GYROFLOW.md) |
| **Know about heat and clip length** | [Overheating and the 29:59 limit](docs/r6/OVERHEAT.md) |
| **Copy files over USB** | [File transfer over USB](docs/r6/USB-PTP.md), for experienced users |
| **Solve a problem** | [Troubleshooting](docs/r6/TROUBLESHOOTING.md) |

<details>
<summary><b>For developers</b>: how the R6 extras work inside</summary>
<br>

| Notes | What's inside |
|---|---|
| [Open gate internals](docs/r6/OPEN-GATE-INTERNALS.md) | Sensor readout, LiveView pipeline, buffers, encoder and playback |
| [Video unlocks](docs/r6/VIDEO-UNLOCKS.md) | ALL-I, true 24.00p and clips up to 1:59:59 |
| [Hidden Canon features](docs/r6/HIDDEN-FEATURES.md) | 4K DCI, pre-recording, FHD 24.00p |
| [RAW video](docs/r6/RAW.md) | Canon's CRM encoder, the CRM file, data rates |
| [Porting notes](docs/r6/PORTING-NOTES.md) | patch_mmu, dials, redraw while recording, menu text widths |
| [Developer tools](tools/r6/ptp/README.md) | Drive the camera over USB |

</details>

## Problems and ideas

**[Write here](https://github.com/simoneluconi/magiclantern-eosr/issues)**, also just to ask. Want to take part? See [how to help](.github/CONTRIBUTING.md), with or without code.

> [!NOTE]
> For a problem, add your ML version, what you did, step by step, and the files in `ML/LOGS` on the card.

## Thanks

- The **Magic Lantern** developers, for ML and the DIGIC X groundwork: [magiclantern.fm](https://www.magiclantern.fm/)
- **andrewpoison**, for the first R6 1.9.0 port
- **Lucian Paraian**, for the [R6 RAW recorder](https://github.com/LucianParaian/magiclantern-r6-raw) behind the RAW video module
- **lclevy**, for the [Canon Basic examples](https://github.com/lclevy/cbasic_examples) behind the boot flag scripts
- The **CHDK** project, for the PTP protocol and `ptpcam`

---

<sub>The R6 code was written with the help of AI: it started from andrewpoison's LLM-assisted port and was extended with Claude, and every such commit says so. GPL v2 like Magic Lantern, with no warranty (see [`COPYING`](COPYING)). Canon and EOS are trademarks of Canon Inc.; this project is not affiliated with Canon.</sub>
