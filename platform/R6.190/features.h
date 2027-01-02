#define FEATURE_VRAM_RGBA

// ML draws into its own XCM layer (2), above Canon's GUI (0) and Canon's
// electronic level (1), so Canon's dialogs can't erase ML's graphics when
// they repaint (issue #9). Its memory is the spare half of Canon's layer 1
// surface (compositor_layer_memory() in compositor-r6.c).
#define CONFIG_COMPOSITOR_XCM
#define CONFIG_COMPOSITOR_XCM_V2
#define CONFIG_COMPOSITOR_DEDICATED_LAYER
#define CONFIG_COMPOSITOR_LAYER_MEMORY

// ML's XimrExe runs in Canon's GUI task (CtrlSrv) and waits while Canon's
// refresh is off; from ML's own task it froze the GUI during LCD <-> EVF
// switches in photo mode (src/bmp.c).
#define CONFIG_XIMR_IN_CTRLSRV

// Subset of R5.152 features, only read-only diagnostics.
// Left out: FEATURE_DONT_CLICK_ME (calls "dumpf"),
// FEATURE_SHOW_FREE_MEMORY (allocates shoot memory).
#define FEATURE_SHOW_SHUTTER_COUNT
#define FEATURE_SHOW_GUI_EVENTS

// "Internal Temp": read-only prop handler, see EFIC_CELSIUS in consts.h
#define FEATURE_SHOW_CMOS_TEMPERATURE
// Submenu with all of Canon's temperature sensors (PROP_TEMP_* ids)
#define FEATURE_SHOW_TEMP_SENSORS
// Movie > Heat timer: scales the seconds of Canon's time-based heat
// table (HEAT_TABLE_* in consts.h) with patch_mmu. Sensor thresholds
// are not touched.
#define FEATURE_MOVIE_HEAT_TIMER

// CONFIG_TSKMON is on by default
#define FEATURE_SHOW_TASKS
#define FEATURE_SHOW_CPU_USAGE

// Display > Advanced settings > Color scheme, on ML's RGBA palette
// (ML's own graphics only; Canon's are not changed)
#define FEATURE_COLOR_SCHEME

// Display > Red display: LCD / EVF output colour matrix in red, see
// DISP_MATRIX_ADDR in consts.h. Opt-in (OFF by default), saved.
#define FEATURE_DISPLAY_RED_MATRIX

// Enable remapping ROM pages to RAM (patch_mmu), as on M50 / 850D.
// No patches yet: include/platform/mmu_patches.h is empty.
#define CONFIG_SGI_HANDLERS
#define CONFIG_MMU_REMAP

// Movie menu: MOV/MP4 time limit (hooks MVR_TIME_LIMIT_FUNC at runtime),
// up to MVR_TIME_LIMIT_MAX_SEC (MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC at 50p /
// 59.94p); above Canon's 29:59 the movie writer and the player are
// patched too (MVR_WRITER_PATCHES, MVR_PLAYBACK_PATCHES). The limit is not changed while
// RECORDING (from PROP_SHOOTING_TYPE, see internals.h); the ML menu does
// not open while recording anyway.
#define FEATURE_OVERRIDE_MOVIE_30_MIN_LIMIT

// Movie Tweaks > Movie Restart: at the time limit, the next clip starts as
// soon as the file is closed (MVR_TIME_LIMIT_STOP_CALLER in consts.h). Not
// after the REC key, a full card or an error. Opt-in, saved.
#define FEATURE_MOVIE_RESTART

// Movie > REC in photo mode: REC switches the camera to movie as the mode dial does
// (MODE_SWITCH_* in consts.h), records with the movie settings and goes back to photo
// when the clip is closed (issue #20). Opt-in, saved.
#define FEATURE_REC_FROM_PHOTO

// Movie > Shutter: the exposure set as an angle of the frame (cinema style) or as a speed
// between Canon's, exact to one sensor line, kept when the frame rate changes; movie M only
// (CONFIG_FRAME_SHUTTER_LINES in internals.h). Opt-in, saved.
#define FEATURE_SHUTTER_ANGLE

// Shoot > Fine shutter: the same for photos in M, with the bands shown in the LiveView
// (src/photo_shutter.c, PHOTO_* and FRAME_GAIN_OVERRIDE in consts.h). Opt-in, saved.
#define FEATURE_PHOTO_FINE_SHUTTER

// Movie menu: REC to the card also with Canon's HDMI display "camera +
// external monitor" (HDMI_DUAL_REC_PATCHES in consts.h). Opt-in, saved.
#define FEATURE_HDMI_DUAL_REC

// ML's LV overlays, with Canon's FaceYuv as the LV image (CONFIG_FACEYUV_LV).
// They draw only while get_global_draw() allows it: in LV, in Canon's
// LV_OVERLAYS_MODE 3 (the clean INFO screen, in photo and movie mode on
// R6). The ones that read the image also need a FaceYuv frame: photo or
// movie mode (also while recording), LCD or EVF alone, not HDMI (faceyuv.c).
// Only what the R6 lacks; zebras and focus peaking are Canon's own on R6.
// Canon's histogram is hidden while recording: ML's shows then too.
#define FEATURE_GLOBAL_DRAW
#define FEATURE_SPOTMETER
#define FEATURE_FALSE_COLOR
#define FEATURE_WAVEFORM
#define FEATURE_HISTOGRAM
// reads the same FaceYuv image; signed chroma, as vectorscope.c expects
#define FEATURE_VECTORSCOPE
// Prefs > RATE button: an overlay or Face-only AF on / off in LiveView, also
// while recording (Canon's LiveView does nothing with RATE). OFF by default.
#define FEATURE_RATE_BUTTON
// Overlay > Cropmarks: bitmaps from ML/CROPMKS over the 3:2 LV area, as
// on R / M50; the movie frame is the 16:9 band (os.off_169). The default
// movie bars stay off the screen here: the movie LV image is already only
// the recorded 16:9 frame (cropmarks.c). PLAY mode cropmarks need
// IMGPLAY_ZOOM_LEVEL_ADDR, still unknown on R6 (consts.h).
#define FEATURE_CROPMARKS

