# Using Magic Lantern on the EOS R6

Back to [README](../../README.md).

## Opening and using the ML menu

| Action | Button |
|---|---|
| Open / close the ML menu | **Trash (erase)** |
| Change the selected item ("SET") | **SET**, or **joystick centre** |
| Move around | joystick, rear dial |
| Change tab | main (top) dial |
| Open a submenu | **Q** (RATE also acts as Q inside the ML menu) |

Trash and the joystick centre were confirmed on the camera. The other rows follow the usual ML conventions and the R6 button map in the code. If something behaves differently, please report it.

The ML menu draws on top of Canon's own screens. It also opens while a movie is recording. While the menu is open, the dials and the lens control ring only move the ML menu; they don't change exposure. When the menu closes, Canon redraws its screen, including the REC indicator.

In SET's pick lists and edit mode the other menu items are hidden until you press SET again. Change the value with the rear dial or the joystick.

## Features

Only features the R6 does not have already are enabled. Every new option starts off, or on "Canon".

### Movie > MOV/MP4 time limit

- Choices: shorter limits, **29:59 (default)**, **45 min**, **59:59**, **1:29:59** and **1:59:59**.
- Up to 30p a clip can last up to 1:59:59. At 50/60p it stops at 59:59 at most.
- Recording to two cards at once (Canon's *Rec. to multiple*): up to 59:59 up to 30p, 29:59 at 50/60p, 7:29 at high frame rate. Two clips at once need twice the memory, so ML uses lighter patches. It switches by itself when you change the setting.
- The shooting screen shows the remaining time in minutes, for example 119:59, as Canon's recording counter does.
- High Frame Rate (100/120p): with a limit above 29:59 it records up to 29:59; with 29:59 (default) or less it keeps Canon's 7:29. A 10-minute 100p clip was recorded and played on a PC. An 8-minute 119.88p clip ran past 7:29 without a stop, and the camera shows its whole length and starts it; playback on the camera past the 7:29 point is not tested yet.
- Above 29:59 ML also patches Canon's movie writer (its per-clip tables, the audio tables and the 8 MB index buffer). Without that the camera would stop with Err 70 after the limit, or leave an unplayable file.
- It also lets Canon's player open clips over 30 minutes; without that the camera says "Cannot playback movie".
- Tested: a 60-minute FHD 50p clip on exFAT stopped at 59:59, played fine on a PC and plays back on the camera. The 2-hour limits were tested at 1/16 scale (every table scaled down, clips stopped cleanly at the limit and played on the camera); a full 2-hour clip is not tested yet.
- Don't trim clips over 30 minutes on the camera: Canon's movie editor keeps its own limits.
- The limit can't be changed while recording. It takes effect from the next clip.
- At the limit ML ends the clip as the REC button does, so Canon's "Movie recording stopped" screen, which blocks REC until you press a button, no longer appears: you can record again at once. With **29:59 (default)** Canon's screen stays, unless **Movie Restart** is on.
- To go on by itself with the next clip: **Movie Tweaks > Movie Restart** (below).
- Heat still applies: in 4K the heat timer (below) or the temperature sensors may stop the clip earlier.

### Movie > Heat timer

- **Default / 2x / 3x / 4x.** Slows down Canon's time-based heat budget, the timer behind the 30 / 40 minute 4K limits. On camera 2x halved the drain rate (4K 25p).
- The real temperature sensors are not touched: the camera still warns, stops and shuts down on temperature. See [OVERHEAT.md](OVERHEAT.md).
- Can't be changed while recording.

### Movie > Reset heat timer

- Press **SET** to give the heat timer its full time again, also while recording, or when it is at 0 and the camera refuses to record. The entry shows the minutes left.
- If the timer runs out during a clip, Canon shows its overheat warning and switches the camera off. Turn it on again, then reset.
- For when the camera has had time to cool down, or has a fan. The temperature sensors are not reset: if the camera is really hot, it still warns, stops and shuts down.

### Movie > Movie Tweaks > REC in photo mode

- **Movie settings**: press REC with the mode dial on a photo position and the clip is recorded with your movie mode settings, manual exposure included. Press REC again and you are back in photo mode, with your photo settings.
- Recording starts a bit less than a second after the button, about 3 seconds with open gate. "REC: starting..." shows meanwhile; REC again cancels.
- It records what movie mode would: open gate, 24.00p, RAW video, ML's shutter and Movie Restart work from photo mode too.
- Turning the mode dial ends the clip, and the camera goes to the mode you turned it to.
- **Default**: REC in photo mode records with automatic exposure.

### Movie > Movie Tweaks > REC with HDMI + screen

- With Canon's HDMI display set to **camera + external monitor**, the image is on both screens. Turn this on to record to the card that way too, 4K 50p included.
- An external recorder still starts too if Canon's HDMI REC command is on.
- Unplugging HDMI stops the clip, which is saved normally.
- In this mode Canon's REC indicator reads **HDMI**, also without the cable: the clip still goes to the card. With this option off, Canon's camera + external monitor setting does not record to the card even with the cable out: set HDMI display back to monitor only.

### Movie > Movie Tweaks > Tally light

- The AF lamp on the front of the camera tells whoever is in front of it what the camera is doing:
  - **REC**: on for as long as the camera is recording, steady.
  - **Warnings**: off, and it blinks only when something needs you, also before you press REC.
  - **REC + warnings**: both.
- **Slow blink**: 6 minutes of recording or less left on the card. **Fast blink**: the battery is low, or the card has less than a minute left (or can't record).
- **Tally REC brightness**: **Full**, or **Low** for a faint light that doesn't disturb in dark scenes or with a subject close to the lens. The warnings always blink at full brightness.

### Movie > Shutter

Choose how the shutter is set in movie mode **M**: **Default** (Canon's speeds), **Angle** or **Fine**. Both work while recording, with open gate and at 100/120p. Turn the **main dial** in LiveView, or use the submenu (**Q**).

- **Angle**: an angle of the frame, as on cinema cameras: **360°, 270°, 180°, 172.8°, 144°, 90°, 45°**. It stays the same when you change the frame rate: 180° is 1/50 at 25p, 1/47.95 at 23.98p, 1/100 at 50p, 1/200 at 100p.
- **Fine**: the speeds between Canon's, for LED lights and screens that show bands. It starts from Canon's shutter speed; turn the main dial slowly until the bands are gone. Each click is one line of the sensor: about 0.2 % at 1/50, 4 % at 1/1000. **Fine speed** in the submenu goes by 1/3 stop. The speed stays the same when you change the frame rate, if it fits in the frame.
- **Main dial** in the submenu: **ML shutter** (the dial steps the angle or the fine speed) or **Default** (the dial keeps what Canon's Customize Dials gives it, e.g. the aperture).
- Canon's shutter setting is not used meanwhile and stays where it was. ML's bars and the HDMI info screen show the angle or the fine speed, and Canon's own screens show the real speed (e.g. 1/47.9). **Default** gives Canon's shutter, and the main dial, back at once.
- Exact to one sensor line: 180° at 25p measured 1/49.97 on the camera. 360° gives 359°, the longest the sensor allows.
- An exact angle can show bands under 50 Hz lights (180° at 23.98p, for example); at 25p and 50p, 180° is flicker-free.
- The clip's metadata keeps Canon's shutter setting (e.g. 1/80).

### Focus > Face-only AF

- In video, Movie Servo AF holds the focus while nobody is in the frame, and follows again as soon as someone is back.
- **Face**: holds when no face is seen; a face in profile is still followed. **Eyes**: holds when no eyes are seen, a little sooner when someone walks out; a face in profile holds too.
- Set Canon's AF to **Face+Tracking**, Subject to detect **People** (and Eye detection on, for Eyes), with Movie Servo AF on and the lens in AF. It works while recording too.
- Canon's **Pause Movie Servo AF** button still works: a pause you make with it stays until you release it.

### Movie > Open gate 4K and 24.00p

- From the modules **opengate** (the whole sensor height: 4096x2736 in 3:2, or 3840x2880 in 4:3 for anamorphic lenses; 25p, 29.97p, 23.98p) and **fps24** (true 24.00p in 4K UHD). Load them in the **Modules** tab, then turn the entry on in the Movie menu. Together they give open gate at 24.00p.
- How to set the camera for each one is on its info screen: select the module in the **Modules** tab and press **Q**.
- Open gate clips play on the camera with the whole picture, on the screen and in the viewfinder: **Playback** in the open gate submenu, ON by default. It works with the open gate entry OFF too. Change it outside playback.
- The open gate is remembered: at power-on it turns on by itself. In photo mode it turns off, and back in movie mode it is on again after a second or two, with the size you chose. Canon's menu shows for a moment while it turns on: that is the LiveView restarting with the open gate.
- Open gate needs Canon's **Movie digital IS** off (the lens and sensor IS work). Turned on, it turns the open gate off at once; the entry waits and says so, and turning digital IS off brings the open gate back.
- Canon's **Clarity** and **Auto Lighting Optimizer** can stay on, but they have no effect on the open gate picture.
- **HDMI** (open gate submenu): an external monitor or recorder gets the **whole frame** with bars at the sides, or **16:9, full screen**: the centre of the frame fills the HDMI picture, 3840x2160 included. The clip on the card and the camera's own screen keep the whole frame. Each has the fast open gate readout, so less rolling shutter than Canon's 4K at 24, 25 and 30p.
- With Display > Anamorphic on, HDMI always shows the whole desqueezed frame.

### Movie > 4K DCI

- From the module **dci4k**: **4096x2160** (17:9) at **50p and 59.94p**, from the full sensor width. Canon's 4K cuts 6% off the sides.
- Set Canon's movie size to 4K 50p or 59.94p, with movie cropping and **Movie digital IS** off, then turn the entry ON. It is on when the menu closes, and it is remembered.
- Canon Log (10-bit H.265) and H.264 both work, and the clips play on the camera. Canon's screens still say 4K UHD.
- The screen, the viewfinder and HDMI show the whole 17:9 picture, with thin bars above and below. ML's overlays, Canon's AF frames and touch follow it.
- **REC in photo mode** uses it too, if your movie settings are 4K 50p or 59.94p.
- With any other size or frame rate it waits, and open gate can be on at the same time: open gate up to 29.97p, 4K DCI at 50p and 59.94p. For 4096x2160 up to 29.97p, crop an open gate 3:2 clip.

### Movie > ALL-I

- From the module **alli**. Turn it ON, then choose **For editing (ALL-I)** in Canon's Movie rec. quality menu: 4K UHD and FHD, 23.98p, 25p and 29.97p.
- Also in Canon Log and HDR PQ (10-bit H.265, 4:2:2).
- 4K ALL-I is 470 Mbps, about 60 MB/s: use a V90 card. FHD is 90 Mbps (135 Mbps in 10-bit).
- Turn it OFF: once the ML menu is closed, an ALL-I setting goes back to IPB of the same size and rate. The same happens at start-up if the entry is OFF.
- High Frame Rate is IPB: turning it on with an ALL-I setting gives Canon's High Frame Rate setting.
- Not together with open gate.
- Tested in Canon Log, 4K and FHD 25p: every frame is an I-frame (4K about 440 Mbps), and the clips play on the camera.

### Movie > RAW video (CRM)

- From the module **crmraw**: Canon RAW movies (.CRM, Canon's lossy CRX), made by Canon's own RAW encoder. Premiere Pro opens them like Canon's Cinema RAW Light files.
- Put a fast card in the slot without ML: the takes go there (slot 2 when ML is in slot 1; the menu says which one). ML stays on its own card.
- Turn it ON, then in movie mode (23.98p, 25p, 50p or 59.94p) **REC** starts and stops a take. While it records, the screen shows a red dot, REC and the take's time (and the buffer in %, once it fills), then "Saving" while the rest goes to the card. The **red frame** and the **tally light** come on too, if you use them. ML's menu can be opened during a take; Canon's MENU, playback and Q buttons do nothing until it is saved.
- **Format** (in the submenu, **Q**). A new format takes effect after a restart.

  | Format | Size | Frame | Rates |
  |---|---|---|---|
  | **5.3K 3:2 open gate** | 5328x3552 | 1.03x crop, 3:2 | 23.98p, 25p; needs **Open gate 4K** on |
  | **5.5K 17:9** | 5496x2904 | full width | 23.98p, 25p |
  | 5.5K 2.86:1 | 5496x1920 | full width | all |
  | 5K 2.39:1 | 5120x2144 | 1.07x crop | all |
  | **4.3K 16:9** (default) | 4352x2448 | 1.26x crop | all |
  | 4K 16:9 | 4096x2304 | 1.34x crop | all |
  | 4K DCI | 4096x2160 | 1.34x crop | all |
  | UHD | 3840x2160 | 1.43x crop | all |

- The help line under **Format** shows the size, crop and rates; the menu and REC say why a format can't record right now.
- Card speed: 4352x2448 needs about 65 MB/s at 23.98p and 25p, 135 MB/s at 50p and 160 MB/s at 59.94p; 5.5K 17:9 and 5.3K 3:2 about 150 MB/s at 25p. A fast UHS-II card kept up with 60-second 5.5K takes. When the card is slower, the camera buffers about 2 GB: on a V60 card that is about 30 s at 50p.
- 59.94p needs **Movie Servo AF: Disable** (AF menu); the module tells you if it is on.
- **Sound**: Canon's mic or jack, 48 kHz stereo.
- The takes are `DCIM/100CANON/MVI_nnnn.CRM`, with the exposure, the lens and the date, time and time zone of the take. They show up in Canon's playback but don't play there. A short log of each take (`MVI_nnnn.TXT`) goes to the card root; **Last take** in the submenu says how the last one ended.
- **Open gate**: RAW records its own **Format**, so while RAW is ON the open gate turns off by itself; it comes back when you turn RAW off. Only **5.3K 3:2 open gate** uses it: with that format, set **Open gate 4K** on.
- With 24.00p on, REC records Canon's own movie; turn it off for RAW.
- Turning the camera off while it saves keeps the frames already on the card.
- Premiere opens CRM files as Canon Log 2 / Cinema Gamut: choose Canon Log 3 in its Canon RAW source settings if you prefer.

### Movie > Gyro data (Gyroflow)

- From the module **gyrolog**: the camera's gyroscope, accelerometer and lens focal length, saved next to each clip as `<clip>.jsonl`, to stabilize it in Gyroflow. Zoom during the take and open gate included.
- Turn it ON and record as usual. Turn the lens IS, the body IS and Movie digital IS off.
- In Gyroflow: open the clip, **Motion data → Open file** with the `.jsonl`, then **Auto sync**. The full guide: [Gyro data for Gyroflow](GYROFLOW.md).

### Overlay > Cropmarks

- Framing lines over the LiveView, from the bitmaps in `ML/CROPMKS` on the card. Press **Q** on the entry to choose one; you can add your own BMPs.
- They need Global Draw. In movie mode they are drawn over the 16:9 image.

### Overlay > Frame guide

- A frame of the chosen ratio over the movie image: **16:9, 4:3, 1.85:1, 2:1, 2.39:1, 1:1, 4:5, 9:16**. Outside it the image is darkened, so you see at once what a crop keeps.
- It fits whatever image the camera shows: the 16:9 movie image, open gate 3:2 and 4:3, and the Display > Anamorphic preview (there it frames the desqueezed image).
- It needs Global Draw, in movie mode, on the LCD or in the EVF. It can be on together with a cropmark bitmap.

### Movie > Movie Tweaks > Movie Restart

- When a clip reaches the **MOV/MP4 time limit**, the camera saves it and starts the next one by itself, until you press REC or the card is full.
- About 0.3 s are missing between two clips, sometimes up to 2 s: now and then Canon starts a recording late.
- The next clip starts only when the previous file is closed, however long that takes.
- It restarts only after the time limit: not after the REC button, a full card, a slow card or an error.
- It works with every limit, also 29:59 (default).
- Canon's recordings only: RAW video (CRM) has no such limit.

### Movie > Movie Tweaks > REC/STBY notify

- **Red frame**: a red frame around the screen for as long as the camera is recording. It comes up with REC and goes at the stop.
- **Red frame size** (1 to 16) sets how thick it is. The frame of Display > Info screen with HDMI has the same thickness.
- **Red frame opacity** (10% to 100%): below 100% the image shows through the frame, so you still see its edges. Try 40%.
- The frame is in the same place for every format and INFO screen. In the viewfinder it stays above Canon's row of settings.
- **Red Crossout**: a crossed red box with "NOT RECORDING" over the image until you press REC. Nothing on the image while recording.
- **REC/STBY**: a small label at the top right, white on red "REC" while recording, "STBY" when not.
- **Frame + REC/STBY**: the red frame and the label together.
- All of them need Global Draw. The red frame shows with every Canon INFO screen: with Canon's icons on it goes to the edge of the screen, so it doesn't cover them. The others need Canon's clean INFO screen. Only the display has them, not the clip.

### Temperatures and the LiveView top bar

- **Debug > Internal Temp** lists the temperature sensors, Canon's overheat status, the movie heat timer (minutes left) and the heat budget.
- With **Overlay > Global Draw** on and Canon's **clean INFO screen**, ML's top bar shows the temperature, and in movie mode the heat timer and budget. These are hidden in Full HD, where Canon has no heat timer. In movie mode the right end of the top bar is always left free for Canon's REC indicator. If the bar is full, the clock is hidden first.
- Next to Canon's REC indicator, the top bar shows the recording time as Canon does: in standby what is left on the card, in hours and minutes (1h23), and while recording the length of the clip. What is left is Canon's estimate; open gate clips are larger, so they fill the card sooner. In the viewfinder Canon shows both.
- The battery icon at the right of the bottom bar shows the exact charge in %, as in Canon's Battery info menu, updated every 10 seconds. Its colour follows Canon's levels: full and 3 bars in white, half and a quarter in yellow, low and empty in red. **Debug > Battery level** also estimates the time left; the estimate is reliable once the charge has dropped by a couple of percent.
- After a mode change (photo/movie, mode dial), ML waits 3 seconds while Canon shows its own info.

### Overlays

**Spotmeter**, **False color**, **Histogram**, **Waveform** and **Vectorscope** in the Overlay menu. They need Global Draw and Canon's clean INFO screen. They work in photo and movie mode, also while recording.

- **Histogram**: in RGB or brightness only, with a dot when a colour clips. Canon hides its own while recording, this one stays. It counts the whole frame, open gate 3:2 and 4:3 included, and shows the levels that are recorded: with Canon Log, those of the log signal.
- **Spotmeter**: in the centre, or on the AF point with **Spot Position: Focus box** (Canon's AF method on Spot or 1-point AF, for example; with Face+Tracking it stays in the centre).
- The others read the image with normal tones, also with Canon Log. With open gate they cover the central part of the frame, without a band at the top and one at the bottom.
- To switch them on and off while you film: **Prefs > RATE button**, below.

In movie mode they cover the 16:9 image, and ML's bars sit in the black bands above and below it. For about 2 seconds after a photo/movie change they are not drawn. They don't draw under ML's own graphics (bars, the spotmeter box). In the viewfinder, ML draws on Canon's first INFO screen there (the one with only the exposure below the image); Canon's own info can still leave gaps in ML's bars.

### Modules: Lua scripts and the file manager

1. Open the **Modules** tab, select **lua** and/or **file_man** and press **SET** to mark them for loading.
2. Restart the camera: modules are loaded at start-up. If something goes wrong while loading, hold **SET** while powering on to start without modules.
3. **file_man** adds **Debug > File Manager**, a browser for the card. It can also delete files.
4. **lua** adds the **Scripts** tab, with one entry per `.lua` file in `ML/scripts` on the card. Select a script, press **Q** and choose **Run Script**. **Autorun** starts it at every power-on.
   - The example scripts (calc, pong, sokoban, menutest, hello...) were tested.
   - Scripts that change camera settings or take pictures fail, because this build does not allow property writes. Avoid **api_test**: it tests those calls too.
   - Script tasks get at most 32 KiB of stack on the R6.

### Display > Anamorphic

- Shows the image desqueezed for anamorphic lenses: **1.25x, 1.33x, 1.5x, 1.6x, 1.8x and 2x**. It works on the screen and in the viewfinder, in photo and movie mode, at full resolution and frame rate, also while recording. At power-on it is there from the start (Canon's menu may show for a moment).
- Canon's display does the stretch itself. ML's overlays, Canon's AF frames and touch follow the desqueezed image.
- The change shows when the ML menu closes. A change made while recording applies after the clip.
- With open gate (3:2 or 4:3) the whole frame is shown desqueezed, on HDMI too.
- **Anamorphic > Playback** (ON by default): photos and movies are desqueezed in playback too, with the same squeeze.
- Only what you see changes: the files stay as recorded. Without open gate, the LiveView on HDMI is not desqueezed.

### Display > Info on Canon screens

- Keep Canon's INFO screens with their icons, and add what they don't show: **Temperature** (°C or °F, orange from 50 °C and red from 60 °C), **Focal length**, live while you zoom, and **Battery level** in %. Each has its own ON/OFF.
- The battery % is next to Canon's battery icon; the others are on one line in the lower part of the image, clear of Canon's icons, histogram and level. In photo and movie mode, on the screen and in the viewfinder, also while recording.
- They need **Overlay > Global Draw**. On Canon's clean INFO screen ML's bars show the same info.

### Display > Vertical info

- Hold the camera vertically and ML's info turns with it, on the camera screen and, for movies, in the viewfinder too: two lines at the top and at the bottom instead of ML's bars, in photo and movie mode, also while recording. Hold it level again and the bars are back.
- Above: mode, frame rate (photo: image quality), recording time (photo: free space), temperature, battery. Below: shutter, aperture, ISO, white balance, focal length.
- It needs **Overlay > Global Draw** and Canon's clean INFO screen. Canon's info, the menus and ML's graphs don't turn. For photos in the viewfinder, use Canon's own *VF vertical display*.

### Display > Info screen with HDMI

- With an HDMI monitor or recorder, the camera screen shows your shooting info in large type on black, and HDMI gets the clean image.
- On the page: REC and its time (or STBY), free space on the card, shutter, aperture and ISO, white balance, movie size and frame rate, battery %, temperature, open gate and anamorphic mode (e.g. 4:3 1.33x), and the heat budget, all in large type, with the same warning colours as ML's bars (the budget turns orange and red as the heat timer runs out). While recording, a red frame goes around the screen; its thickness is **Movie Tweaks > Red frame size**.
- Set Canon's **HDMI display** (Shooting menu 8) to **camera + external monitor**, then turn this on. The page is on Canon's clean INFO screen; the other INFO screens show Canon's own info on black.
- "NO CARD REC" means Canon would record nothing to the card in this mode: turn on **Movie > Movie Tweaks > REC with HDMI + screen**.
- The page comes up about 2 seconds after you plug HDMI in. The viewfinder shows the image as usual. Unplug HDMI and the image is back on the screen within about 2 seconds.
- With Canon's camera + external monitor mode, the ML menu opens on the HDMI monitor (with this option off too).
- Only what you see changes: the recorded files and Canon's settings stay as they are.

### Prefs > Image review settings > Erase on both cards

- With Canon's *Rec. to multiple*, each clip is on both cards. Turn this on, and erasing a clip in playback erases its copy on the other card too: "Also erased from card 2".
- The copy goes only if it is the same clip (same name, size and start). A protected copy is kept.
- One clip at a time: Canon's *Erase images* menu (select, all) still erases on one card.

### Prefs > RATE button

- Choose what the **RATE** button switches in LiveView, in standby and while recording: histogram, waveform and vectorscope in turn (**Hist/Wave/Vector**), or only one thing: **Histogram**, **Waveform**, **False color**, **Spotmeter**, **Frame guide**, **Face-only AF**, **Global Draw**.
- It switches the same settings as the menu. In playback and in the menus RATE works as usual.

### Display > Red display and colour schemes

- **Display > Red display** (OFF / 100 / 50 / 25 / 12 %) turns the whole screen and the viewfinder red, for night and astro use. It affects the display only, not the pictures. The setting is saved.
- **Display > Advanced settings > Color scheme** changes only ML's own graphics; "Pure Red" is the night version.

### Shoot > Fine shutter

- The speeds between Canon's, for photos under LED lights and of screens that show bands. Photo mode **M**, from 1/30 to 1/8000.
- Turn it on and turn the **main dial** slowly until the bands on the screen or in the viewfinder are gone: ML shows the image with the photo's real exposure time, so what you see is what you get. Each click is one line of the sensor. Canon's shutter field and ML's bar show the real speed, e.g. 1/1149.
- For a big change, use Canon's **Q** screen or tap the speed: ML starts again from there. In the menus, in the Q screen and on the INFO screen without image, the dial is Canon's.
- Best with the **electronic shutter**, where the bands can go completely. With the other two they become faint.
- It works with single shots, bursts and bracketing, and with auto ISO. Flash and bulb use Canon's speed: with a flash on, press the shutter button halfway and the screen shows it.
- Canon's **LOCK** button stops the main dial too, if it's ticked in Canon's **Multi function lock**.
- To see the bands before the shot, leave Canon's **Expo. simulation** on. Without it the photo is right all the same.
- Canon's own setting stays on the nearest normal step, and the photo's EXIF data shows that one (e.g. 1/1000).

### Shoot > Motion Detect

- Takes a picture when the image changes ("Expo. change" or "Frame diff.").
- Works in photo LiveView. It uses Canon's own shutter path, so pictures and shutdown behave normally.
- Opening the ML menu stops detection.

### Shoot > Pixel shift

- From the module **pixshift**: photos with **about twice the detail** of a normal one, truer colours and less noise. The sensor moves by half a pixel between the shots of a series, and a [web page](https://simoneluconi.github.io/magiclantern-eosr/pixelshift/) merges them: nothing to install, and the photos stay on your computer.
- **SET** starts: ML waits for its own **timer** (0 to 30 s), takes the whole series and puts the sensor back. **MENU** or the shutter button stops it.
- **Q** chooses the series: **4 shots** (20 MP, true colours), **8 shots** (40 MP, the best choice) or **16 shots** (40 MP, less noise).
- Use a tripod, a scene that doesn't move and steady light. Set RAW, M mode, f/5.6 to f/8, and turn the stabilizer off. Focus first: the series doesn't touch the focus.
- Up to 1/2 s, the **electronic shutter** is best: it doesn't shake the camera. Canon's **Anti-flicker** must be off for it.
- If something is in the way (the stabilizer, Canon's self-timer, JPEG only), the entry says so.
- Then drop the CR3 files of one series on the page. It saves a **DNG** for Lightroom and Camera Raw, a 16-bit TIFF or a JPEG.

### Audio > Beep, test tones

- ML's beeps (screenshot, motion detect, Lua scripts...) use ML's own tone, so they sound different from Canon's AF and self-timer beeps.
- **Tone Frequency**, **Tone Waveform** and **Speaker Volume** change the sound. **Play test tone** plays it for 5 seconds.
- **Enable Beeps** turns ML's beeps off; the LED blinks instead. ML never beeps while a movie is recording.

### Debug > Debug logs

- ON: ML and every module (open gate, 24.00p, ALL-I, RAW video, gyro data) write what they do to one file, `ML/LOGS/DEBUG.LOG`, one line each with the time since power-on and the module's name. A new power-on starts with the date, the ML version and what was on: modules, movie mode, lens, and every ML setting you changed. Then each change gets its own line. OFF by default.
- After an Err 70, ML saves `ML/LOGS/CRASHnn.LOG` with Canon's error and `CRASHnn.BIN` with Canon's own log before it, also with Debug logs OFF.
- If the menus and buttons stop responding for 8 seconds while the image keeps running, ML saves `ML/LOGS/FREEZEnn.LOG` and `FREEZEnn.BIN`, also with Debug logs OFF.
- The crash and freeze logs also say what was on.
- Attach these files when you report a problem.

### Debug > Screenshot

- Choose it, close the menu and wait for the countdown and the beep. A 720x480 `VRAMn.BMP` is saved in the card root.
- It contains ML's graphics (menu, bars, overlays) and, in LiveView, the LiveView image at ML's lower resolution (in movie mode the 16:9 image, with black bands).
- Canon's own graphics are not in the file.
- If it can't be saved, a message says why (memory or card) and no empty file is left.

### Debug > Bluetooth with USB

- From the module **bleusb**: the camera keeps Bluetooth on while the USB cable is connected to a computer, so the phone stays linked for GPS, the remote shutter and Canon Camera Connect while you shoot tethered.
- Turn it ON. If the cable was already plugged when the camera started, turn **Airplane mode** on and off once (Network menu): Canon switches Bluetooth off before ML starts.
- Canon's menu still greys **GPS device settings > Smartphone** while USB is connected: choose it once with the cable out, it is kept.

## Settings

- ML settings are stored in `ML/SETTINGS/magic.cfg` on the card. This works on FAT32 and exFAT.
- With **Prefs > Config options > Config AutoSave** on (the default), settings are saved when the camera shuts down.
- **Prefs > Config options > Save config now** saves immediately.
- To reset everything, delete `ML/SETTINGS/` on a PC.

## Updating ML

The [install and update tool](INSTALL.md#the-easy-way-with-the-tool) does it for you: open it, put the card in the computer and click **Update this card**. Your photos and settings stay.

By hand:

1. Copy the new `autoexec.bin` **and** the new `ML/` folder from the same zip over the old ones. You can keep `ML/SETTINGS/`.
   - Always update `autoexec.bin` and `ML/modules/R6_190.sym` together. A mismatch gives a symbol-file warning (see [TROUBLESHOOTING.md](TROUBLESHOOTING.md)).
   - Don't delete `autoexec.bin` first and copy the new one later. A flagged card without it hangs the camera.
   - **On a Mac**, **Replace** in Finder deletes the whole old `ML/` folder, your settings included. To keep them, unzip over the card in Terminal instead, with your file and card names: `unzip -o ~/Downloads/magiclantern-eosr-R6-1.9.0-v0.6.3.zip -d /Volumes/EOS_DIGITAL`
2. Safely eject the card (Windows, Mac), or `sync` and unmount it (Linux).
3. The card flags stay in place. You don't need to set them again.

On builds with PTP enabled, you can also update over USB (see [USB-PTP.md](USB-PTP.md)).

## Formatting an ML card in the camera

Format the ML card from Canon's menu as usual. The format screen says **Format card, keep ML [INFO]**: ML copies its files to memory, Canon formats the card, then ML writes its files and the card flags back and restarts the camera. Your `ML/SETTINGS` are kept.

- Press **INFO** on the format screen to switch to **Format card, remove ML**.
- Wait for the format screen to answer the buttons: they are held back for a moment while ML copies its files.
- ML keeps up to 2 MB of files: fonts, modules and settings first, then the rest of `ML/`. The format screen shows the size, and how many files were not kept.
- Formatting the other card leaves ML alone.

If the format screen says **ML not kept (no memory)**, ML is removed with the format; set the card up again on a PC ([INSTALL.md](INSTALL.md#part-2-prepare-the-card-for-magic-lantern)).

## Two cards

Testing used one ML card at a time. What happens with two flagged cards has not been tested.
