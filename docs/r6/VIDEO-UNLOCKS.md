# How the R6 video unlocks work (1.9.0)

Back to [README](../../README.md).

This page explains the movie features that unlock what Canon left in the R6 firmware: ALL-I in Canon's menu, true
24.00p, clips up to 1:59:59 and erase on both cards. It is written for Magic Lantern developers. How to use them is
in [USAGE](USAGE.md); the heat timer and the stock 29:59 stop are in [OVERHEAT](OVERHEAT.md).

**In short:**

- **ALL-I** is all in the firmware: size kinds, H.264 and HEVC encoder rows, the "For editing (ALL-I)" caption and
  the recording chain that time-lapse already uses. Only the R6's menu cell tables leave it out. The **alli** module
  points Canon's menu at copies with ALL-I cells and raises the player's bit-rate check. No code hook.
- **24.00p** has a complete path in the shared code (own fps index, 60.00 Hz base sync, 24000/1000 time base), but
  the sensor timing column is empty, the menu row hidden and the camera controller handler compiled out. The
  **fps24** module fills 8 RAM cells and adds 7 ROM patches. 4K UHD only.
- **1:59:59 clips:** the 29:59 stop is one compare in the GUI. Behind it sit the MP4 writer's fixed tables, a 4 MB
  index buffer, the player's 30-minute check and a display without hours. ML changes them together. A 60-minute
  clip was tested end to end, the 2-hour limit at 1/16 scale.
- **Erase on both cards** needs no ROM patch: ML watches Canon's erase dialog and uses Canon's file manager.

All addresses are ROM0 (E0000000) of R6 firmware 1.9.0. Labels: **[code]** read in the disassembly, **[data]** ROM
tables, **[cam]** measured on the camera or its files, **[H]** hypothesis. No Canon code is reproduced here. Every
ROM change is an MMU remap in RAM while ML runs: nothing is written to the firmware.

---

## 1. ALL-I in Canon's Movie rec. quality

### 1.1 What Canon leaves out

- **The movie parameter.** `GuiUtilMovie_ConvertKindToParam` (E0AFAF7A) turns a GUI "size kind" into a 16-byte
  record: frame rate, capture rate, MovieSize (0 FHD, 5 UHD), **GopStructure** (1 ALL-I, 3 IPB), container, quality
  (1 = Light). The ALL-I kinds for UHD and FHD at 23.98/25/29.97p, with and without movie crop, are there. [code]
- **Time-lapse already records ALL-I:** `GuiUtilMovie_ReplaceTimelapseMovieParam` (E0AFB806) swaps in a kind that
  fills exactly the record of the UHD 29.97p ALL-I movie kind. The camera conductor and recorder accept it. [code]
- **The menu** (DlgMnMovieSizeMultiStream.c) picks a cell layout at each open from the selector table E1F13B74 (6
  rows of 0x1C bytes; keys PAL, HFR, movie crop, spatial oversampling). Each layout has two variants of 0x3F4 bytes;
  the second, used when E0B1918C(0xF) == 1, has no Light cells [H: the 10-bit Canon Log / HDR PQ state]. A cell is 7
  words: kind, proxy kind, size icon, fps icon, compression caption, size/fps caption, 0. [data]
- **What removes ALL-I: the cells are simply not in the tables.** No per-kind filter, model flag or capability check
  in the dialog path, no GOP whitelist in the camera conductor's request path [code]. The caption 0x2F9 "For editing
  (ALL-I)" exists in all 29 languages, and the compression icon table already lists it [data].

Encoder rows (H.264 E1F1CAFC, HEVC E1F1D84C) [data]. The IPB rates match the R6 specification; ALL-I is the R5's:

| | H.264 ALL-I | H.264 IPB / Light | HEVC 10-bit 4:2:2 ALL-I | HEVC IPB / Light |
|---|---|---|---|---|
| UHD ≤ 30p | **470 Mbps**, L6.1 | 120 / 60 | **470 Mbps**, L5.2 | 170 / 85 |
| UHD 50/59.94p | 940, L6.2 | 230 / 120 | 1000, L6.2 | 340 / 170 |
| FHD ≤ 30p | **90 Mbps** | 30 / 12 | **135 Mbps** | 45 / 28 |
| FHD 50/59.94p | 180 | 60 / 35 | 230 | 90 / 50 |

### 1.2 What ML changes (module alli)

- **4 layout pointers** (NTSC, PAL, NTSC crop, PAL crop: E1F13B8C, E1F13BA8, E1F13BC4, E1F13BE0; one patch over the
  0x58 bytes) go to copies in RAM. Each copy is checked cell by cell against the stock kinds, then gets an ALL-I cell
  before each IPB cell up to 30p, in both variants: NTSC 12 → 16 cells, PAL 8 → 10. The dialog has 36 cell slots
  (index table E1F13FA4). The HFR layouts stay stock.
