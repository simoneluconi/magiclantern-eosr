# Hidden Canon features in the EOS R6 (1.9.0) firmware: research notes

Back to [README](../../README.md).

The R6 firmware is built from code shared with other Canon bodies, so a good part of what the R5 and the cinema
bodies can do is still in the R6 ROM. Most of it is only hidden by a menu table; some of it is cut deeper. This page
lists what was found in November and December 2026, and explains in detail why **native 4K DCI (4096x2160)** does
not work although almost its whole pipeline is there. It is written for Magic Lantern developers and curious
advanced users.

**In short:**

- **Two hidden features work and ship:** Canon's own **ALL-I** for normal movies (module `alli`) and true
  **24.00p** in 4K UHD (module `fps24`). See [USAGE](USAGE.md).
- **4K DCI 4096x2160** has kinds, captions, encoder rows, buffers and a player branch in the ROM, but the
  **LiveView side was cut on the R6**. A one-word fix gets LiveView running in DCI; **stopping it** then hits a race
  in Canon's display pipeline (Err 70). Work is parked.
- **Do not store a DCI movie size on a camera** (section 4): Canon restores it at every boot and the camera stops
  at every movie LiveView start.
- Movie pre-recording, FHD 24.00p, Canon Log 3, HD 720p and Clear scan are listed with what blocks each
  (section 5). Canon's RAW movie encoder (CRM) is covered in [RAW.md](RAW.md).

All addresses are for R6 firmware 1.9.0 (ROM0 at E0000000). Labels: **[code]** read in the disassembly,
**[data]** ROM tables, **[cam]** measured on the camera, **[H]** hypothesis. No Canon code is reproduced here.

---

## 1. How Canon hides things on the R6

- **Menu cell tables.** The Movie rec. size dialog builds its cells from ROM tables. The R6 layouts (selector
  E1F13B74) list only UHD (MovieSize 5) and FHD (MovieSize 0) cells. ALL-I and DCI were hidden this way. [data]
- **Rows with caption 0.** The Movie rec. quality dialog builds its rows from {item, caption} pairs (E1F107C4);
  caption 0 hides the row. Hidden this way: 24.00p, 4K crop, Spatial oversampling. [data]
