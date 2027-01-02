# Open gate 4K on the EOS R6 (1.9.0): how it works

Back to [README](../../README.md).

The `opengate` module records the whole height of the R6 sensor in 4K. As far as we know, it is the first time a
Magic Lantern port has changed the sensor readout geometry on a DIGIC 6/7/8/X camera. This page explains how it
works, for ML developers and for anyone porting it to another DIGIC X body (R5 and others). For how to use it, see
[USAGE.md](USAGE.md).

**In short:**

- **Every stage is Canon's own 4K ≤30p chain, made taller.** The camera stays on 4K UHD 25p / 29.97p / 23.98p, so
  Canon still sets up the recorder, audio, lip-sync and MP4. The module only redirects tables and patches a few words
  so that each stage takes 3768 sensor rows instead of 3000.
- **Sensor:** capture mode 0x1B is mapped from sensor slot 10 to **slot 9**, the 4K 50/60p readout, which is fast enough
  to read the full height at 25/30p. The register values come from Canon's own full-readout still mode.
- **Output:** 3:2 **4096x2736** (the whole 5472x3648 area) or 4:3 **3840x2880** (the centre 4864x3648, for anamorphic
  lenses). HEVC 4:2:2 10-bit or H.264, at level 6.1, with a ring of 5 frames instead of 7.
- **The hard part was "HEAD BUFFER FULL" (BUF_A, Err 70).** It took several steps: a line time of 576 ticks,
  Canon's rule for the next-frame setup line, develop bands in a different order, and last the **AE window ending on
  the last line of the frame**. That change ended a random error that came about every 11 minutes; 390 minutes of
  LiveView ran clean after it.
- **The clips play on the camera:** a separate patch set opens them in Canon's player, reading every second line.

All addresses are for R6 firmware 1.9.0 (ROM0 at E0000000). Labels: **[code]** read in the disassembly, **[data]** ROM
or RAM tables, **[cam]** measured on the camera, **[H]** hypothesis. No Canon code is reproduced here; the module
source (`modules/opengate/`, every value with its stock value in `og_r6_190.h`) is the reference.

