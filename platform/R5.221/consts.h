/* EOS R5 2.2.1. Every address was read in a 2.2.1 ROM dump, the place is in the comment where it is not obvious. */
#define BR_DCACHE_CLN_1     0xE0100058
#define BR_ICACHE_INV_1     0xE0100062
#define BR_DCACHE_CLN_2     0xE010008E
#define BR_ICACHE_INV_2     0xE0100098
#define BR_BR_CSTART        0xE01000AE
#define BR_BZERO32          0xE0100138
#define BR_CREATE_ITASK     0xE010019A
#define FIRMWARE_ENTRY_LEN  0x1000

/* Canon's temperature service (0xE099CA3E) reads eight sensors every 5 s. For each one:
 * read function, int16 in 1/16 degree (0x7FFF: none), padding, rounded degrees + 128 */
#define TEMPERATURE_ADDR    0x101308
#define TEMPERATURE_SIZE    (8 * 12)

/* pointer to Canon's main memory pool, used by AllocateMemory (0xE08094B4) */
#define MEMORY_POOL         0x5350

/* ---- GUI ---- */
#define CURRENT_GUI_MODE    (*(volatile int *) 0x8F40)     /* as SetGUIRequestMode compares it */
#define GUIMODE_PLAY        0x2002
#define GUIMODE_MENU        0x2003
extern int ml_gui_mode(void);                                   /* ml.c */
#define GUIMODE_ML_MENU     ml_gui_mode()
#define DISPLAY_IS_ON       (*(volatile uint32_t *) 0x10BE8)
#define GMT_FUNCTABLE       0xE0D5BCAC                          /* copied by GuiMainTask, 0xE04A7744 */
#define GMT_NFUNCS          7
#define PLAY_MODE           (gui_state == GUISTATE_PLAYMENU && CURRENT_GUI_MODE == GUIMODE_PLAY)
#define MENU_MODE           (gui_state == GUISTATE_PLAYMENU && CURRENT_GUI_MODE == GUIMODE_MENU)

/* ---- drawing ---- */
/* Canon's list of layers (XCM) is on the heap; the pointer to it has a fixed place */
#define XCM_PTR             *(volatile unsigned int *) 0x150C50
#define XIMR_CONTEXT        ((unsigned int *) (XCM_PTR + 0x10))
/* area x, y, w, h of a layer: the part that fills the screen */
#define XCM_SOURCE_AREA(xcm, layer) \
    ((volatile uint16_t *) ((uintptr_t) (xcm) + 0x1704 + (layer) * 0x24))
/* where ML's (0,0) is in Canon's layers */
#define COMPOSITOR_CANVAS_X0 152
#define COMPOSITOR_CANVAS_Y0 30
/* 1 = Canon draws at double size and needs its whole surface */
#define RENDERER_2X_FLAG    (*(volatile uint32_t *) (0x19988 + 0x30))
/* Canon is moving its screen memory (camera screen <-> viewfinder) */
#define GUILOCK_PREPARING_OSD_VRAM (*(volatile int8_t *) (0x10CE4 - 0x80 + 3))

/* ---- for Magic Lantern's normal build ---- */
/* no CARD_LED_ADDRESS: the register of the card LED is not known for certain */

#define MALLOC_STRUCT_ADDR  0x10086C        /* 0xE0382674 */
#define CANON_SHUTTER_RATING 500000

/* temperature: sensor A of Canon's table above, there is no property for it here */
extern int r5_temperature(void);                            /* ml.c */
#define EFIC_CELSIUS        r5_temperature()
#define EFIC_TEMP_HELP      "Canon's temperature sensor A. Location not known."

/* exposure calculation, only read (0xE074A498) */
#define LVAE_STRUCT         0x12970C
#define CONTROL_BV          (*(uint16_t *) (LVAE_STRUCT + 0x28))
#define CONTROL_BV_TV       (*(uint16_t *) (LVAE_STRUCT + 0x42))
#define CONTROL_BV_AV       (*(uint16_t *) (LVAE_STRUCT + 0x44))
#define CONTROL_BV_ISO      (*(uint16_t *) (LVAE_STRUCT + 0x46))
#define CONTROL_BV_ZERO     (*(uint16_t *) (LVAE_STRUCT + 0x48))
#define LVAE_DISP_GAIN      (*(uint16_t *) (LVAE_STRUCT + 0x74))

/* LvInfoToggle_Update 0xE0A69D80: which of the 9 INFO screens is on. 3 is the one without info,
 * as on the R6: its icon flags at 0x173690 + 8 * 3 + 4 are 0 (LvInfoToggle_IsImageOnly 0xE0A6A0B2) */
