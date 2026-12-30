/* ML draws into its own layer above Canon's two, as on the R6 (src/bmp.c, src/compositor.c);
 * its memory is a part of Canon's second surface that Canon does not use (ml.c) */
#define FEATURE_VRAM_RGBA
#define CONFIG_COMPOSITOR_XCM
#define CONFIG_COMPOSITOR_XCM_V2
#define CONFIG_COMPOSITOR_DEDICATED_LAYER
#define CONFIG_COMPOSITOR_LAYER_MEMORY
#define CONFIG_XIMR_IN_CTRLSRV

/* LiveView overlays that Canon lacks, on Canon's INFO screen without icons */
#define FEATURE_GLOBAL_DRAW
#define FEATURE_CROPMARKS
#define FEATURE_SPOTMETER
#define FEATURE_FALSE_COLOR
#define FEATURE_WAVEFORM
#define FEATURE_VECTORSCOPE

/* Movie > Movie Tweaks > REC/STBY notify: among others a red frame around the image while recording.
 * Display > Info on Canon screens: temperature and focal length on Canon's INFO screens with icons.
 * Both only draw in ML's own layer, and are OFF by default. */
#define FEATURE_REC_NOTIFY
#define FEATURE_INFO_ON_CANON_SCREENS

/* Debug > Debug logs: ML/LOGS/DEBUG.LOG on the card. OFF by default */
#define FEATURE_DISK_LOG
#define FEATURE_DEBUG_LOGS

/* Debug > Screenshot: ML's graphics and the LiveView image as a file; Lua needs the function */
#define FEATURE_SCREENSHOT

/* status, read only. Not here: the processor load (needs the hook in Canon's scheduler) and the battery level
 * in percent (needs a property request) */
#define FEATURE_SHOW_SHUTTER_COUNT
#define FEATURE_SHOW_TASKS
#define CONFIG_TASK_LIST_PAGES 3    /* about 145 tasks of Canon, 70 on a page */

#define FEATURE_COLOR_SCHEME
#define FEATURE_SHOW_GUI_EVENTS

#undef CONFIG_PROP_REQUEST_CHANGE   /* never write camera settings */
#undef CONFIG_CRASH_LOG             /* would replace Canon's assert handler */
#undef CONFIG_AUTOBACKUP_ROM
#undef CONFIG_TSKMON                /* needs the hook in Canon's scheduler */