- **Compiled-out code.** Some setters are a `nop.w` (the 24.00p request in the CameraConductor), some capture modes
  log "Mode Is Not Equipped" (movie digital zoom, the R5's RAW readouts). [code]
- **Strings prove nothing.** 3452 of the 10165 GUI strings are stripped to "@@@@@@@@@@", but the rest is a shared
  superset: 8K, RAW and 4K 119.9 captions are all still there. [data]

Canon's size-kind switch `GuiUtilMovie_ConvertKindToParam` (E0AFAF7A) knows every body's sizes [code]:

| MovieSize | Kinds | Rates |
|---|---|---|
| 0 FHD | 9–22, 70–93, 164–180 | 23.98 → 119.88, incl. 24.00 |
| 1 HD 720 | 23–30, 94–106 | 25 → 119.88 |
| **3 DCI 4K** | 3–8 (another body's format), **111–148** (ALL-I, IPB, IPB Light) | 23.98 / 24.00 / 25 / 29.97 / 50 / 59.94 |
| 5 UHD | 54–67, 149–163, 181–188 | 23.98 → 59.94, incl. 24.00 |
| 8 / 9 8K | 33–53 | ≤ 29.97 |
| 10 RAW (CRM) | 193–212 | 23.98 → 59.94 |

No kind has UHD or DCI above 59.94. [code]

## 2. 4K DCI: what is in the ROM

The 4K readout at ≤ 30p is 5496x2904, a 17:9 shape, and its develop path outputs 4096x2160. Stock UHD is the centre
3840 of that frame. DCI would give the whole sensor width: **about 6.7 % more width** and the 17:9 cinema aspect. [data]

| Piece | Where | State |
|---|---|---|
| Size kinds 111–148; kind 123 = DCI 25p IPB | E0AFAF7A | present [code] |
| Captions "4096x2160 59.94 … 23.98 / 24.00fps" | string ids 0x319–0x31E | present, all languages [data] |
| H.264 rows for MovieSize 3, levels 5.2–6.2 | E1F1CAFC | present [data] |
| HEVC rows (10-bit, Canon Log): IPB 170 Mbps / Light 85 Mbps at L5.1, ALL-I 470 Mbps at L5.2 | HEVC table | present [data] |
| Encoder and MP4 size 4096x2160 | E03879A4 | native [code] |
| CVRAM ring 4; default pool is exactly 7 × 4096 × 2176 × 2.5 | E03BB434, E0372514 | native: the pool is sized for DCI [code, data] |
| ORCA source width 4096 | E03761A4 | native [code] |
| LV IS mode `[LVIS]SetLvModeInfo[4K DCI]` | E0326FC4 | present [data] |
| Player: DCI branch, size check accepts 4096x2160 at every rate | E04EB9F8, E04EB930 | present; a 4096x2160 clip plays [cam] |
| Canon's own "4K-D" and "DCI" icons, bitmap and icon-font glyph | bitmaps 0x40000716 / 0x40000726, U+E057 / U+E043 | present, unused [data] |
| **Cells in the movie size dialog** | R6 layouts | **missing** |
| **LiveView path for output size code 3** | see section 3 | **missing** |

The cells are the easy part: a test build of the `alli` module added DCI cells the same way it adds ALL-I. The
problems start when LiveView restarts in MovieSize 3.

## 3. Why native DCI fails

### 3.1 Camera tests

| Date | Test | Result |
|---|---|---|
| 2026-11-26 | DCI 50p chosen with LV running | freeze [cam] |
| 2026-11-26 | DCI 25p IPB from Canon's menu | aspect mode 12 (17:9 family) → "Invalid BlackBeltParam" assert once LV starts [cam] |
| 2026-11-26 | Same, aspect selector patched to UHD's family (aspect 15) | hard stop 1–2 s after the setting, no log [cam] |
| 2026-11-28 | Same, 20 ms log capture | black screen and freeze within ~20 ms of the LV restart; the capture task stopped too [cam] |
| 2026-12-05 | Fix F1 (3.2) | **DCI LiveView starts and runs**; 1 of 3 LV stops OK, 2 end in Err 70 [cam] |
| 2026-12-05 | F1, without the heavy debug logging of the previous run | LV stops still end in Err 70; that log was not analysed [cam] |

### 3.2 First block: the LV start (found and fixed)

- The LiveView path selector `SelectJobDependant` (core 1, E037F032) picks the develop path id from the **LV output
  size code** (word 9 of the MovieMode table E1C3E544). Its helper E037EDE0 knows only code 0 (FHD) and code 5
  (UHD). Code 3 logs "Raw:%d Reso:%d Asp:%d Hdr:%d FR:%d" and **asserts**. [code]
- The DCI records of the path table (E0FFA238, ids 6–8) are **all zero** on the R6. The R5's DCI cases were cut
  from both code and data. [data, H on the reason]
- The assert is on core 1, where the handler first turns IRQs off; the LV task stops while it holds the capture and
  engine locks, and file writes stall. This fits a silent freeze with no Err 70 and no log, as seen on 11-26 and
  11-28. [code + cam, H on the exact chain]
- **Fix F1:** a RAM copy of the MovieMode table in which the DCI rows (12–19, 28–33, 68–71) carry UHD's output size
  code 5, and one redirected literal (E01BEEB0). LiveView then takes UHD's path 3, while the encoder, ORCA, ring,
  MP4 and Canon's metadata keep MovieSize 3. The aspect patch is no longer needed. [code; LV runs: cam]
- Restoring Canon's own DCI path ids instead would program the engines from zeroed records. [H]

### 3.3 Second block: the LV stop (Canon race, not fixed)

- With F1, leaving DCI LiveView (MENU, a mode change) ends in **Err 70, `EvfCapState.c` line 578**: EvfCap waits
  200 ms for the LV driver to finish, and it never does. [code + cam]
- The dumps show the **YuvToVram (Y2V) stage stuck in its cancelling state with one job executing**. In a good stop
  the cancel chain goes on to the ORCA terminate; here it stops after its first step. [cam]
- Timing from the logs: the stop's cancel aborted the Y2V path ~0.3 ms after it started, **before the ORCA display
  job that reads from it had started**. In normal frames that window is ~0.2 ms and the kick comes well before the
  cancel. After the abort neither end completes. [cam for the order, H for the hardware part]
- **The same stuck state was found in three UHD asserts** (one at boot, two at an HDMI plug). So it is a race in
  Canon's stop, not a DCI-only bug; nothing in the cancel chain is keyed on MovieSize or the ring index. [code + cam]
- The first F1 runs had every debug class at level 1, which delayed the Y2V kick by ~1.3 ms, right into the
  window. That looked like the cause [H], but the run without that logging still failed. Why DCI hits the race so
  much more often than UHD is **not known**.
- A possible fix was designed, not built: make Canon's Y2V state matrix (E0FF2018) treat a cancel during an
  executing job like a cancel before it ("wait for the running frame"), through a RAM copy and one pointer. Medium
  risk: that Canon path is untested.

### 3.4 Also missing for recording

Even with LiveView fixed, native DCI recording was never tested. Known gaps:

- **Storage estimate:** the bitrate rows that size the remaining time **and the movie storage reservation**
  (E100BA3C) are 0 for DCI IPB and Light, so Canon falls back to a default of about 58 Mbps, roughly half the real
  rate. [data; effect on recording: H] Fix before any DCI recording.
- **Labels:** the size/fps line and the glyph row in Movie rec. quality, and the LV and Q size icons, have no
  DCI entry and stay blank. Every caller checks for NULL, so this is cosmetic. [code]
- 50/59.94p (path ids 4/5), HDMI and the Canon player with native DCI clips: untested.

An alternative route, DCI as a third mode of the open gate module (UHD's LiveView, encoder set to 4096x2160),
recorded 4096x2160 clips in early open gate tests [cam], but it uses the same Y2V/ORCA pipeline [code] and Canon's
metadata says UHD. It was not pursued. For the full 4096 width today, open gate 3:2 records 4096x2736.

## 4. Warning: a camera stuck in 4K DCI

> **Do not set MovieSize 3 or any DCI kind (111–148) on a camera**, not from a module, not over USB, not as a test.

- Canon stores the movie size kind and **restores it at every boot**, then starts movie LiveView **before ML's
  modules load**. Without F1 that start hits the core-1 assert (a freeze); with or without it, any LV stop can end
  in Err 70. The result is a camera that fails every time it enters movie mode. This happened during these tests.
  [cam]
- The movie size is a stored setting, so a battery pull alone does not clear it; use the recovery below. [H]

**Recovery** (worked on the camera):

1. Battery out and back. Power on with the Photo/Video switch on **Photo**: photo LiveView does not take the movie
   path selector. [cam; code for the selector]
2. Connect USB to a computer. Switch to **Video with the cable still connected**: the camera stays on the
   PC-connection screen and movie LiveView does not start.
3. Over USB/PTP, set the movie size kind back to a UHD kind with Canon's `SetMovieSizeKind` (E0AFB956), for example
   **58 = 4K UHD 25p IPB** (55 = 29.97p, 66 = 23.98p). With the [developer tools](../../tools/r6/ptp/README.md):
   `ogptp.py call 0xE0AFB957 58` (Thumb address, odd). In Photo or PC mode, reading the kind returns the photo LV
   kind, not the movie one.
4. Unplug USB: LiveView starts in 4K UHD.

## 5. Other hidden or unreachable features

| Feature | In the ROM | What blocks it | State |
|---|---|---|---|
| **ALL-I** (UHD, FHD ≤ 30p) | kinds, H.264 and HEVC rows, recording chain [code, data] | menu cells only | **ships** (`alli`) |
| **UHD 24.00p** | fps index 9, 60.00 Hz base sync, 24000/1000 time base [code] | setter compiled out, empty sensor timing column 9 [data] | **ships** (`fps24`) |
| **Movie pre-recording** | `MVR_StartPreRecord` (E077D99C), encoder pre-rec, `FlushPreRecData` in the MOV, MP4 and CRX writers, LV state `LV_MOVIE_PRE_RECORDING` [code] | no menu, no property; the only caller is a factory debug command [code] | hard: ML would own part of the record start |
| **FHD 24.00p** | kinds 19/20, 88–90, caption 0x327, H.264 rows [data] | no FHD 24.00 MovieMode row, empty timing and AccumH cells [data] | not backed by Canon; not done |
| **Canon Log 3** | gamma value 3 in the Canon Log dialog table (E1F0DF08), `Log3Gamma`, "CLOG3" [code, data] | value 3 is C-Log 3 [H, strong]; not checked whether stock 1.9.0 already lists it | open |
| **HD 1280x720** | kinds 23–30, 94–106, captions 0x329–0x32E [data] | menu cells only | low value next to stock FHD 100/119.88 |
| **Clear scan** | `TvApex2Clearscan` in the AE conversion (E049D696) [code] | no menu and no property found | not traced |
| Canon hardware false colour / waveform | ORCA FalseColor parameters, `OrcaSubWfm` [names; meaning H] | no user path | ML already has both |
| Canon RAW movie (CRM) | encoder, CRX writer, player | LiveView front end missing; the player's work memory too | done by the crmraw module, which feeds the encoder itself; see [RAW.md](RAW.md) |
| 4K crop row, Spatial oversampling | hidden rows of Movie rec. quality | dead setters; R5 features [code, H] | nothing to gain |

**Checked and not possible** (missing in the sensor, hardware or ROM):

- **UHD / DCI 100–120p:** encoder rows exist, but no size kind goes above 59.94 and the 4K readout modes stop at
  50/60. [code, data; readout limit H]
- **Movie digital zoom:** "LVCAP_MOV_DZOOM Mode Is Not Equipped." The capture mode is compiled out. [code]
- **HDMI RAW:** shared code names only; no raw-to-HDMI path. [code, H]
- **Proxy recording:** the "Proxy" strings are the network proxy server; no proxy writer path found. [data]
- **4-channel or 24-bit audio:** nothing in code; the audio API covers mic, attenuator, wind cut, AAC / LPCM. [code]
- **Canon's own shutter angle and focus breathing correction:** no strings at all. (ML's shutter angle is its own
  feature.) [data]

## 6. Open points

- DCI: read the log of the last LV-stop failure and check that it shows the same stuck Y2V state; then try the
  state-matrix fix of 3.3. Why DCI hits the race more often than UHD is the main unknown.
- DCI: fill the storage estimate rows before any recording; then 50/60p, HDMI and playback, one at a time.
- Canon Log 3: check on a stock 1.9.0 camera whether the Canon Log settings already offer value 3. If not, the gate
  is in the list builder (around E0B6BDDC).
- Pre-recording: the debug command's sequence (properties 0x8004008A, 0x800000CD, 0x800000C7, then the pre-record
  start) and the MVR state handler (E077C4A8) are the starting points for arm / flush hooks.
- Clear scan: trace the pointer table that calls the AE conversion.

---

**More R6 research notes:** [Open gate internals](OPEN-GATE-INTERNALS.md) · [Video unlocks](VIDEO-UNLOCKS.md) ·
[RAW video](RAW.md) · [Porting notes](PORTING-NOTES.md) · [Developer tools](../../tools/r6/ptp/README.md) ·
[All R6 docs](README.md)
