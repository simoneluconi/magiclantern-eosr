/**
 * Camera internals for EOS R6 1.9.0
 */

/** This camera has a DIGIC X chip */
#define CONFIG_DIGIC_X

/** This camera has a full-frame sensor */
#define CONFIG_FULLFRAME

/** Digic 6 and up does not have bitmap font in ROM, try to load it from card **/
#define CONFIG_NO_BFNT

/** disable SRM for now
 * DIGIC X has no old SRM / RscMgr; SRM_*1stJob are dummies that assert
 * (0xE080BB28 / 0xE080BB32, "Resource::RscMgrOldApiStub.c").
 */
#define CONFIG_MEMORY_SRM_NOT_WORKING

/** shoot_malloc (AllocateMemoryResource / AllocateContinuousMemoryResource)
 * gives Err 70 on R6: in PC connection mode (PTP downloads, see
 * src/ptp-chdk.c) and from photo LiveView (a 1 MB screenshot buffer).
 * ML's large buffers come from AllocateMemory instead (14.5 MB pool,
 * about 5 MB free after boot). */
#define CONFIG_MEMORY_SHOOT_MALLOC_NOT_WORKING

/* malloc struct at MALLOC_STRUCT_ADDR uses the V2 layout
 * (get_malloc_info 0xE037C234 reads +4, +8, +0x18, +0x1C, +0x20) */
#define CONFIG_MALLOC_STRUCT_V2

/** ML's lv flag follows PROP_LV_ACTION (src/propvalues.c, lv = !value).
 * On R6 0x80050022 is 0 while LV runs, 1 when it is stopped:
 * - DispOperator's property handler compares 0x80050022 at 0xE0750DCA
 *   ("PROP_LV_ACTION = %d", 0xE0751124)
 * - GuiMainEventHandler handle_START_LV_XX calls GUI_SetLvAction(0)
 *   (0xE07AA730) at 0xE0BD3830
 * - GmtFactory lv_start requests the property with value 0, length 4
 *   (0xE011DC16)
 * Per andrewpoison's camera notes, Canon's MENU (also under the ML menu,
 * GUIMODE_ML_MENU) stops LV, so lv is 0 while a menu is open. */
#define CONFIG_LIVEVIEW

/** This camera can record video: movie_start() / movie_end() (Movie Restart,
 * Lua movie.start / stop), with the REC button (BGMT_PRESS_REC). */
#define CONFIG_MOVIE

/** RECORDING / RECORDING_H264 follow PROP_SHOOTING_TYPE == 4, as on 50D
 * (src/propvalues.c). PROP_MVR_REC_START stays on prop_handler_deny.
 * DlgLiveView sets it, as GUIGate_NotifyShootType (0xE04DE670) maps its
 * GUI type 2 to a 2-byte request {4, 0}:
 * - handleMovieRecordSecCountEvent "StartEncode" (0xE0BD260A), when the
 *   GUI recording state (GUI_SetRecordingState 0xE079B0B0) goes 2 -> 3
 * - the error / posture callback that also sets state 3 (0xE0BD2BA8)
 * The stop callback (0xE0BD274E) sends GUI type 1, i.e. 3 = LV.
 * So RECORDING is 0 during Canon's first second (states 1 and 2) and
 * while the file is closed (state 5). Canon's heat model checks the same
 * value (0xE04E8440). */
#define CONFIG_RECORDING_FROM_SHOOTING_TYPE

/** Does the mode *dial* have movie mode? R6 does not: photo / movie is a
 * separate switch, as on 200D / 6D2. In movie mode PROP_SHOOTING_MODE_2
 * keeps the dial's mode (e.g. 3 = M), never SHOOTMODE_MOVIE, and
 * PROP_LV_MOVIE_SELECT is 2 (LVMS_ENABLE_MOVIE); andrewpoison saw the
 * same on camera. Without this, is_movie_mode() was always 0: the
 * LiveView info bars showed photo items while recording. */
#define CONFIG_NO_DEDICATED_MOVIE_MODE

/** Canon's "REC" indicator is drawn at the top right of the screen, in
 * ML's LiveView top bar (seen on camera, movie mode): keep that corner
 * empty in movie mode (src/lens.c, rec_indicator_space_update). */
#define CONFIG_REC_INDICATOR_IN_TOP_BAR

