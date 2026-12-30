/* EOS R5 2.2.1. The reasons for most of these: platform/R6.190/internals.h */
#define CONFIG_DIGIC_X
#define CONFIG_FULLFRAME
#define CONFIG_NO_BFNT
#define CONFIG_MEMORY_SRM_NOT_WORKING
#define CONFIG_MEMORY_SHOOT_MALLOC_NOT_WORKING
#define CONFIG_MALLOC_STRUCT_V2
#define CONFIG_TASK_STRUCT_V2_SMP
#define CONFIG_TASK_ATTR_STRUCT_V5
#define CONFIG_TASK_CREATE_WITH_STACK
#define CONFIG_LIVEVIEW
#define CONFIG_NO_DEDICATED_MOVIE_MODE
#define CONFIG_NO_FORCE_LIVEVIEW

/* A task of our own starts Magic Lantern once Canon's screen is up and the card is there (start.c, ml.c).
 * No hook in Canon's scheduler: buttons come through GuiMainTask's own table instead (ml.c). */
#define CONFIG_ML_START_LATER

/* Exposure properties and lens apertures are 768 per stop, as on the R6: ISO 800 was 0x1800
 * here on 2026-12-28 (src/lens.h) */
#define CONFIG_EXPO_CODE768
#define CONFIG_RECORDING_FROM_SHOOTING_TYPE
#define CONFIG_LV_INFO_AFTER_MODE_CHANGE_MS 3000
/* Canon's "REC" is at the top right, in ML's LiveView bar: that corner stays empty in movie mode */
#define CONFIG_REC_INDICATOR_IN_TOP_BAR

/* ML's LiveView image is the one of Canon's face detection: src/faceyuv.c, FY_... in consts.h */
#define CONFIG_FACEYUV_LV
#define CONFIG_LV_IMAGE_RECT
/* the small waveform does not go behind ML's bottom bar (src/zebra.c) */
#define CONFIG_SMALL_WAVEFORM_ABOVE_BAR