#define LV_OVERLAYS_MODE    MEM(0x229F4)
extern int lv_display_is_evf(void);     /* src/faceyuv.c */
/* The viewfinder has its own set (LvInfoToggle_Initialize 0xE0A698D0): 0 has only the exposure strip
 * below the image, 1 and 2 have icons in it, 3 is not used. Table read on the camera 2026-12-28. */
#define LV_OVERLAYS_MODE_CLEAN (lv_display_is_evf() ? 0 : 3)
/* The same 9 states as on the R6, where 6 is the camera screen's shooting settings on black, without image.
 * Canon asks for it on its own at 0xE0A6A070 */
#define LV_OVERLAYS_MODE_NO_IMAGE 6
/* FEATURE_INFO_ON_CANON_SCREENS: centre and top of the text. Below Canon's distance scale, which is there with
 * manual focus; the R6's 342 is on that scale. Screens seen on the camera 2026-12-28 */
#define CANON_INFO_X        330
#define CANON_INFO_Y        374

/* ---- LiveView image ---- the picture Canon's face detection works on (src/faceyuv.c). Everything here
 * is only read. Controller: init 0xE0596302 (state + 0xC = ctx of 0xB060 bytes), step 0xE05965F2 (ring),
 * records 0xE0596930, next buffer 0xE0596770; the same layout as on the R6. */
#define FY_STATE            0x18138
#define FY_RING             0x142EE0
#define FY_MEMIF_WIN        0x13A2D4                        /* 0xE091BF76 */
#define FY_CH_LIMIT         0x109DA4                        /* 0xE091C012: [channel - 1] */
#define FY_SIZE             0xAEC8                          /* setter 0xE05F7326 */
#define FY_INFO             (*(volatile uint32_t *) 0x142E70)   /* compared with the size at 0xE014C262 */
#define DISP_DEV_PTR        0x10684                         /* + 0x18 read at 0xE016CC58 */
#define DISP_VRAM_CTRL_PTR  0x106A4                         /* slots: 0xE063A3A0 */
/* 3:2 on the camera screen: 1024x682. Viewfinder: the image is 1600x1066 at the top of the 1600x1200 panel,
 * and Canon shows 540 rows of its canvas there instead of 480, from 30 rows higher. Both seen 2026-12-28. */
#define FY_AREAS            { { DISP_LCD, 1024, 682, 0 }, { DISP_EVF, 1600, 1066, -30 } }
#define FY_LCD_W            1024
#define FY_LCD_H            682
/* photo, 16:9 and 17:9 movie; from Canon's size table at FY_STATE + 0x20 */
#define FY_SIZES            { (426 << 16) | 640, (360 << 16) | 640, (338 << 16) | 640 }

#define YUV422_LV_BUFFER_1  0x0
#define YUV422_LV_BUFFER_2  0x0
#define YUV422_LV_BUFFER_3  0x0
#define YUV422_LV_BUFFER_DISPLAY_ADDR 0x0
#define YUV422_LV_PITCH     1024
#define YUV422_HD_BUFFER_DMA_ADDR 0x0

#define INFO_BTN_NAME       "INFO"
#define Q_BTN_NAME          "Q/SET"
#define MIN_MSLEEP          11
#define HALFSHUTTER_PRESSED 0
#define NUM_PICSTYLES       11
#define AUDIO_MONITORING_HEADPHONES_CONNECTED 0

/* not known or not there, with values that switch the code off */
extern int winsys_bmp_dirty_bit_neg;                        /* function_overrides.c */
#define WINSYS_BMP_DIRTY_BIT_NEG MEM(&winsys_bmp_dirty_bit_neg)
#define IMGPLAY_ZOOM_LEVEL_ADDR (&winsys_bmp_dirty_bit_neg)
#define FOCUS_CONFIRMATION  0
#define LV_BOTTOM_BAR_DISPLAYED 0
#define FASTEST_SHUTTER_SPEED_RAW 160
#define MAX_AE_EV           2
#define FLASH_MAX_EV        3
#define FLASH_MIN_EV        -10
#define COLOR_FG_NONLV      80
#define AF_BTN_HALFSHUTTER  0
#define AF_BTN_STAR         2
#define GUIMODE_WB          -1
#define GUIMODE_FOCUS_MODE  -1
#define GUIMODE_DRIVE_MODE  -1
#define GUIMODE_PICTURE_STYLE -1
#define GUIMODE_Q_UNAVI     -1
#define GUIMODE_FLASH_AE    -1
#define GUIMODE_PICQ        -1
#define div_maybe(a, b)     ((a) / (b))
#define MVR_190_STRUCT      ((void *) 0)
#define MVR_BUFFER_USAGE    1
#define MVR_FRAME_NUMBER    0
#define MVR_BYTES_WRITTEN   0
