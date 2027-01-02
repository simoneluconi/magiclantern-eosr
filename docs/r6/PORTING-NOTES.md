# Porting notes: Magic Lantern internals on the EOS R6 (1.9.0) / DIGIC X

Back to [README](../../README.md).

This page collects the non-obvious things found while bringing standard Magic Lantern code up on the R6. It is
written for ML developers working on this port or on another DIGIC X camera.

**In short:**

- **patch_mmu works on DIGIC X** with the DIGIC 8 code path. The hard limit is not the MMU but **DryOS user_mem**
  (1.07 MB, of which Canon needs 512 KB free): only one remap page fits at boot. Everything else comes from Canon's
  AllocateMemory pool after boot, in small blocks, and the big sets only when a feature is turned on.
- **A GUI handler cannot swallow a dial on the R6.** The CameraConductor (CC) changes Tv / Av / ISO / exposure
  compensation itself before the GUI event reaches ML. The fix is an 8-byte hook on CC's "dial judge" (0xE02EBBA6).
- **ML draws into a compositor layer of its own**, above Canon's GUI layer (§3.1). Canon paints its layer from its own
  task (CtrlSrv) with no lock: anything that asks Canon to repaint must run in CtrlSrv. While recording no Canon
  dialog is under the ML menu, which is the cause of both the dial problem and the missing "REC" after the menu closes.
- **The R6 LCD cuts menu text earlier than ML thinks:** keep help and warning lines at or below ~660 px.

All addresses are for R6 firmware 1.9.0 (ROM0 at E0000000, ROM1 at F0000000, 32 MiB). Labels: **[code]** read in
the disassembly, **[data]** ROM tables or initialised data, **[cam]** seen or measured on the camera, **[H]**
hypothesis. ML-side facts name the source file. No Canon code is reproduced here.

Prior work: andrewpoison's R6 1.9.0 port (FaceYuv as the LV image, release through Canon's switch callbacks, Code768
exposure values, lens structures), and the ML team's DIGIC 7/8 patch_mmu and DIGIC X (R5) work.

---

## 1. patch_mmu on the R6

### 1.1 Canon's tables and the stubs

Canon sets up the MMU exactly as `mmu_utils.c` expects on DIGIC 7/8: Cortex-A9 MPCore, short descriptors, the same
0x4900-byte layout (one 0x4000 L1 for TTBR1, one 0x400 L2 per core, one 0x80 TTBR0 L1 per core, TTBCR.N = 7).