- **Player:** Canon refuses clips above 470,200,000 bit/s (ChkBitRate, data word E04EC01C). 4K ALL-I is 470 Mbps of
  video plus audio, so the word becomes 1,000,000,000.
- **Selecting** the cell is Canon's own path: SetMovieSizeKind (E0AFB956) → the record → `prop_request_change`
  (0x800000C7). Canon stores it and restores it at boot; `ConvertParamToMovieKind` (E0AFB97A) maps the record back
  to the ALL-I kind, so the dialog finds its cell. [code]
- **OFF:** the setting goes back to the IPB kind of the same size, rate and crop family (a fixed 12-pair table)
  through Canon's SetMovieSizeKind, then the patches go. Only in LiveView, no Canon dialog or ML menu open, not REC.
- **High Frame Rate** is IPB. Canon's HFR kind map (E0AFCB56) knows only IPB kinds, so an ALL-I kind would stay set;
  the module maps it to its IPB kind first, then asks Canon's map for the HFR kind.
- 50/59.94p get no ALL-I cell: 940/1000 Mbps in UHD is above what a V90 card guarantees.

### 1.3 Measured

- Canon Log, 4K and FHD 25p: every frame is an I-frame, 4K about **440 Mbps** of 470, and the clips play on the
  camera [cam]. 4K ALL-I is 470 + 1.5 Mbps (LPCM) ≈ 59 MB/s: V90 needed. The encoder's stream buffer (41 MB)
  covers about 0.7 s at that rate [code]; a slower card ends in Canon's own buffer-full stop [H].

### 1.4 Limits

- **Audio chunks in ALL-I are not measured.** One chunk per frame at 29.97p (1601/1602 samples) would add an stsc
  entry per chunk, and Canon does not check that table (§3.2). At 25p chunks are constant. Matters for long clips.
- **Not with open gate.** alli sees open gate by its HEVC level word (E1F1E7CC, stock 52) and refuses, because its
  OFF path calls SetMovieSizeKind while LiveView runs, and a setting change over a running open gate LiveView froze
  the camera twice [cam]. The planned change: no refusal, the restore waits until open gate is off. Open gate has no
  GOP check and its encoder buffers are sized from the picture, not the GOP [code]; 470 Mbps keeps card, writer and
  player load as in Canon's UHD ALL-I. No open gate ALL-I clip exists yet.

## 2. True 24.00p

### 2.1 The path in the firmware

- **fps index 9** is 24.00p (23.98p is 4). Byte +0x30 of PROP_MOVIE_CONTROL_PARAM (0x800000CC) is 0 for NTSC, 1 for
  PAL, **2 for 24.00**; the builder E03DB970 sets 2 only when both rates are 2400. [code]
- **LiveView:** the MovieMode table (E1C3E544) has 24.00 rows for UHD (full and crop readout, same capture mode as
  23.98p) and the 4096 sizes, **none for FHD**. [data]
- **Sensor:** E0325E06 maps fps index 9 to base sync 0, the **60.00 Hz** generator (23.98p uses 59.94 Hz). So the two
  rates differ by the clock the sensor VD is locked to. [code]
- **Encoder and recorder:** SetupParam (E03B712A) has a 24.00 case (24000/1000); the MVR uses divisor 1000 when
  +0x30 ≠ 0; time code and audio delay have 2400 cases. [code]

### 2.2 What is missing on the R6

| Link | Stock R6 |
|---|---|
| Sensor timing table (ROM1 F072A11C, DRAM copy 0x42BAA11C), column 9 | **all 0** in every row [data] |
| "24.00p" row in Movie rec. quality (row table E1F107C4, item 0x15) | caption word E1F107D0 = 0: hidden [data] |
| SET on that row (E0B7DD86, case 0x15) | a `nop.w`, nothing happens [code] |
| Camera controller handler for 0x8004005C (E06B6FA6) | its store call is a `nop.w` [code] |
| Canon's storage for the setting (CC model + 0x610) | still backed up, reset and posted at boot [code] |
| Builder E03DB970 | never reads that setting [code] |

### 2.3 What ML changes (module fps24)

- **Timing cells, row 15 column 9** (RAM, rebuilt at every boot): column 4's values, but FL **986** =
  floor(1,125,000 / 1140), Canon's rule for the other columns [data, H for 986], and RPS 963 = FL − 23 as in column 4
  [H]. Unused until fps index 9, so filling them is harmless.