/** CONFIG_CANON_GUI_REPAINT (src/bmp.c canon_gui_repaint; stubs.S) was
 * needed while ML drew into Canon's GUI layer: Canon repaints only what
 * changes, and "REC" stayed missing after the ML menu closed. ML now has
 * its own layer (CONFIG_COMPOSITOR_DEDICATED_LAYER) and never erases
 * Canon's pixels. */

/** ML beeps (src/beep.c) through Canon's sound-effect layer, as DIGIC X
 * has no StartASIFDMADAC: beep.c's tone (48 kHz mono PCM, DMA memory)
 * is played with SE_BeepStart(0, PCM request), the way Canon's own test
 * command SE_TestWavPlayStart (0xE085E8CA) plays B:/BEEPn.WAV. Canon's
 * beeps come from a fixed-pitch tone generator, so ML's sound different.
 * Canon's "Beep" setting (PROP_BEEP) also silences ML; never while
 * RECORDING. No property or register write. */
#define CONFIG_BEEP
#define CONFIG_BEEP_SE

/** PROP_BATTERY_POWER holds Canon's CCAPI battery levels, not 0/1/2 bars:
 * 0 low, 1 half, 2 full, 3 none, 4 high, 5 quarter, 6 error, 7 invalid,
 * 8..10 charging (names: CCAPI enum table at 0xE1C914AC; icon order from
 * the GUI mapping at 0xE0A616F6). src/lens.c, batt_update. */
#define CONFIG_BATTERY_POWER_CCAPI_LEVELS

/** Battery % (src/battery.c): PROP_BATTERY_REPORT 0x8003001D, 96 bytes,
 * count at +0, then 23-byte records; +4 remaining %, +5 performance, as
 * battery.c reads them (MPU keys 5 / 4 / 6, 0xE01F9218). Canon sends it
 * only on request, so battery.c asks for it every 10 s, with Canon's own
 * request (see property_whitelist.h). */
#define CONFIG_BATTERY_INFO

/** After a shooting mode change (photo <-> movie, mode dial), Canon shows
 * its info for 2..3 s even on the clean INFO screen (seen on camera):
 * no ML overlays meanwhile (src/zebra.c, get_global_draw). */
#define CONFIG_LV_INFO_AFTER_MODE_CHANGE_MS 3000

/** force_liveview() does nothing (src/movtweaks.c). It would call
 * SetGUIRequestMode(0) and fake BGMT_LV, which is a dummy on R6 (gui.h,
 * "MILC, always LV"); andrewpoison's port avoided SetGUIRequestMode.
 * Its only caller in this build is motion detect, which calls it when lv
 * is 0 (e.g. display off with LV stopped); it then simply waits for LV. */
#define CONFIG_NO_FORCE_LIVEVIEW

/** ML's LV image (get_yuv422_vram) is Canon's FaceYuv buffer, see
 * faceyuv.c: UYVY with signed chroma, 640x426 in photo mode (ML's whole
 * 720x480 area), 640x360 in movie mode (the 16:9 band Canon shows);
 * src/vram.c, src/imgconv.h. */
#define CONFIG_FACEYUV_LV

/** PROP_LV_AFFRAME is 0x6A8 bytes of blocks {W, H, x, y, w, h}: the AF frame on the sensor, on
 * the shown picture, and more (src/shoot.c takes the first ones). */
#define CONFIG_LV_AFFRAME_BLOCKS

/** ML's histogram takes the counts of Canon's LV histogram (lv_histogram_bins() in
 * faceyuv.c) instead of scanning the LV image: they follow Canon Log. */
#define CONFIG_LV_HISTOGRAM_BINS

/** The LCD / EVF image window is a RAM record that Canon reads at each
 * display setup (LV_DISP_WIN_* in consts.h). Display > Anamorphic rewrites
 * it, so the display resizer shows the image desqueezed (src/tweaks.c);
 * faceyuv.c maps ML's overlays to the window Canon shows. */
#define CONFIG_LV_DISPLAY_WINDOW

/** ...and af_frames.c puts Canon's AF frames and the touch on the desqueezed image. */
#define CONFIG_LV_AF_SQUEEZE

/** lv_image_rect() gives the LV image's place on the screen in BMP
 * coordinates, from Canon's image info (faceyuv.c); cropmarks.c draws the
 * frame guides in it. */
#define CONFIG_LV_IMAGE_RECT

/** Canon's display layers can be switched per output (LCD, EVF, HDMI) with a
 * requester id: DISP_Layer{On,Off}{Panel,Line} in stubs.S, DISP_LAYER_* and
 * DISP_OUTPUT_* in consts.h, lv_display_outputs() in faceyuv.c. */