Prior work: Magic Lantern's `crop_rec` and `adtg_gui` (DIGIC 4/5) are the model. Bilal Fakhouri's DIGIC X research
(branch `digic-x-is-happening` in [bilalfakhouri/magiclantern_simplified](https://github.com/bilalfakhouri/magiclantern_simplified),
R8 port) gave the IBus and memory groundwork. This port started from andrewpoison's R6 1.9.0 port.

---

## 1. What ships

| | 3:2 | 4:3 |
|---|---|---|
| Sensor readout | 5648x3768 (96 optical black rows on top), slot 9 | same |
| Developed area | 5472x3648 (read window 5496x3660 at y 102) | same |
| Develop output | 4096x2736 (H ×1/1.336, V exactly 3/4) | 4320x2882 (×1/1.2667 both ways) |
| Stored / encoded | 4096x2736 | 4096x2880 stored at x 112; the centre 3840x2880 is encoded |
| Frame rates | 25p, 29.97p, 23.98p | 25p, 29.97p, 23.98p |
| HEVC 10-bit 4:2:2, IPB / Light | 215 / 108 Mbps (stock UHD 170 / 85), level 5.1 → 6.1 | same rows |
| H.264 8-bit, IPB / Light | 152 / 76 Mbps (stock 120 / 60), level 5.1 → 6.1 | same rows |

- Bitrates are Canon's UHD values × 1.267 (the area ratio). 2736, not 2730: HEVC needs a multiple of 8, and Canon
  writes no conformance window (no SPS crop). [data, clip]
- Conditions: 4K UHD, movie crop off, 25p / 29.97p / 23.98p, and 24.00p with the fps24 module (its own timing
  column, 9, patched as the others). FHD, 50p and up, crop and photo mode pause it.

## 2. The chain at a glance

Each change is either a **RAM word** (a Canon pointer redirected to a module-owned copy of a Canon table, or a cell of
a live Canon buffer) or a **ROM word** applied through ML's `apply_patches()` (patch_mmu). Before writing anything,
the module checks the stock value of every word it changes, and it refuses the whole set if one of them differs.

| Stage | Canon object | Change |
|---|---|---|
| Capture mode → sensor slot | table E0FEEF00, 3 readers | RAM copy with 0x1B → 9; RAM pointer `*(0x1200C+0x3C)` + ROM literals E03247EC, E0325D0C |
| Sensor / DIGIC TG lists | FIX properties 0x10003 (CMOS), 0x10004 (DIGIC/HEAD), copied to DRAM at boot | 17 words of slot 9, in place (section 3) |
| Frame timing | property 0x30039 timing table, row 15, columns 2/3/4 | FL, RPS, SetP, ROD, HD, cartridge (section 3) |
| SAP input size | E1EE18AC (per sensor mode), literal E037EA20 | mode 9: 5648x3000 → 5648x3768 |
| SAP stage windows | stages 2, 6, 8 (E0C7780C, E0C77DD0, E0C781FC) | to row 3767 |
| SAP stage 8 per-row tables | 26 + 4 knot tables | 96 → 120 knots, re-based on the taller frame |
| SAP stage 1 defect list | calibration block `*(0x389A4)` | copy re-based by 384 rows, extended to the whole frame |
| Readout records (MvRawPro) | E1F6521C..E1F66A60, literals E07F9EA8/AC | record #0: 3660 rows from y 102; side records for the LV / AF / face shrink |
| OB integration | E1F374DC, literal E039AB34 | 4K entry 5496x2904 → 5496x3660 |
| LV raw ring | MemoryNavigator type 0x12, both 4K sub-maps | 3 × 0x16D4DE0 → 2 × 0x1E70000 |
| Develop (path 3) | record E1F7F480 via .data 0x3F0A0 | copy rewritten by rule (section 4) |
| Post-develop | E1CA7D58 via 0x2DB5C, crop table E1CA7B00 | frame / tile heights, ratio, PC live view window |
| Memory map, record 3 | E0FFA778 / E0FFA784 | heights 2160 → 2736 (2880) |
| Encoder | size chain E03879A4, ring E03BB434, pools, level rows | section 5 |
| AE window and grid | E104B230 / E104B45C | the whole frame (section 7) |
| Display | Y2V stage start, core window records | 3:2 window on the LCD, 4:3 pillarboxed |

## 3. Sensor readout

**Why slot 9.** Stock 4K ≤30p uses slot 10, with a line time (HD) of 1140 ticks of 27 MHz (42.2 µs). The sensor
reads 4 rows per HD, so a full-height read takes about 943 HD = 39.8 ms: too long for 25p or 29.97p. Slot 9 (Canon's
4K 50/59.94p) reads at HD 524 (19.4 µs). [data] Write test 2 showed that slot 9 can read all 3768 rows with Dual
Pixel AF on, using only Canon register values. [cam]

**Capture-mode map.** LvCapMode 0x1B (4K UHD ≤30p, no crop) points to slot 10 in table E0FEEF00. That table has
**three readers** [code]: a RAM pointer (`*(0x1200C+0x3C)`, used by the SAP, gains and defect list), a ROM literal
used by SensorDrive (this one decides which slot is actually programmed), and a ROM literal used by the "mode change
needed" check. All three must point to the same copy, otherwise the SAP and the sensor use different slots.

**Register values** (live DRAM copies of the blobs, slot 9) [data, cam]:

| Register | Stock (slot 9) | Open gate | Source |
|---|---|---|---|
| CMOS 0x055 (rows), 0x07F (output rows − 4) | 4K window | full height | still mode 3 (full readout) |
| D2413064 readout HD − 1 | 0x341 | 0x401 (942 image + 84 DAF lines − 1) | arithmetic on Canon's rule |
| DIGIC read window D24124C0 group, HEAD output D2412B04 group | rows 0xBB7 (3000) | 0xEB7 (3768) | still mode 3 |
| CMOS 0x041 / 0x043, DIGIC D2408198 / D240819C | HD 524 | HD 576 | still mode 3 line time |

Mode 9 and still mode 3 share 104 of 161 CMOS ModeInit registers, including every in-line pulse register, so the
open gate list is made only of values Canon already uses. [data] Canon itself rebuilds the line-based words 0x027–0x02E
and the SSG words from the timing cells, so the module never writes them. [code]

**Timing table** (row 15 of the live table at 0x42BAA11C; column 2 = 29.97p, 3 = 25p, 4 = 23.98p, 9 = 24.00p)
[data, cam]:

| Cell | 29.97p | 25p | 23.98p | 24.00p |
|---|---|---|---|---|
| FL (frame length, HD) | 790 → 1564 | 947 → 1874 | 987 → 1955 | 986 → 1953 |
| RPS | 766 → 1517 | 923 → 1828 | 964 → 1908 | 963 → 1906 |
| ROD (readout end) / SetP (next-frame setup line) | 751 → 1027 / 655 → 838 | same | same | same |
| HD ticks / HD µs | 1140 → 576 / 42 → 21 | same | same | same |
| Cartridge (ESync output 2, µs) | 0x6FF0 → 0x49BE | same | same | same |

- Column 9 (24.00p, fps index 9, 60.00 Hz base sync: 1,125,000 ticks of 27 MHz per frame) is all 0 in Canon's
  table; the fps24 module fills it with column 4's stock-height cells and its own FL / RPS. If it is still empty at
  the apply, the open gate writes those first, so its removal puts them back and never an empty column under a
  24.00p LiveView. Camera: open gate 3:2 and 4:3 at 24.00p, VD 1953, 24/1 clips, 3 min without a drop. [cam]

- FL = floor(period / HD) and RPS = floor((period − 1 ms) / HD), Canon's rules. At HD 576, 25p divides exactly
  (1875 × 576 = 1,080,000); Canon never ships an exact cell, so FL is 1874. [code, H on the reason]
- SetP = ROD − round(109,000 / HD), about 4 ms before the readout ends; cartridge = ceil(SetP × HD / 27) + 1000 µs. [code]
- All three columns are patched, not only the current one. **A PAL/NTSC switch once restarted the LV on a stock
  column under the full-height readout, and the camera froze.** [cam]
- The rolling shutter of the picture is about 21 ms, against 30.4 ms in Canon's 4K 25p: 912 HD for the rows and 84
  more for the AF lines, which are read among them (× 21.3 µs). Measured with the bands of a 1000 Hz LED: 21.7 ms,
  and 30.5 ms for 4K 25p. [cam]
- **Slot 9 is also Canon's 4K 50/59.94p**: the property handler puts its HD 524 words back before a 50p LV starts.

## 4. Raw path, develop, YUV

- **SAP.** The SAP (sensor-side raw chain) has a per-sensor-mode frame size (E1EE18AC). Mode 9 said 3000 rows.
  This was the hidden limit behind the first HEAD errors: any readout record above it overflowed BUF_A every time.
  [cam] The stage windows, the stage-8 (HIVSHD) per-row tables (96 → 120 knots) and the defect list (re-based
  384 rows down, extended to the last pixel, in a 4 KiB-aligned buffer reserved at boot) follow.
- **Dual Pixel AF line correction.** Stage 8 also corrects the image rows of the 40 AF line groups, one group
  every 72 readout rows from a start row (register D24143AC = start | end << 16, D24143B8 = 3 | 40 << 16). Canon's
  start, 144, is counted from the top of the readout, but the sensor puts the AF lines at fixed sensor rows (CMOS
  0x064 / 0x065: 554..3372). The open gate readout starts 384 rows higher, so the AF lines sit at readout row 528
  on. Left at 144, the correction landed 24 rows (384 mod 72) away from them: fixed horizontal bands, a bright and
  a dark pair every 72 sensor rows, about ±2 % of the signal and absent in the dark (issue #7). The module sets
  the start to 528. [code, cam: row profile on a flat wall 1.6 → 0.3 codes at 25p, 29.97p and
  23.98p; stock 4K 0.3 to 0.5]
  Flat wall crops, scene removed, contrast x40: [25p before / after](img/og-af-rows-25p.png),
  [29.97p and 23.98p after](img/og-af-rows-ntsc.png).
- **Raw ring** (region 5, DRAM channel 4): three full-height slots are 58 KB too big, so there are two. [data, cam]
- **Develop.** The path 3 record holds two vertical input bands per pipe and about 42 vertical fields per pipe that
  depend on them: per-stage pairs, the pyramid unit's 1/8 and 1/16 levels, and its EDMAC row counts and jumps. The
  module derives all of them from the bands with rules (`og_rules.h`). At apply time, the rules must reproduce Canon's
  stock 4K30 record exactly, or the apply is refused. Bands: 1448 / 2200, small band first (section 7).
- **Warning:** a develop record whose fields disagree (the input band sum or the pyramid input pair) gives a **total
  hang**, even in stock 4K: the camera stops responding, ML included. [cam] A vertical ratio of 3 half-rows per output
  row or more (e.g. 3648 → 2160) gives a smeared picture. [cam]
- **Post-develop.** MvPostDevelop stores the frame as two vertical tiles. Tiles of 1368 rows (2736 / 2) overran the
  next tile and gave a mosaic [cam]. The working layout keeps Canon's record structure and sets frame and tile heights
  consistently. For 4:3, the centre 4096 columns of the 4320 output are stored through Canon's offset table, the
  mechanism Canon uses on path 4 (4K 60p).
- **YUV slots** (region 6, DRAM channel 5): 3:2 fits Canon's 4 × 0x1E00000; 4:3 needs 3 × 0x2200000.
- **PC live view window** (crop table E1CA7B00, read only by the PC live view resizer): it must be placed on the two
  stored tiles (2 × 1440 rows), not on the 2882-row develop frame. Otherwise the tiles get 1079 / 1081 rows and a bad
  row shows at mid-height in 4:3. [code, cam]

## 5. Encoder and MP4 writer

- **MovieSize stays 5 (UHD).** Only the size chain of the encoder (E03879A4) returns 4096x2736 (3840x2880). Everything
  else, including LV mode selection, stays on the stock UHD path. [code]
- **One input ring, found by key.** ORCA (the producer) and the encoder look up the same CVRAM ring by a size index.
  Both must give the same index (3), so the encoder's size classifier is patched to match. [code]
- **Ring frames:** stride = 2.5 × width rounded up to 1024 B (10,240 B for both widths); rows rounded up to 64
  (2736 → 2752). Seven frames do not fit, so the ring depth is set to **5** in both places that set it (record start and
  CodecMgr). Image pool 0x094C0000 → 0x08660000 (3:2) / 0x08CA0000 (4:3); CME and reduced-image pools grow with it. [code]
- **Codec frame buffers:** B1 (luma, 2.5 B/px) stays in RecWork pool 8 on DRAM channel 5, as in stock. To make room,
  the four type-8 codec buffers shrink from 0x273F000 to 0x256F000. They are sized from the record kind, not the
  picture, and they are still larger than a whole picture. An earlier build put B1 on channel 4, the raw ring channel.
  [code, cam]
- **Level and bitrate rows** (E1F1D2xx H.264, E1F1E7xx..E1F1E9xx HEVC): level 61, Canon's own code for its 8K and
  H.264 ALL-I rows. 4096x2736 is above the picture size of level 5.x in both codecs; the clips signal 6.1. [data, clip]
  The codec core probably derives a picture size cap from the level, so the level is part of the size change. [H]
- **Writer:** no size whitelist on the recording path (the 8K/4K/FHD lists are for in-camera edit and transcode);
  64-bit sizes and positions, nothing changes at 2 GiB. [code]
- **4096x3072 froze at REC** (a 4:3 attempt with a 4608-wide develop): a hard freeze, a 0-byte file, no assert. The
  only 3072-specific difference found: the Sitter (the codec's own Xtensa core) switches to its 8K-class motion
  estimation mode above 2880 rows, while the ARM side picks the mode from the width only. [code; that this causes the
  hang is H] So the encoder height stays at 2880 or less.

## 6. LiveView, AE / AF, display

- **LCD / EVF.** In movie LV, Canon fits the picture into a 16:9 window. The module makes the Y2V stage store display
  mode / aspect 0/0 (the photo LV values), so the 3:2 panel shows the whole 3:2 frame. [cam] For 4:3, the core's
  window records (`lv_display_window_set_frame`, shared with Display > Anamorphic) pillarbox the image.
- **HDMI 2160p:** the 3:2 window is 3264 wide, a multiple of 64. A width of 3240 left a green column (unwritten YUV),
  and 3232 gave noise. [cam] The 1080p output keeps a multiple of 32 (untested).
- **HDMI, 16:9 full screen (option):** ORCA has an input rectangle and a crop offset for each output, but Canon's
  LiveView code gives all of them the shared 4096x2736. Two hooks (E07FFEFC, E07FFD38) give the HDMI resizer, Line1,
  4096x2304 from row 216 (4:3: 3840x2160 from 128, 360, at 1:1), and the core puts Canon's own 16:9 records into the
  3:2 HDMI ones. Nothing clips a picture larger than the HDMI buffer, so the size written is always Canon's 3840x2160 or
  1920x1080. LCD, EVF and encoder keep the whole frame. [code + cam]
- **Face / AF.** The FaceYuv image (face detection, ML's overlays) comes from RawShrink's 1/6 output, record E1F66698,
  912x483. Its first line moves from 1 to 127 (378 rows), so it holds Canon's 2886 stock rows again. Until v0.6.0 it
  held the top 2886: a face was focused on 378 rows below it. [cam] Record E1F663B8 feeds Viton, the motion vectors.
  The image is 5130 of the 5472 columns wide (`lv_faceyuv_width`). [cam]
- **AF frames and touch** are corrected for the wider picture by `platform/R6.190/af_frames.c` (HIDDEN-FEATURES.md, 4K
  DCI); drawn and true point are within 1 px on the LCD, 3:2 and 4:3. [cam] Canon's canvas for faces (E05D8F32) stays
  stock.
- **Overlays in 4:3.** The image is between two bands at the sides, and the FaceYuv is wider than it (5130 of 4864
  columns): `faceyuv.c` maps both. False colours fall on the recorded picture within 2 px. [cam]
- **Histogram.** Canon counts its LiveView histogram on the window of the movie mode, looked up every frame (E07C6C72):
  with open gate that was the top 506 of 600 rows in 3:2, and columns outside the picture in 4:3. A hook gives it the
  3:2 window, as the display: 900x600 and 800x600 on the LCD, 1280x854 and 1136x854 in the EVF. [cam]
- The AE window covers the whole frame (section 7).
- **Settings that change under a running LiveView.** Canon's Q menu can change the recording quality (4K 25p IPB to IPB
  light) without restarting the LiveView. Taking the patches out then ends in Canon's asserts, and so does doing it at
  PROP_LV_ACTION, when the sensor can still be running. They stay in until the core has stopped the LiveView. [cam]

## 7. BUF_A: HEAD BUFFER FULL

**What it is.** The HEAD capture interface has seven channels. Channel 4 (registers D2410500..D2410548) is an on-chip
FIFO called BUF_A, between the sensor stream and the SAP. It has no address registers and no readable fill level. On
overflow, the hardware raises interrupt 0x100 "HEADERROR"; Canon logs "HEAD ERROR >>> BUFFER FULL ERROR",
"BUF_A [00000002]", "Lv Head Error !!" and asserts at ImageController.c:907, which shows as Err 70. [code] Its level
register D2410530 already reads 0xFFC in movie LV, and a write of 0xFFF reads back 0xFFC, so it is not a lever. [cam]

**Why only open gate.** The fill rate is Canon's own 4K 50p rate, which Canon sustains, so the average rate is not the
problem. [H, strong] Open gate makes each readout burst longer (1026 HEAD lines against 834). After the error became
random, every logged event fell at a fixed place: HEAD lines ~825–943, the tail of the readout that only open gate has.
That held at three line times. [cam] At the start, the rate was about one error per 650 frames in LiveView. [cam]

**The way to zero** (what shipped):

| Step | Change | Effect |
|---|---|---|
| 1 | SAP frame size for mode 9 to 3768 rows | the deterministic overflow at every LV start is gone [cam] |
| 2 | SetP by Canon's rule (627 → 819 at HD 524, 838 at HD 576) | all early errors fell ~4.9 ms after the old SetP, inside the longer readout [cam] |
| 3 | Line time HD 524 → 576 (Canon's full-height 1x1 value, 9 % slower fill) | 29.97p went from failing within minutes to clean soaks [cam] |
| 4 | B1 back on DRAM channel 5 | keeps channel 4 traffic as in stock [code] |
| 5 | Develop bands 1448 / 2200 instead of 2200 / 1448 | each pipe reads a band twice (one per horizontal strip). With the large band first, the develop's full-speed reads ran on DRAM channel 4 next to the raw writer until line ~1010. Now they end at ~695. Not enough alone [cam] |
| 6 | **AE window and grid end on the last image line** (E104B230 entry 1: height 2904 → 3660, y 96 → 102; grid 16 × 228 rows) | the trigger. Before: 8 errors in ~92 min of LV (about one per 11 min). After: 390 min, 0 errors [cam] |

- **The bisect** [cam]: three units ended their frame inside the readout. Shading integration alone failed after 23 min,
  raw path sizes alone after 3.5 min; the AE window alone ran 105 min clean, so only the AE change ships.
- **Interpretation [H]:** in stock 4K, every per-frame window ends with the last line. When one ends early, Canon's
  end-of-window work starts while hundreds of rows are still streaming, and the drain stalls for longer than BUF_A
  can hold (tens of µs).
- **Dropped:** HD 640 for 4:3 (failed twice on the camera); HD 1140 does not fit 25p with the DAF lines. There is
  no bandwidth knob: the MemiArbiter lists are sets of pids per DRAM channel, and no EDMAC priority register was
  found. [code] Errors came at DRAM temperatures from 33 to 57 °C, and clean soaks ran just as warm. [cam]

## 8. Memory, DRAM channels, MMU pages

| DRAM channel | What lives there in movie LV / REC |
|---|---|
| 1 | CPU memory (ML, Canon GUI), SAP side streams (defect list, DAF), mux buffers (3 × 32 MiB), SD slot 1 DMA |
| 3 | RecWork pool 6, shading-integration outputs |
| 4 | LV raw ring (region 5): the RawPro raw write and the develop's raw reads; RecWork pool 7 (B2 and other codec buffers) |
| 5 | LV YUV slots (region 6), RecWork pool 8 (B1 and the type-8 codec buffers) |

- The raw writer and the develop reads share channel 4 in Canon's own 4K too, because the develop chases the writer by
  design. A buffer always uses the channel it lives on; the channel is part of its 64-bit IBus address. [code]
- **MMU pages:** the recording set uses 11 runtime 64 KiB pages in 6 sections (E01..E1F). Playback adds 3 more (E04).
  Several words on one page are merged into one patch; a typical apply is about 73 ROM words in 23 patches. [cam] The
  pages come from Canon's AllocateMemory pool (about 0.9 MB), which ML shares with Canon. DryOS system memory is not
  touched (44 K free with open gate on or off). [cam]
- **Warning:** reserving the open gate pages at boot gave Err 70 (EvfCapState.c:578) at a hand HDMI plug-in with LV
  on the LCD; that build was withdrawn. [cam] The pages are now reserved when the feature is applied.

## 9. Applying and removing safely

- **Safe point:** a menu LiveView stop in movie mode (Canon's MENU or ML's menu; sensor off, held 500 ms). Nothing reads
  the changed tables until Canon starts the LiveView again at the menu close. An apply 50–220 ms after a LiveView start
  broke that LiveView (EvfCapState.c:578); applies 2 s or more after it survived. [cam]
- **The movie setting** comes from PROP_MOVIE_CONTROL_PARAM (PROP_VIDEO_MODE is never posted on the R6), confirmed
  by Canon's own stock 4K ≤30p LiveView (capture mode 0x1B, slot 10) before the first apply. [cam]
- **Removal** happens in the property handler, at once, before Canon restarts the movie LiveView, for any change of
  size, rate, crop or recording setup (Canon Log, codec). Keeping the patches through a Canon Log change gave Err 70
  at the next REC start. Removals that were held back and then made under the running LiveView froze the camera (a
  Canon Log change in the MENU, a Q-menu 25p → 50p change), and so did a removal at an HDMI plug-in. [cam]
  The one exception is a change after which the LiveView simply goes on (section 6): that removal waits for a stop.
- **Photo mode:** the patches go, and come back at the next menu stop in movie mode. If they stay in, Canon's direct
  photo → movie mode change into slot 9 freezes the camera. [cam]
- **Movie digital IS:** on, Canon's 4K movie LiveView runs on Y2V path 4 (capture mode 0x1B, slot 10) instead of
  path 3. A path-4 LiveView started with the patches in restarted the camera within a second. PROP_MOVIE_DIGITAL_IS
  (0x80000055) is posted while Canon's menu is still open, so the handler removes the patches there, as for movie
  crop; the entry then waits with "Turn Canon Movie digital IS OFF", and turning it off applies again. [cam, issue #6]
- **Logging:** with **Debug > Debug logs** on, the module's events go to `ML/LOGS/DEBUG.LOG`; a LiveView stall
  saves Canon's log to `ML/LOGS/OGSTALL.BIN`. Asserts are logged by the core's crash log (`ML/LOGS/CRASHnn.LOG`,
  Canon's log before it in `CRASHnn.BIN`).

## 10. In-camera playback

Canon's player refuses these clips, and its ORCA resize stops the camera on them. The Playback entry (on by default,
active with the open gate off too) applies a separate patch set that only acts on clips taller than 2160 rows [code, cam]:

- ChkFrameRate accepts 4096x2736 and 3840x2880; the playback size index maps them to the DCI / UHD index (otherwise
  MovPlayer asserts).
- 4 decoded frames instead of 6, and 2 convert buffers instead of 3: the third overlapped the decoded frames
  (17.7 MB at 2736 rows), which caused the glitches.
- **The resize reads every second line of the whole frame** (pitch 2w, h/2 rows). The 2×2 split then gives
  2048x684 quadrants, smaller than a DCI clip's. **Full-size 2048x1368 quadrants killed the camera.** [cam]
- The display fit is rounded down to a multiple of 4 (3:2: 896x600 on the LCD): a split part of odd width also kills
  the camera. [cam] "Compress & save" is refused, as Canon refuses DCI (its time estimate asserts on 3840x2880).

## 11. Tested, limits, failure modes

- **Tested** [cam]: LV soaks of 60–120 min at 25p (3:2 and 4:3) since the AE fix. REC: 12 × 60 s (4:3) and 6 × 60 s
  (3:2), then one 12 min 4:3 clip (~18.4 GB) and one 10 min 3:2 clip (~14.3 GB) with HDMI connected; the 12 min
  clip plays on the camera. 29.97p and 23.98p: LV soaks of 8.5 min and 20 s clips at both sizes, then one 10 min
  3:2 clip at each rate, recorded and played on the camera (10'02" and 10'01"). With v0.3.2: 5 min clips at 25p in
  3:2 and 4:3 and 3 min at 29.97p in 3:2, complete to the last frame. Canon's auto power off request with open gate
  active: the camera turns off in 2 s and boots clean (the real timer, which needs USB unplugged, is not tested).
  Takes longer than 12 min are not tested.
- **Err 70 has two ways in** [code]: a DryOS assert (EID 101, the only one the assert hook sees), or an error word
  posted to property 0x80030002 by the encoder (0x82150201, EID 150), the movie writer (0x82150801, EID 151) or a job
  timeout (0x82150109, EID 153). The second way never asserts. Canon's error history keeps the 4 newest asserts with
  time and temperature, but without file or line.
- **Power off during REC:** once, in 4:3, it gave Err 70 (an assert in Canon's history, at the second of the last
  card write). The clip stayed an unfinalized `.DAT` with three full 32 MiB mux buffers of valid chunks, which could
  be rebuilt into an MP4. Three later tries, stock and 4:3, finalized normally. [cam]
- **Not available with open gate:** ALL-I (the alli module refuses it; the encoder path has never run at 2736 / 2880
  rows), crop modes, 50p and up, Canon's Movie digital IS.
- **RAW video with open gate:** the module edits Canon's RAW ring to two 0x1E70000 slots and the RAW engine writes
  5496x3660 at 12 bit; crmraw reads that ring (5328x3552, or a smaller window centred in it), in place,
  with Canon's heap reserve lowered to 1 MB (open gate leaves ~2.23 MB free). [cam]
- **Memory:** the ROM patch pages (~1.1 MB of Canon's AllocateMemory) stay reserved until power off, also after the
  entry is turned off; ML's patch_mmu never unmaps a remapped page.

## 12. Porting to another DIGIC X body

What has to be found again, in this order (each stage checked on the camera before the next):

1. The FIX property blobs for the sensor (CMOS lists, DIGIC TG/HEAD lists, LV timing table), and a Canon mode that
   already reads the full height (on the R6, still mode 3). Use only Canon's own register values.
2. The capture-mode → sensor-slot map and **all** its readers, and the timing table row and columns.
3. Every per-sensor-mode size in the raw chain: SAP input size, SAP stage windows and per-row tables, readout
   records, OB integration, defect list. A missed one shows as HEAD BUFFER FULL right at LV start.
4. The develop record: write rules that reproduce Canon's stock records first, then change the bands. Expect total
   hangs if a single coupled field disagrees.
5. Post-develop tiles, memory-map record heights, YUV slot sizes, the display windows.
6. Encoder: size chain, shared ring key, ring depth versus the codec pools, level rows, the Sitter's mode limits.
7. The per-frame windows (AE, AF grid, shading integration, raw path sizes). On the R6, an AE window that ended
   inside the readout was the BUF_A trigger.
8. The player, if the clips must play on the camera.

[H] The R5 has Canon's own full-sensor 8K readout modes and 8K encoder rows, which the R6 lacks ("Mode Is Not
Equipped" stubs), so its sensor side may need fewer changes. The buffer, window and DRAM channel checks still apply.
All addresses and pids here are R6-only.

## 13. Open points

- Takes past 12 min at 25p and past 10 min at 29.97p / 23.98p; the cause of the single Err 70 at power off during REC.
- ALL-I with open gate: one exclusion in the alli module stands in the way; never recorded.
- Which Canon job the AE window end starts, and why it stalls BUF_A.
- 4096x3072: blocked by the encoder's motion-estimation mode above 2880 rows. HDMI 1080p window widths are untested.

---

**More R6 research notes:** [Video unlocks](VIDEO-UNLOCKS.md) · [Hidden Canon features](HIDDEN-FEATURES.md) ·
[RAW video](RAW.md) · [Porting notes](PORTING-NOTES.md) · [Developer tools](../../tools/r6/ptp/README.md) ·
[All R6 docs](README.md)