- **P1** E1F107D0: 0 → 0x30B, the "24.00p" string, so the row shows. **P2** E0B7CE64: value text Disable/Enable.
  **P3** E0B7DF00: SET calls Canon's getter and setter (E07A99CA / E07A99B6) and refreshes the dialog.
- **P4n** E06B6FA6: the CC handler stores the value in model + 0x610 and runs the builder; it survives a reboot.
- **P5** E03DBA38 (110 bytes), the builder tail: with the setting on, **UHD 23.98p is published as 24.00p**
  (2400/2400, +0x30 = 2); FHD and other rates are built as stock. Emulated stock vs patched over 1728 input cases.
- **P6** E08CD1AE, the record-drive request, and **P7** E0810A70, the colour-mode lookup: see §2.4.
- Only Canon's own setting persists, and the stock builder ignores it: **a boot without ML records 23.98p**.

### 2.4 Measured

- With P1–P5 and the cells, 24.00p goes **live** (0x800000CC 2400/2400, +0x30 = 2, fps index 9 on the 60.00 Hz
  sync, normal picture), but REC left Canon **BUSY** for good. Canon's debug ring showed two causes [cam]:
  - "RecDrive Mismatch FrameRate[4 9]": the GUI builds its record request (GetLvGuiContDrivingMode E08CD1AE) from its
    copy of 0x800000C7, still 23.98, so it asks for index 4 while LiveView runs 9. P6 sets the 24.00 flag with P5's
    rule; it is in only while 24.00p is live, so request and LiveView always agree.
  - "L-1 1 15 9" from every colour module: table E1C84420 has no fps-9 row, so lens correction, NR, AWB, histogram
    and resize fell back to entry 0. P7 looks index 9 up as 4 (same sensor row and readout).
- With P6 and P7 **REC works**: 3840x2160 HEVC 10-bit 4:2:2, **24/1**, 460 frames in 19.1667 s; audio 920,000
  samples = 19.1667 s (a sensor at 23.976 would give about 920,900). Colours match a 23.98p clip. [cam]
- FHD 23.98p with the setting on stays 24000/1001, so does 4K after turning it off; a boot without ML with Enable
  stored records a clean 4K 23.98p. fps24 and opengate can be switched in one boot, the MMU pages are reused. [cam]
- **With open gate:** the opengate module patches column 9 too (full height, FL 1953 / RPS 1906 at HD 576, see
  [Open gate internals](OPEN-GATE-INTERNALS.md)). 4096x2736 and 3840x2880 at 24/1, 3 min without a drop, picture
  and row noise as at 23.98p; Canon's 24.00p Disable / Enable switches between columns 4 and 9 under the open
  gate. [cam]

### 2.5 Limits

- 4K UHD only (no FHD MovieMode row; PAL has no 24.00 rate). Canon's screens still say 23.98P (the GUI reads
  0x800000C7), and its record-time estimate is 0.1 % off. [code]
- With Enable stored, Canon sends a display "24P status" event at boot (E025DCC4). LiveView looked normal; what it
  changes on the R6 is not known [H].
- Not with opengate: it identifies its rate by timing column 4 and would need its own column-9 cells.
- Turning it off takes one rebuild of Canon's parameters: toggle the row, or change the frame rate and back.

## 3. Clips up to 1:59:59

### 3.1 The limit and ML's hook

- Canon's stop is in the GUI, once per second: elapsed ms compared for **equality** with E074ECC6(), which returns
  1799000 (29:59) or 449000 (7:29 with HFR). See [OVERHEAT](OVERHEAT.md). [code]
- ML replaces E074ECC6 with an 8-byte `function_hook_patch` to `mov_time_limit_hook()` (src/movtweaks.c, for any
  camera that defines `MVR_TIME_LIMIT_FUNC`): HFR, 50/59.94p or ≤ 30p limit, whole seconds. The values change only
  while the hook is out and never while recording, since Canon reads it every second.
- The ROM has three callers: the stop check (return address E0BD265E) and the remaining time (E08CD038, E08CCF9A).
  They get the real limit; any other caller gets at most 59:59, which every mm:ss display can show.
- At the stop check the hook ends the clip itself with Canon's EndMovieRecSequence (E0BD1E4C, what the REC button
  calls) and returns a value that never matches. Canon's own stop first sets a warning that opens the "Movie recording
  stopped" guide, and DlgLiveView drops every key until a real button closes it. **Movie Restart** then presses REC
  as soon as Canon's recording state (0x1654C) is back to 0, i.e. the file is closed: 0.4 s after the stop with 10 s
  clips, about 0.3 s missing between the files, sometimes up to 2 s. [cam]