#define CONFIG_DISP_LAYERS

/** The movie exposure can be read and set in sensor lines (FRAME_SHUTTER_LINES,
 * FRAME_LINE_TIME_X100, FRAME_SHUTTER_LINES_OVERRIDE in consts.h): the real shutter for
 * ML's displays, and Movie > Shutter. */
#define CONFIG_FRAME_SHUTTER_LINES

/** PTP (only used when building with CONFIG_PTP=y):
 * send_data() is asynchronous, (handle, buf, size, total, callback, cb_priv, 0).
 * Canon's GetDeviceInfo (0xE02B4780) passes callback 0xE02B4761, which stores
 * the status at priv[1] and gives the semaphore at priv[0], then waits on it. */
#define CONFIG_PTP_ASYNC_SEND

/** recv_data() takes a whole data phase in one call,
 * recv_data(handle, buf, get_data_size(), 0, 0) (SetDevicePropValueEx
 * 0xE02B7B54, SendObject 0xE02B6170). Split reads crashed the camera (ERR70). */
#define CONFIG_PTP_RECV_ONCE

/** PROP_SHUTTER / PROP_APERTURE (and their _AUTO variants, if sent) are
 * 2 bytes, signed APEX * 768 ("Code768", see src/lens.h) instead of ML's
 * raw codes; seen on camera: f/1.4 = 0x0300, 1/125 = 0x1500, 1 s = 0,
 * 4 s = 0xFA00. The lens data uses the same unit: Canon converts the
 * lens' raw apertures with (raw - 8) * 96 (0xE05702F4).
 * PROP_ISO is Code768 Sv in its low 2 bytes (4 bytes long, 0 = auto): seen on
 * camera, movie mode M, 0x2300 = ISO 10000. Photo and movie mode use the same
 * exposure properties (Canon swaps the values on the switch).
 * The R5 may well be the same; not checked. */
#define CONFIG_EXPO_CODE768

/** SW1() / SW2() call Canon's shutter switch callbacks CC_SW1_CBR /
 * CC_SW2_CBR (stubs.S) instead of writing PROP_REMOTE_SW1 / SW2:
 * CONFIG_PROP_REQUEST_CHANGE is off and prop_write_allow[] lists other properties, so the
 * property path does nothing here. The callbacks are what Canon's MPU
 * interrupt calls for the real button; andrewpoison took pictures with them
 * (227138ec7). Guards and RAM words: src/lens.c, consts.h (CC_*). */
#define CONFIG_SW12_VIA_CC

/** Cam has the DryOS RPC mechanism between cores (_request_RPC, SGI 0xC) */
#define CONFIG_RPC

/** Cam has MMU (by itself, does nothing, see CONFIG_MMU_REMAP).
 * Canon's live table at 0xDFFC0000 matches the ROM template at 0xE0000000
 * except the two TTBR0 L1 entries at +0x4800 / +0x4880 (checked on camera). */
#define CONFIG_MMU

/** Remapped 64 KiB pages for ROM patches: one reserved at boot, eight more
 * taken from Canon's AllocateMemory pool after boot (src/patch_mmu.c).
 * In use: time limit 0xE074, movie writer 0xE05F / 0xE03A / 0xE03E /
 * 0xE05E, player 0xE04E, time display 0xE060, heat timer 0xE0D9, dial hook
 * 0xE02E (mmu_patches.h, applied first, so it takes the boot page); none
 * spare.
 * The boot space comes out of DryOS user_mem, only 1.07 MB on R6
 * (0x190098 + 0x112D70, cstart 0xE0100146), which must keep 0x80010 bytes
 * (cstart 0xE0100120; init_task and boot-d678.c check it): with two pages
 * at boot 6.4 KB were left, three did not start. AllocateMemory had
 * 5.4 MB free after boot and while recording 4K (14.5 MB pool).
 * Putting the pages at the start of the AllocMem region before DryOS set
 * it up (0x12C9000) did not start either.
 * The runtime L2 tables live with the runtime pages in AllocateMemory; the
 * boot space only keeps a small struct per table (76 bytes), so room for
 * 14 tables costs about 1 KB of user_mem. Up to 32 more pages can be taken
 * on demand (mmu_reserve_pages_for_patches()) by a feature when it is
 * enabled; none at boot. Pages stay mapped once used, so they are reused
 * when the feature is enabled again, and the pool must hold every feature
 * used in one boot: opengate 15 pages (11 + its player's 0xE040 / 0xE041
 * + the AE table's 0xE104 + the AF / face canvas's 0xE05D), fps24 6 (0xE1F1
 * is in both), so 28 with the boot pages, in 13 runtime sections plus the
 * boot page's. The alli module needs no page of its own (0xE1F1, 0xE04E).
 * Open gate and 24.00p run together since 2026-12-16: with the crmraw
 * playback hook and the open gate's 4:3 words also in, 27 runtime pages
 * were taken and fps24 was refused at 30 (-5): 40 leaves room for all of
 * them, and for the bleusb module's 1 (0xE075, BLEMGR's SelectBleAction).
 * Room for a page costs 4 bytes (a pointer) until the page is taken;
 * a taken page 64 KB of AllocateMemory. */