// Movie > Movie Tweaks > REC/STBY notify: among others, a red frame around the LV
// image while recording (cropmarks.c), on Canon's clean INFO screen. OFF by default.
#define FEATURE_REC_NOTIFY

// Movie > Movie Tweaks > Tally light: the AF-assist lamp on the front, steady while
// recording and / or blinking as a warning (card, battery). OFF by default. It uses
// front_lamp_set (function_overrides.c) and CARD_REC_TIME_LEFT (consts.h).
#define FEATURE_TALLY_LIGHT

// Display > Anamorphic: Canon's display resizer desqueezes the LV image
// (CONFIG_LV_DISPLAY_WINDOW in internals.h); ML's overlays follow it.
#define FEATURE_ANAMORPHIC_PREVIEW
// Display > Anamorphic > Playback: the same squeeze for photos and movies
// in Canon's playback (PLAY_DISP_ASPECT_FUNC in consts.h)
#define FEATURE_ANAMORPHIC_PLAYBACK

// Display > Info screen with HDMI: with Canon's HDMI display "camera + external
// monitor", the camera screen shows large shooting info on black and HDMI the
// clean image (Canon's per-output display layers, CONFIG_DISP_LAYERS). Opt-in.
#define FEATURE_HDMI_INFO_SCREEN

// Display > Info on Canon screens: temperature, focal length and battery % on Canon's INFO
// screens with icons too (CANON_INFO_X / _Y in consts.h). OFF by default.
#define FEATURE_INFO_ON_CANON_SCREENS

// Display > Vertical info: with the camera held vertically ML's info turns, on the camera
// screen and, in movie mode, in the viewfinder (Canon turns its own only there, in photo
// mode). OFF by default.
#define FEATURE_VERTICAL_INFO

// Shoot > Motion Detect (not native on R6). Reads the FaceYuv image, so it
// only detects in LV with the LCD or the EVF alone; takes pictures
// with lens_take_picture(), i.e. SW1 / SW2 through Canon's shutter switch
// callbacks (CONFIG_SW12_VIA_CC). Interval and bulb timers are Canon's own
// on R6, so FEATURE_INTERVALOMETER / FEATURE_BULB_TIMER stay off.
#define FEATURE_MOTION_DETECT

// Focus > Face-only AF (not native on R6): Movie Servo AF holds focus while
// Canon's face detection finds nobody, instead of moving to the background.
// Pauses it as Canon's "Pause Movie Servo AF" button does
// (PROP_TVAF_CONTINUOUS_STATE, in prop_write_allow[]); FACE_AF_* in consts.h.
#define FEATURE_FACE_ONLY_AF

// Debug > Screenshot, as on R / RP / M50 / 850D: ML's graphics, plus the
// LV image where ML has one (FaceYuv, LCD or EVF). Canon's own graphics
// are in a layer ML does not read, so they are not in the file.
#define FEATURE_SCREENSHOT

// Audio > Beep, test tones (src/beep.c, CONFIG_BEEP_SE in internals.h)
#define FEATURE_BEEP

// Canon menu > Format card keeps ML ("Format card, keep ML [INFO]"), as on
// EOS R: ML's files are kept in RAM while the format dialog is open, written
// back after the format, then the boot flags and a restart (src/debug.c).
// Only for the card ML runs from. R6 values in consts.h / internals.h.
#define CONFIG_RESTORE_AFTER_FORMAT

// Prefs > Image review settings > Erase on both cards: a clip erased in
// Canon's playback (single image erase) is also erased from the other
// card, if the same file is there (Rec. to multiple). Canon's FileMgr does
// the erase, so its catalog stays right. R6 values in consts.h.
#define FEATURE_ERASE_BOTH_CARDS

// Debug > Debug logs: ML and the modules log to ML/LOGS/DEBUG.LOG (src/debug.c,
// through ML's disk log, src/log.c, in append mode)
#define FEATURE_DISK_LOG
#define FEATURE_DEBUG_LOGS

// ML's crash log: Canon's asserts (Err 70) to ML/LOGS/CRASHnn.LOG, with
// Canon's own log before it in CRASHnn.BIN (DM_RING_PTR, consts.h). Canon's
// "dumpf" is not used on R6 (CONFIG_CRASH_LOG_NO_DUMPF, internals.h).
#define CONFIG_CRASH_LOG

// ...and a GUI that stops answering (LiveView runs, buttons do nothing, no assert):
// ML/LOGS/FREEZEnn.LOG with every task's state and stack, FREEZEnn.BIN (src/debug.c)
#define CONFIG_FREEZE_LOG

#undef CONFIG_PROP_REQUEST_CHANGE
#undef CONFIG_AUTOBACKUP_ROM