- Maximums: 1:59:59 up to 30p, 59:59 at 50/59.94p, 29:59 with HFR. Canon's 29:59 patches nothing; shorter limits use
  only the hook; above 29:59 the writer, player and display patches below go in too, all or none.

### 3.2 The MP4 writer

`mp4wInitializeMmlibParam` (E05F07CA) allocates the sample tables at each REC start, twice (sets 0/1, the file-break
double buffer). Every capacity is one pool word, **108,000 entries** (E05F0BE8); MmLibCompose asserts (**Err 70**)
when a count reaches it [code]. A test build with capacity 1800 stopped FHD 29.97p with Err 70 after about 60 s [cam].

| Address | Canon | ML (one card) | Why |
|---|---|---|---|
| E05F0BE8 | 108,000 | 216,000 | capacity: 2:00:07 at 29.97p, 60:03 at 59.94p |
| E05F0BE4 | 864,000 | 1,728,000 | the 8-byte tables (video, co64 ×4, type 7) |
| E05F0BF0 | 576,000 | 1,728,000 | ctts, 8 × capacity (Canon's held 72,000 but is checked against the capacity) |
| E03E6EB8 | AAC vs. the capacity | `cmp.w sb,#0x54000` | AAC (IPB Light) gets its own cap: 344,064 samples, 2:02:20 |
| E05F0BEC | 345,600 | 1,376,256 | AAC table, 4 × 344,064 (Canon's held only 86,400) |
| E05F08D0 | stsc 4096 entries | 16,384 | audio chunks; Canon never checks this table |
| E05F02B0 | 4 MB | 8 MB | moov buffers (§3.3); the third, read-back buffer stays 4 MB (E05F032C) |
| E03A38D8, E05EDAF0 | 4 MB | 8 MB | header-size compares at finalize |

- LPCM (IPB) has no per-sample table, only a sum. AAC adds 46.875 samples and about 2.1 stsc entries per second
  [cam], so Canon's stsc overflows silently after 32.7 min.
- At 1:59:59, 29.97p: 215,758 of 216,000 frames, 337,453 of 344,064 AAC samples, about 15,000 stsc entries.
- Writer pool (193.5 MiB) peak: 163.9 MiB with the tables doubled, 173 with all but AAC cap and stsc (+1.1). [cam]

### 3.3 The moov buffer

- The moov is built in RAM; the builder (E03E9A42) has no capacity check. ftyp + moov + a free box are padded to the
  cluster size, written to a header file and joined with the mdat file by a FIO "Concat": no fixed front reserve.
- A video frame costs 18.55 B of moov, AAC 231 B/s, LPCM about 16 B/s [cam]. At 1:59:59, 29.97p: about **4.3 MB**
  with LPCM, **5.9 MB** with AAC [H, from 50p clips], over Canon's 4 MB.
- Headers over 4 MB take a Canon path that appends zeros in 1 MB steps and can leave up to 511 extra bytes [code].
  The compares at 8 MB keep 4–8 MB headers on the direct path.

### 3.4 The player and the display

- **Player:** ChkTotalFrame (E04EB8A2, in CheckMovieFileInfo) allows fps × 1800 s of frames, so a 60-minute clip
  showed "Cannot playback movie". The moov goes into the player's 270 MB region, so its size is not the limit [code,
  cam]. Patched: 20–50p fps × 1800 → × 14,400 (4 h, E04EB8DC); 23.976p 43,156 → 262,144 frames (E04EB8F4); 29.97p
  53,946 → 262,144 (E04EB904); 59.94p 107,892 → 524,288 (data word E04EBBB4).
- **Display:** the shooting-screen time item (E060B6CE) prints "%02d:%02d". In REC it shows elapsed total minutes; in
  standby it took minutes modulo 60, so 1:29:59 read "29:59". Two words at E060B774 / E060B778 drop the second
  divide: standby shows total minutes, **89:59** [cam], and "119:59" for 1:59:59, as Canon's REC counter prints past
  100 minutes. OlcRecordTime (E096CAB6) clamps itself to 59:59. [code]
- Canon's movie editor keeps its own 30-minute and 4 MB limits: long clips can't be trimmed on the camera. [code]
- **HFR:** 7:29 at 119.88p is 53,826 frames, just under the player's 53,946 for 29.97p: the clip is most likely
  stored as 29.97p slow motion [H], so 7:29 is the player check. With the long-clip patches 29:59 fits.

### 3.5 Measured

- 60-minute FHD 50p IPB Light (HEVC, AAC) on exFAT: stopped by itself at 59:59, one 21.6 GB file, moov 4,456,420 B,
  179,954 frames, 168,706 AAC samples, **7,499 stsc entries** (Canon's 4096 would have overflowed). Chunk offsets all
  inside mdat, ffmpeg decodes it with no errors, and with the player patches it plays on the camera. [cam]
- 1/16-scale build (every table, cap and player limit divided by 16): FHD IPB Light (AAC), 4K IPB (LPCM) and 59.94p
  stopped at the scaled limits with no Err 70, tables consistent, camera playback OK. [cam]
- HFR 100p: a 10:02 clip, 60,238 frames, one 12.8 GB file, checked on a PC. [cam]

### 3.6 Two cards: Err 70 and the light set (issue #1)

- With "Rec. to multiple" Canon runs a second MP4 writer (the "Sub Writer", MOVW_Create E038253C) with its **own**
  tables and moov buffers from the same 193.5 MiB pool; only the stream buffer is shared. The full set adds about
  24 MiB per writer, so two writers run out of pool from about 45 Mbit/s: **Err 70 at REC start**, as issue #1
  reported from FHD 59.94p IPB up. [code, H on the exact threshold]
- **Fix:** ML reads the movie card mask at [[0x81E4]] + 0x1B0 (1 = one card, 3 = Rec. to multiple; PROP_SAVE_MODE
  did not change [cam]) and uses a light set while two cards record:

| | One card | Two cards (light) |
|---|---|---|
| Capacity, 8-byte tables, moov buffers | doubled, 8 MB | Canon's (108,000, 4 MB) |
| AAC cap / table | 344,064 samples | 172,032 (61:09) |
| ctts table, stsc, the two 8 MB compares | patched | patched |
| Maximum ≤ 30p / 50-60p / HFR | 1:59:59 / 59:59 / 29:59 | 59:59 / 29:59 / 7:29 |

- At 59:59 the moov stays under 4 MB (about 3.3 MB at worst); the light set costs about 1.4 MiB per writer. It is
  swapped only outside REC and 5 s after a stop, because the finalize reads the compares. FHD 50p IPB (88 Mbit/s) to
  two cards records [cam].

## 4. Erase on both cards

- **Canon's dialog:** DlgPlayErase keeps its state at 0x22610 (+0 the dialog, +8 where the handle comes from). The
  erase (E0555340) passes the handle to `FM_RemoveFile` (E099DE28), an async FileMgr job that also updates the
  catalog, the file numbers and the free space. [code]
- **Handles:** bits 31–30 drive (1 slot 1, 2 slot 2), 27–18 folder, 17–4 file number, 3–0 type. Rec. to multiple
  gives both cards the same number, so the copy's handle has only the drive bits swapped. [code]
- **ML** (src/tweaks.c, `FEATURE_ERASE_BOTH_CARDS`) polls the dialog word. While it is open, it checks both handles
  with `FM_IsThereHandle` (E09A52C6), gets both paths and requires the same name, size and first 4 KiB. When the
  dialog closes and the file is gone from a card whose folder is still there (a pulled card also hides it), it calls
  `FM_RemoveFile` on the copy and waits for the callback.
- **First camera run:** handles found, `FM_GetFilePath` failed, nothing erased [cam]: the player's handle has type 0,
  so it builds the path of a file *to be created*; for a missing type-5 object it can even assert [code]. ML now
  calls `FC_GetObjectPath` (E0777CC8) with type 5, which returns an error instead, then falls back to a DCIM search.
- Not `FIO_RemoveFile`: Canon's catalog would keep a ghost entry until the card is mounted again [H]. One clip at a
  time: Canon's "Erase images" (select, all) uses other FileMgr calls and is not mirrored. A protected copy is kept.

## 5. Open points

- A real 2-hour clip: the 5.9 MB AAC moov, its info read on the camera (the header file-cache item is tested only up
  to 4.46 MB), 2-hour playback.
- ALL-I: audio stsc per second at 29.97p, 8-bit H.264 ALL-I, the writer pool peak (470 Mbps is 211 GB per hour);
  open gate ALL-I (§1.4), one session on a V90 card.
- HFR: a 119.88p clip, and camera playback past 7:29.
- Two cards: 4K, auto switch card, a 59:59 two-card clip, the pool peak with two writers.
- 24.00p: what the display "24P status" does.

---

**More R6 research notes:** [Open gate internals](OPEN-GATE-INTERNALS.md) · [Hidden Canon features](HIDDEN-FEATURES.md) ·
[RAW video](RAW.md) · [Porting notes](PORTING-NOTES.md) · [Developer tools](../../tools/r6/ptp/README.md) ·
[All R6 docs](README.md)