#define CONFIG_MMU_REMAP_PAGES 1
#define CONFIG_MMU_RUNTIME_PAGES 8
#define CONFIG_MMU_RUNTIME_PAGES_MAX 40
#define CONFIG_MMU_RUNTIME_L2_TABLES 14

/** Canon's AllocateMemory is next fit: each search starts where the last one
 * ended, so small blocks that Canon replaces (LCD <-> EVF switches) spread over
 * the whole pool and its largest free region shrinks (2 MB -> 35 kB after 420
 * switches) while the total free stays the same. ML rewinds the search to the
 * lowest free block (Canon's own function, movtweak_step). */
#define CONFIG_ALLOCMEM_REWIND
/* patches applied at once: the long-clip set, heat timer, dial hook, opengate's
 * player (9) and the open gate itself (21, words of one page merged) went over 48
 * with the AE window patch, and open gate and 24.00p together use all of 64.
 * 80 is the most patch.c's menu lists (112 bytes of RAM per slot, 88 of them for
 * its menu row) */
#define CONFIG_MAX_PATCHES 80

/** PROP_VIDEO_MODE (0x80000039) is never posted on R6 (0 calls in a camera
 * test): the frame rate comes from PROP_MOVIE_CONTROL_PARAM, Canon's movie
 * size code and movie crop from it and PROP_MOVIE_CROP_MODE
 * (src/property.h, src/propvalues.c). */
#define CONFIG_PROP_MOVIE_CONTROL_PARAM

/** CONFIG_RESTORE_AFTER_FORMAT (src/debug.c):
 * - ML's files are kept in Canon's AllocateMemory pool, the only one for
 *   this on R6 (no shoot_malloc / SRM): 3.5 to 4.9 MB free, so at most
 *   2 MB, which leaves 1.5 MB. ML itself takes under 1 MB on the card.
 * - dialog_redraw() is WINSYS_DisplayDialog, which doesn't repaint a shown
 *   dialog; Canon changes and repaints the format dialog in task CtrlSrv
 *   (dialog_refresh, stubs.S), and painting from GuiMainTask is avoided on
 *   R6 (zebra.c). So the dialog text goes through CtrlSrv. */
#define CONFIG_RESTORE_AFTER_FORMAT_MAX_SIZE (2 * 1024 * 1024)

/** CONFIG_CRASH_LOG (src/debug.c): the logs go to ML/LOGS with the others, and Canon's
 * "dumpf" (a DIGIC 4/5 event proc) is not called at its Err 70 dialog: Canon's log before
 * the assert is saved from RAM instead (DM_RING_PTR, CRASHnn.BIN). */
#define CONFIG_CRASH_LOG_DIR "ML/LOGS/"
#define CONFIG_CRASH_LOG_NO_DUMPF
#define CONFIG_DIALOG_TEXT_IN_CTRLSRV

#define CONFIG_TASK_STRUCT_V2_SMP
#define CONFIG_TASK_ATTR_STRUCT_V5

/* task_create_with_stack(): tasks with a stack from the caller instead of
 * DryOS system memory, where only about 32 KiB is free in movie LV
 * (largest block 0x4008). Stubs: create_task_internal, start_task_internal,
 * dryos_task_by_id. */
#define CONFIG_TASK_CREATE_WITH_STACK

/* src/rom_values.h assumes 64 MiB ROM1 on DIGIC X, R6 has 32 MiB
 * (gang200.bin, mapped at 0xF0000000). ROM0 is 64 MiB, matching the default. */
#define ROM1_SIZE 0x2000000