| Item | R6 1.9.0 |
|---|---|
| Table template (`CANON_ORIG_MMU_TABLE_ADDR`) | ROM 0xE0000000, 0x4900 bytes [code] |
| Live table | bootloader copies the template to 0xDFFC0000 and fixes the TTBR0 L1 entries at +0x4800 / +0x4880; the live table differs from the template only there [code + cam] |
| TTBRs | TTBR0 = 0xDFFC4800 (+0x80 on cpu1), TTBR1 = 0xDFFC0000, set by the bootloader; no TTBR write in the main firmware [code] |
| ROM mapping | 0xE0000000-0xE7FFFFFF and 0xF0000000-0xF7FFFFFF are **16 MiB supersections** (normal WBWA, privileged read-only), so `split_l1_supersection()` is needed [data] |
| `change_mmu_tables` | 0xE07D4992 (same body as the bootloader's MMU enable; local TLBIALL only) [code] |
| `dcache_clean_multicore` | 0xE0154920 (PL310 at 0xC1100000, clean by PA) [code] |
| `memcpy_dryos` | 0xE07DA0C8, **ARM** code (the only ARM stub) [code] |
| `task_create_ex` | 0xE07B95BE (6th argument = CPU, ≤ 1) [code] |
| `send_software_interrupt` | 0xE0164540 [code] |
| `_request_RPC` / `clear_RPC_request` | 0xDFFC7D72 / 0xDFFC7D92, in RAM code that the firmware copies from ROM 0xE2039F20; 0x20 apart, as on M50 [code] |
| `DRYOS_SGI_HANDLERS_PTR` | 0x4008 (same as 850D); Canon registers SGI 0xA..0xD at boot [code] |

- ML copies the **template**, not the live table, as M50 / 850D do: it cannot change under ML, while Canon's flash
  code temporarily unmaps ROM in the live table [code].
- Canon's own L2 tables already use 4 KiB small-page descriptors, so the core accepts them; ML still uses 64 KiB
  large pages [data].

### 1.2 The budget: user_mem, not the MMU

| Pool | Size | Notes |
|---|---|---|
| DryOS user_mem (ML's image + bss) | 0x112D70 = 1.07 MB from 0x190098 | Canon's init_task and `boot-d678.c` both require 0x80010 bytes left; below that the camera stays black with the red LED [code + cam] |
| AllocateMemory | 0x12C9000-0x2140000 = 14.5 MiB | 3.5-5.4 MB free after boot depending on what is loaded [cam] |
| shoot_malloc / SRM | none | `CONFIG_MEMORY_SHOOT_MALLOC_NOT_WORKING`, `CONFIG_MEMORY_SRM_NOT_WORKING` |
| DryOS system memory | 904.5 KiB; ~234 KB free with ML's task stacks moved out (29 KB, largest block 16 KB, before) | measured [cam] |

- One 64 KiB page plus its L2 table costs about 65 KB. Three boot pages did not boot [cam]; two left 6.4 KB above
  the limit (build map).
- `generic_mmu_space` is aligned to 64 KiB. Inside `patch_mmu.o`'s .bss that alignment padded the file's other
  variables and the .bss start too: 50 + 53 + 65 KB of padding on R6. It now has its own input section, placed first
  in .bss (`.bss.mmu_space` in `magiclantern.lds.S`), which gave back about 118 KB. Worth having on every MMU camera.
- Putting the MMU space at the start of the AllocateMemory region before DryOS sets it up (as 200D does for the
  whole of ML) **did not boot** [cam].

### 1.3 Runtime pages

The R6 config (`platform/R6.190/internals.h`) uses the runtime-page options added to `src/patch_mmu.c`:

| Option | R6 | Meaning |
|---|---|---|
| `CONFIG_MMU_REMAP_PAGES` | 1 | boot page in ML's bss; early patches can only use this one |
| `CONFIG_MMU_RUNTIME_PAGES` | 8 | taken from AllocateMemory once DryOS is up (an INIT_FUNC) |
| `CONFIG_MMU_RUNTIME_PAGES_MAX` | 40 (30 until 2026-12-16) | more pages taken on demand with `mmu_reserve_pages_for_patches()` |
| `CONFIG_MMU_RUNTIME_L2_TABLES` | 14 | one L2 per 1 MiB section; the tables live in the runtime blocks, only a 76-byte info struct per table stays in bss |
| `CONFIG_MMU_RUNTIME_PAGES_PER_BLOCK` | 4 (default) | at most this many pages per AllocateMemory block |
| `CONFIG_MAX_PATCHES` | 80 | patch slots (default 32 was too few with open gate; open gate and 24.00p together use 64) |

Pages in use on a stock R6 build: the dial hook in 0xE02E (applied first, so it takes the boot page), and at runtime
the movie time limit 0xE074, the writer 0xE05F / 0xE03A / 0xE03E / 0xE05E, the player 0xE04E, the time display 0xE060
and the heat timer 0xE0D9. On demand: the opengate module 15 pages and fps24 6 (0xE1F1 shared), so 28 with both.
Pages stay mapped until reboot, so the pool must hold every feature used in one boot: with open gate 3:2 and 4:3,
the crmraw playback hook and then 24.00p, 26 runtime pages were in use before fps24 asked for 4 more, and the old
limit of 30 refused it (-5). [cam]

Lessons, each from a camera failure:

- **Remap pages outside the batch.** `apply_patches()` disables interrupts for the whole batch, and remapping a page
  (64 KiB copy, park cpu1, cache clean) inside it made a 19-page first apply long enough for Canon's A/V sync check to
  assert (LipSyncCalc.c:185) [cam]. Pages are now remapped one by one, each in its own short section, before the
  batch (`mmu_remap_rom_page()`).
- **Never ask for a block larger than Canon's largest free region.** After many LCD / EVF / HDMI switches the
  largest region fell to 183 KB (4.2 MB free in all); a ~330 KB request then never returned [cam]. Blocks now
  shrink to fit `GetSizeOfMaxRegion` (0xE07D5332), and the feature reports "Not enough memory" if not even one page
  fits. A ~710 KB block also failed once while 4-page steps worked, hence the 4-page cap.
- **Keep the pool whole.** AllocateMemory is next fit: each search starts where the last one ended, so the small
  blocks Canon replaces at every LCD / EVF switch spread over the whole pool. Every 50 ms ML calls Canon's own rewind
  (0xE07D57A8: the next search starts at the lowest free block). After 420 switches the largest region is still
  1.9 MB, it was 35 KB [cam].
- **Don't reserve big sets at boot.** Reserving open gate's pages (~1.1 MB of AllocateMemory) soon after boot, with
  the feature off, gave Err 70 (EvfCapState.c:578) when HDMI was plugged in by hand with LV on the LCD; without the
  reservation the same plug-ins were clean [cam]. Pages are now taken when the user turns the feature on.
- The patch system refuses an identical start address but **does not detect overlapping ranges**; unpatching
  overlapping patches in the wrong order corrupts the page. Apply each record as one patch.
- A patch must not cross a 64 KiB page (`find_L2_for_patch()` refuses it); the heat table patch is one 0x400-byte
  patch at 0xE0D9CEAC, inside page 0xE0D9.

Generic fixes made on the way, all in `src/patch_mmu.c`: `sizeof(MMU_L2_TABLE_SIZE)` evaluated to 4 in
`calc_mmu_globals()`, so the space check could pass while L2 tables overran; `find_phys_mem()` did not return NULL
when no L2 table matched; the number of boot pages, runtime pages and L2 tables is configurable. The other MMU
cameras build unchanged with the defaults.

## 2. Dials and the CameraConductor

### 2.1 What happens to a dial click

- The dial switch events reach **CameraConductor first**, not the GUI. For each dial action, CC's LV and MOVIE state
  tables (around 0xE05E3CF2 and 0xE02FA3EE) call a judge, **0xE02EBBA6(sw_id, &func)**, and act on its answer [code]:

| Answer | CC does |
|---|---|
| 0 | drop the delta |
| 1 | not handled |
| 2 | **change the assigned setting itself** (Tv / Av / ISO / exposure comp, 0xE06E118C), and also forward the event to the GUI |
| 3 | forward to the GUI only (0xE0287C50 → UiOpe → GUI event) |

- Switch ids: **0x35** main dial, **0x36 / 0x37** the two quick control dials, **0x64** the lens control ring
  [code].
- The judge picks 2 or 3 from CC's own GUI state (ctx+0x940). With Canon's MENU open (the normal case under the ML
  menu) it answers 3, the ML menu eats the event, nothing changes. **While recording**, Canon does not open its MENU
  (`GUIMODE_ML_MENU` is 0 then, see §3), CC answers 2, and the dials changed exposure under the ML menu [code + cam].
- So the ML menu receives `BGMT_WHEEL_*`, returns 0, and the setting changes anyway: nothing ML does in
  `gui_main_task` can stop it. PROP_ICU_UILOCK does not gate this path either (no reference to it in the CC dial
  code) [code], and property writes are off on the R6 anyway.

### 2.2 The hook

`platform/R6.190/include/platform/mmu_patches.h` hooks the judge's entry with a standard `function_hook_patch` in
`normal_code_patches`. Its first 8 bytes are three instructions with no PC-relative operand, so the naked trampoline
re-runs them and jumps back with `ldr pc` (which keeps the flags the next branch needs). The decision is plain C:

```c
static int cc_dial_to_gui_only(int sw_id)   /* runs in Canon's CC task: read globals only */
{
    if (gui_menu_shown())
        return sw_id == 0x35 || sw_id == 0x36 || sw_id == 0x37 || sw_id == 0x64;
    if (sw_id == 0x35 && MAIN_DIAL_LOCKED())
        return 0;                           /* LOCK button: Canon drops the click */
    if (sw_id == 0x35 && (shutter_angle_owns_main_dial() || photo_shutter_owns_main_dial()))
        return 1;
    return 0;                               /* else: Canon's original judge */
}
```

When it returns 1 the hook answers 3 (callers that get 3 don't read `func`).

- **ML menu:** while it is shown, every dial only moves the menu, recording or not. Close it and the dials are
  stock again [cam].
- **Movie > Shutter** (`src/movtweaks.c`): with Angle or Fine in use, the main dial is forwarded to the GUI only,
  and `handle_shutter_angle_dial()` (called from `src/gui-common.c` after the menu keys) steps the angle or the fine
  speed; Canon's Tv stays where it was. Hand test passed with the angle [cam]. With the submenu's Main dial on
  "Default" the hook and the handler leave the main dial alone, so it keeps its Customize Dials function (e.g.
  aperture); angle and speed are then set in the submenu. Shoot > Fine shutter does the same for photos
  (`src/photo_shutter.c`).
- Testing tip: fake clicks with `GUI_Control` go straight to the GUI and **do not exercise CC**; in PTP remote mode
  Canon ignores them for Tv anyway. The hook can only be checked with the real dials [cam].
- The rear dial's `BGMT_WHEEL_UP` / `BGMT_WHEEL_DOWN` in `platform/R6.190/gui.h` are swapped compared with the R5
  values [cam].

### 2.3 Movie > Shutter: the exposure in sensor lines

- `SetTgParam` (0xE03248A6) copies each frame's parameters to 0x130A68: +0 VD and +0xE AccumH, the exposure, both in
  sensor lines. The line time is at 0x11EE0 in 10 ns units (42.22 µs at 4K up to 30p, 19.41 µs at 4K 50/60p) [code].
- Canon's debug command `lv_debug_acc` keeps a line count at **0x11EBC**; when it is not 0, SetTgParam puts it over
  AccumH in every frame [code]. 4K 25p, Canon at 1/80: AccumH 293; 0x11EBC = 474 gives AccumH 474 = 1/49.97
  (180.1°); 0 restores 293 [cam].
- In ML these are `FRAME_SHUTTER_LINES`, `FRAME_VD_LINES`, `FRAME_LINE_TIME_X100` and `FRAME_SHUTTER_LINES_OVERRIDE`
  (`consts.h`, `CONFIG_FRAME_SHUTTER_LINES`). No ROM patch, so the feature toggles without a reboot.
- The fine speed is kept in nanoseconds and turned into lines for the current mode; one dial click is one line.
- At 100/120p Canon's nominal rate is the clip's, 25/29.97: the angle needs the real rate, 4 times that.
- Movie M only (Canon's AE does not know the override), cleared outside movie M, outside LV and when OFF.
- While recording: each change lands as a one-frame step about 0.4 s after the click, the whole frame at once (no
  split frame) [cam]. The MP4 metadata keeps Canon's dial value (e.g. 1/80) [cam].

## 3. Drawing, redraw and overlays

### 3.1 Who paints

- ML has a **layer of its own** (`CONFIG_COMPOSITOR_DEDICATED_LAYER`), above Canon's GUI layer: Canon's redraws don't
  erase ML's pixels, and ML's don't erase Canon's. This is why the red REC frame and Display > Info on
  Canon screens can stay over Canon's INFO screens.
- Canon's **AF frames** are in a display plane of their own, in front of both layers: nothing ML draws can cover them.
  `menu.c` turns that plane off while ML's menu is shown (`DISP_LAYER_AF_FRAMES`). ML's screenshots never show them.
- Canon's GUI runs in task **CtrlSrv**: GuiMainTask only forwards events to it. Painting is synchronous, in the task
  that asks for it, and **takes no lock**; only the final VRAM transfer takes `winsys_sem`, which stays taken until
  the display has really been updated [code].
- VMIX rebuilds its XCM context **before** taking `winsys_sem`, so ML's `XimrExe` can meet a half-built context [code].
  ML now takes `winsys_sem` with a 100 ms timeout and retries later (`src/bmp.c`); an infinite wait hung on LCD ↔ EVF
  switches (found in andrewpoison's port).
- The `dialog_redraw` stub (0xE078DED8) is really **WINSYS_DisplayDialog**: on a dialog already shown it only logs
  "already Display!!!". The dirty-rect flush is 0xE078C8C4 (`dialog_refresh` in `stubs.S`) [code].
- On DIGIC X without a dedicated layer `_redraw_do()` only erases ML's own pixels (`src/zebra.c`): calling Canon's
  dialog repaint from GuiMainTask runs a non-reentrant VMIX path outside CtrlSrv.
- Opaque black (0xFF000000) shows as see-through on the R6; ML's palette uses 0xFF010101 for black [cam].

### 3.2 The ML menu while recording

- Normally the ML menu opens over Canon's MENU (`GUIMODE_MENU` 0x2003). While recording Canon does not switch to its
  MENU (the GUI mode stayed 0 and the ML menu closed after ~0.5 s) [cam], so `GUIMODE_ML_MENU` is 0 while
  `RECORDING` and ML draws its menu straight over LiveView.
- Two consequences: the dials reach CC unfiltered (§2), and when the menu closes nothing repaints the static items
  under it. **"REC" stayed missing**: Canon only repaints what changes, and the record time comes back each second
  while "REC" never changes [cam].
- Fix (`CONFIG_CANON_GUI_REPAINT`, `canon_gui_repaint()` in `src/bmp.c`, called from `menu_close()` when no Canon
  dialog was under the menu): ask CtrlSrv, through its own timer service `CtrlSrv_SetTimerAfter` (0xE09ABC20, the
  callback runs in CtrlSrv), to run Canon's full-screen repaint pair `WINSYS_LockRefresh` (0xE07B8D1A) /
  `WINSYS_UnlockRefresh(0, 0, 0x400, 0x21C)` (0xE07B8CDE), the same pair `UpdateLiveViewDialog` ends with. WINSYS
  coordinates are 1024x540 for LCD and EVF [code].
  - It retries while Canon is in a batch, deferred or has physical refresh off (WINSYS state at 0x18430, +8 / +0xC /
    +0x10), and while ML's own refresh holds `bmp_lock`.
  - ML writes nothing to the layer until Canon has repainted (1 s safety timeout). Lock order: `bmp_lock` →
    `winsys_sem`; Canon never takes `bmp_lock`.
  - At most one request pending: CtrlSrv's timer pool is small and asserts when empty [code].
- Faking GOT_TOP_OF_CONTROL (0x800) would not help: the LV dialog has no case for it, and Canon's own full repaints
  are the call pair above [code].
- The same CtrlSrv timer is used for the "Format card, keep ML" dialog text (`CONFIG_DIALOG_TEXT_IN_CTRLSRV`, §4).

### 3.3 LiveView image and overlays

- No LV display buffer that ML can read is known (`YUV422_LV_BUFFER_DISPLAY_ADDR` is 0). ML's LV image is Canon's
  **FaceYuv** copy (`CONFIG_FACEYUV_LV`, `platform/R6.190/faceyuv.c`): UYVY with signed chroma, 4 buffers on IBus
  channel 1, read through the uncached alias of a static memif window [code + cam].
- Its size follows the LV mode: **640x426** in photo mode, **640x360** (the 16:9 band Canon shows) in movie mode,
  also while recording. The size word at 0x11FC8 changes at the LV mode change; for about 2 s after a photo ↔ movie
  switch the records still describe frames of the old size, so the size is checked at every source [code + cam].
- The screen layout comes from Canon's live per-output image info (`MEM(0xEA60)` + slot): any full-width image
  centred in ML's 3:2 area is mapped (photo, movie 16:9, the Display > Anamorphic windows), and with open gate the
  pillarboxed 4:3 one too. HDMI gives no image, so the overlays that read it stay off. On the EVF, ML's 720x480 sits on the
  panel's middle 1280x854 area, so ML's 3:2 area starts at row -30 [cam].
- ML's LV overlays draw only in Canon's clean INFO screen (`LV_OVERLAYS_MODE` 3), and not for 3 s after a shooting
  mode change, when Canon shows its own info (`CONFIG_LV_INFO_AFTER_MODE_CHANGE_MS`). The ones that read the image
  also need a FaceYuv frame: LCD or EVF alone.
- Canon's "REC" sits in ML's top bar area in movie mode: that corner stays empty (`CONFIG_REC_INDICATOR_IN_TOP_BAR`).
- Page 0 is unmapped on the R6: range-check every pointer taken from Canon's structures before reading it.

## 4. Other platform facts

| Area | What to know |
|---|---|
| LV and REC state | `lv` follows PROP_LV_ACTION (0 = LV running); Canon's MENU stops LV, so `lv` is 0 inside the ML menu. `RECORDING` follows PROP_SHOOTING_TYPE == 4 (`CONFIG_RECORDING_FROM_SHOOTING_TYPE`): it is 0 during Canon's first second of a clip. PROP_MVR_REC_START handlers stay denied [code + cam] |
| Movie mode | photo / movie is a switch, not a dial position: `is_movie_mode()` uses PROP_LV_MOVIE_SELECT == 2 (`CONFIG_NO_DEDICATED_MOVIE_MODE`). PROP_VIDEO_MODE is never posted; the frame rate comes from PROP_MOVIE_CONTROL_PARAM [cam] |
| Exposure properties | Movie and photo use the **same IDs** (0x80000005 Tv, 0x80000006 Av, 0x80000007 ISO); Canon swaps the stored set in [code]. Values are signed **Code768** (APEX × 768): 1/125 = 0x1500, f/1.4 = 0x0300, ISO 100 = 0x0F00, ISO 0 = auto (`CONFIG_EXPO_CODE768`) [code + cam] |
| "ISO A" | PROP_ISO was on `prop_handler_deny`, copied from the DIGIC 8 template, so ML always showed auto. Now read and converted with `CODE768_TO_RAW_SV`. The R6 has no PROP_ISO_AUTO [code] |
| Tv at boot | Canon can post Tv before PROP_SHOOTING_MODE_2; ML keeps it and applies it once the mode allows (the bar showed 1/125 before) [cam] |
| Property writes | `CONFIG_PROP_REQUEST_CHANGE` is off. Four narrow writes, in the form of Canon's own requests (`prop_write_allow[]`): PROP_BATTERY_REPORT (battery %), PROP_REBOOT (after a format), PROP_TVAF_CONTINUOUS_STATE (Face-only AF) and PROP_SHUTTER, Canon's own steps only (Shoot > Fine shutter) |
| Shutter release | `call("Release")` leaves a factory job open; power-off then waits until a battery pull [cam, andrewpoison]. SW1 / SW2 call Canon's switch callbacks CC_SW1_CBR / CC_SW2_CBR instead (`CONFIG_SW12_VIA_CC`) |
| Beep | No piezo and no MPU beep: Canon's sound-effect layer has a fixed-pitch tone generator and a PCM channel. ML plays its own tone as PCM with `SE_BeepStart(0, request)` (0xE085E044), as Canon's `SE_TestWavPlayStart` does (`CONFIG_BEEP_SE`). Canon's Beep setting silences ML too; never while recording [code] |
| Format, keep ML | Dialog words 0x354CC (Begin; drive at 0x354C8, 1 = A:) and 0x3ACF8 (Execute). INFO is free in the Begin dialog. The backup must stay ≤ 2 MB of AllocateMemory: the upstream 15 MB buffer never fits and the retry loop would lock the UI for good. Restart with PROP_REBOOT, value 0, len 4 [code + cam] |
| Card devices | `sd_device[1]` is A: (slot 1), `sd_device[0]` is B: (`SD_DEVICE_INDEX_A/B`, used by `src/bootflags.c`) [code] |
| Battery | PROP_BATTERY_POWER uses Canon's CCAPI level enum (0 low, 1 half, 2 full, 4 high, 5 quarter, ...), not 0/1/2 bars (`CONFIG_BATTERY_POWER_CCAPI_LEVELS`). The % (PROP_BATTERY_REPORT) is sent only on request, so `battery.c` asks every 10 s. USB supply state is 0x800300C1 [code] |
| Playback zoom | No fixed RAM word: `IMGPLAY_ZOOM_LEVEL_ADDR` in `consts.h` is still wrong. Canon computes the same value in `PlayUtility_GetPlayImageZoomIndex` (0xE0719CE4: -1 index, 0 full image, > 0 zoom steps) [code] |
| Temperatures | The 30 / 40 min 4K limits come from a time-based heat budget table (0xE0D9CEA4, 24 rows), not a temperature reading; sensor thresholds are a separate mechanism. Movie > Heat timer scales only the table's seconds. See [OVERHEAT](OVERHEAT.md) [code + cam] |
| lens_info | When reading ML's `lens_info` from outside (PTP), compute offsets from the build: `raw_shutter` is byte +125, after `picstyle` [cam] |
| ROM1 | 32 MiB on the R6, not the 64 MiB `src/rom_values.h` assumes for DIGIC X (`ROM1_SIZE`) |
| Property handlers of modules | ML registers its property list with Canon once, at boot. No port has a `prop_unregister_slave` stub, so `prop_update_registration()` could not add the properties of modules loaded later: a module (or Lua script) only got the properties the core listened to anyway. Now each update that adds properties registers them as an extra Canon slave with its own token (up to 8; `src/property.c`) [code + cam] |
| Stopping the LV | PROP_LV_ACTION does **not** stop the LiveView: `PauseLiveView()` leaves `lv` at 1 and the frames running. Canon's MENU mode does (`SetGUIRequestMode(GUIMODE_MENU)`). `lv_stop_request(what, done, max_ms)` (`src/tweaks.c`) asks for such a stop once the camera is idle in the LV, polls `done()` and goes back; requests close together share one stop. Used at power-on, where ML reads its config after the modules load (~1.2 s), about when Canon starts the LV: the anamorphic window records and the open gate need a display setup after their write. Canon's menu shows for ~1 s; a black ML screen did not cover it [cam] |
| Gyro and accelerometer | Canon's IS controller fills N-sample buffers through the shared memory at 0xD9005000 (debug logger `GyroLogStart`, start routine 0xE04BBD38). See [GYROFLOW](GYROFLOW.md#how-the-module-works) [code + cam] |
| DCIM folder name | PROP_DCIM_DIR_SUFFIX reads `EOSR6` while Canon's folders are `100CANON`: `get_dcim_dir()` names a folder that doesn't exist, and `FIO_CreateFile` creates it. The gyrolog module looks the folder up on the card instead. `FIO_RenameFile` is a copy + remove here (no `CONFIG_FIO_RENAMEFILE_WORKS`): never use it on a folder [cam] |
| Movie digital IS | PROP_MOVIE_DIGITAL_IS 0x80000055, two equal words: 0 off, 1 on, 2 enhanced; posted while Canon's menu is open. On, the 4K movie LV runs on Y2V path 4 instead of 3 (found with a property log) [cam] |
| Time zone | `LoadCalendarFromRTC` leaves `tm_isdst` and `tm_gmtoff` at 0. Canon's setting is a struct at [0x6F38]: +0x20 table length (33), +0x24 table of {offset in minutes, zone}, +0x28 daylight saving 0/1, +0x2C offset of a zone not in the table, +0x30 zone. The zone indexes are the makernote TimeZoneCity codes (19 Paris, 20 London). `get_time_zone()` in `src/util.c` reads it (`CANON_TIME_ZONE` in `consts.h`; layout from andrewpoison's notes) [cam] |
| Lens aperture range | `lens_info.raw_aperture_min/max` come from PROP_LENS_DYNAMIC_DATA AVO / AVMAX, Code768 converted (`CONFIG_EXPO_CODE768`); they were 0 before [cam] |
| Debug logs and crash log | `FEATURE_DEBUG_LOGS` (`src/debug.c`): `debug_log(who, fmt, ...)` / `debug_log_line()` copy a line to ML's disk log (`src/log.c`), here in its append mode (`init_log_append`: the file is opened, written and closed every 0.5 s, so a hang keeps what was flushed). Safe from handlers (memory copy only). Lines before ML's config is read wait in a 4 KB buffer. Modules look the functions up weakly. `CONFIG_CRASH_LOG` was off on the R6; on now: ML's assert hook at `DRYOS_ASSERT_HANDLER` writes `ML/LOGS/CRASHnn.LOG` (`CONFIG_CRASH_LOG_DIR`) and `dm_ring_dump()` Canon's DryosDebugMsg rings (`DM_RING_PTR` 0x52A8) to `CRASHnn.BIN` (decode with tools/ring/dmx.py). Canon's `dumpf` is not called (`CONFIG_CRASH_LOG_NO_DUMPF`). Camera: ML assert → ASSERT00.LOG + 4-block BIN + DEBUG.LOG line; 62 s open gate clip with the log on, no frame lost [code + cam] |
| LiveView stop on request | `lv_stop_request()` (`src/tweaks.c`) stops the LiveView for a moment through Canon's MENU mode, so that open gate and the anamorphic preview take effect without the user opening a menu. Never while Canon is still switching mode: a stop about 0.1 s after the dial went from photo to movie left Canon's exposure task stuck, and its full message queue asserted 3-4 s later (freeze or restart). The LiveView and the shooting mode must have been the same for 1.5 s, and a request no longer needed is dropped. Camera: frozen at the first or second switch before, 66 switches without a freeze after [cam] |
| Movie Restart | `FEATURE_MOVIE_RESTART` with `MVR_TIME_LIMIT_STOP_CALLER` (`src/movtweaks.c`): ML's own option, here only after a stop at the time limit; `movie_start()` / `movie_end()` press the R6's REC button (`BGMT_PRESS_REC`) |
| Tally light | `FEATURE_TALLY_LIGHT` (`src/movtweaks.c`): the AF-assist lamp through `front_lamp_set()` (`platform/R6.190/function_overrides.c`), one message per change; the lamp keeps the blink rhythm by itself. The MPU ignores the duty byte, but it keeps times down to 1 ms: 1 ms on and 29 off (33 Hz) look like a steady light with about 3% of the brightness, the "Low" level; at 24 Hz and below it's seen to flicker. The warnings use the battery level of ML's icon and Canon's own recording time left on the card [cam] |
| Task stacks | Canon's `task_create()` takes the stack from DryOS system memory (904.5 KiB, nearly full in LV), and asserts (Err 70, `SystemIF::KerTask.c:209`) when no block fits. ML's tasks and the modules' took ~200 KB there: with them Canon's own network start (Wi-Fi scan, `FTP_Initialize`, task NwMgr) failed. `task_create_with_stack()` (`src/tasks.c`) starts a task on a stack the caller owns (R6 stubs create_task_internal / start_task_internal); the R6 `task_create()` (`platform/R6.190/function_overrides.c`) now runs every ML task on a stack from ML's memory (Canon's AllocateMemory pool), freed once the task has ended, so ~234 KB stay free for Canon. Cost: ~200 KB less in AllocateMemory [code + cam] |

### 4.1 From the first R6 fork to standard ML

andrewpoison's R6.190 port broke the ground: FaceYuv as the LV image, drawing into Canon's layer, the release path,
Code768. Several features were R6-only copies (interval, bracket, motion, ETTR, grids). This port replaces them with
ML's standard code and platform switches, and skips what the R6 already does natively:

- **Standard ML, working:** global draw, spotmeter, false colour, waveform, vectorscope, cropmarks, motion detect,
  REC/STBY notify (with a red frame added here), screenshot, beep, colour scheme, lens info / DOF, shutter count and temperatures, modules (Lua, file manager).
- **Standard ML, fed by Canon:** the histogram. Canon hides its own while recording but keeps counting, on the recorded
  levels (Canon Log too); ML draws those counts (`CONFIG_LV_HISTOGRAM_BINS`).
- **Native on the R6, left to Canon:** zebras, focus peaking, intervalometer, bulb timer, AEB, silent
  shutter, magnify.
- **Still blocked:** anything that writes exposure properties (ML's Expo menus, ETTR apply, Lua `camera.*` writes),
  rack / follow focus (lens drive property), and MLV raw video (no raw LV path in the standard modules). Canon RAW
  (.CRM) video works through the crmraw module; see [RAW](RAW.md).

## 5. Menu text width on the R6 LCD

- Help lines (help1, help2) and warnings are drawn in **FONT_MED** (argnor23) at x = 10, so ML gives them
  720 − 2 × 10 = **700 px** (`print_help_line()` in `src/menu.c`). A longer line is justified into 700 px: ML
  condenses it by at most about 1 px per character, then cuts it.
- On the R6 LCD a **693 px line already looks cut** (it ends at x 703 of 720) [cam]. Keep every help and warning
  line at or below **~660 px**, measured with argnor23's glyph widths; all lines built for the R6, upstream ones
  included, were shortened to that.
- The default help2 that lists the choices checks the width (700 px) before appending each choice, so it can still
  end up past 660 px.
- In-camera help pages: made with `doc/mkdoc-cam.py --guide r6cam` from `doc/r6cam/` into `platform/R6.190/doc/`
  (`page-NNN.bmh` pages plus `menuidx.dat`). Three traps:
  - an rst title underline shorter than the title makes docutils emit a system message, and lualatex then stops;
  - with the T1 font encoding the degree sign comes out as another glyph ("180ř"): `mkdoc-cam.py` now writes
    `\textdegree{}`.
  - a section that does not fit one page must be split (`r6cam/check.py` tells).

## 6. Open points

- patch_mmu: auto power off / auto standby with remapped pages is not tested. Canon's power management turns the MMU
  off and on, and ML's tables are in DRAM; a table walk during DRAM self-refresh could hang [H].
- patch_mmu: Canon's flash-write code unmaps ROM in its own live table, while ML's copied tables keep ROM mapped. Not
  studied in detail [H].
- SGI handler slots 0-9 (the ones ML searches with `CONFIG_SGI_HANDLERS`) were not checked on the camera.
- 4 KiB small pages (mixed with large pages in one L2 table) would cut the cost per remap from 64 KiB to 4 KiB; not
  written. Patches that cross a 4 KiB boundary (the heat table, one open gate record) would need splitting.
- Whether any task other than CtrlSrv ever paints Canon's GUI [H].
- Exposure: the exposure compensation format (Code768 or the old 1/8-EV code), and where the auto-ISO result can be
  read in movie mode (PROP_AE_STILL_PHOTO_PARAM or the LV AE RAM at 0x8AFC+0x2E).
- Playback zoom: switch ML to `PlayUtility_GetPlayImageZoomIndex()` through a generic `IMGPLAY_ZOOM_LEVEL` macro;
  the meaning of Canon's play image modes 3-6 needs a camera check.
- PROP_SHUTTER is written only for photos in M, in Canon's own steps. The same kind of narrow write for movie M,
  aperture and ISO would unlock ML's Expo menu, ETTR apply and Lua exposure writes.

---

**More R6 research notes:** [Open gate internals](OPEN-GATE-INTERNALS.md) · [Video unlocks](VIDEO-UNLOCKS.md) ·
[Hidden Canon features](HIDDEN-FEATURES.md) · [RAW video](RAW.md) · [Developer tools](../../tools/r6/ptp/README.md) ·
[All R6 docs](README.md)
