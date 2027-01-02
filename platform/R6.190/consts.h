/*
 *  EOS R6 1.9.0 consts
 *
 *  Addresses found in the 1.9.0 ROM. Values marked "R5, unverified"
 *  are copied from R5.152 and not yet confirmed on R6.
 */

// Device::LEDDef.c: LED 0 is port 0xC2 (0xE01F7818); the GPIO writer 0xE0891AE4
// uses (port & ~3) + 0xD2239000. On / off values from 0xE01F7546 / 0xE01F75E6.
#define CARD_LED_ADDRESS            0xD22390C0
#define LEDON                       0x24D0002
#define LEDOFF                      0x24C0003

// Identical positions to R6.150 and R5.152; verified in 1.9.0.
#define BR_DCACHE_CLN_1     0xE0100058   /* first call to dcache_clean, before cstart */
#define BR_ICACHE_INV_1     0xE0100062   /* first call to icache_invalidate, before cstart */
#define BR_DCACHE_CLN_2     0xE010008E   /* second call to dcache_clean, before cstart */
#define BR_ICACHE_INV_2     0xE0100098   /* second call to icache_invalidate, before cstart */
#define BR_BR_CSTART        0xE01000AE   // indirect branch to cstart (ldr r0,=0xE0100023; bx r0);
                                         // the first branch is absolute to original, we must patch
#define BR_BZERO32          0xE0100138   /* called from cstart */
#define BR_CREATE_ITASK     0xE010019A   /* called from cstart */

// firmware_entry and cstart are contiguous: 0xE0100000 - 0xE010020F including
// the per-CPU init 0xE01001D0 and literal pools. No CSTART_LEN needed.
#define FIRMWARE_ENTRY_LEN 0x800

/* "Malloc Information", get_malloc_info 0xE037C234 */
#define MALLOC_STRUCT_ADDR 0xFCF48

/* DryOS assert 0xE08D7714 reads the handler from 0x4000, setter 0xE08D7756 */
#define DRYOS_ASSERT_HANDLER        0x4000

/* DryosDebugMsg RAM rings: S = *0x52A8, "KUWA" ring handles at S+0x10/0x14/0x18 (read
 * by the opengate and fps24 modules since 2026-11; src/debug.c dm_ring_dump) */
#define DM_RING_PTR                 0x52A8

/* camera state for ML's logs (src/debug.c, log_state), read only; the same addresses as in the
 * crmraw and opengate modules */
#define LV_FRAME_DIVIDER            (*(volatile uint8_t *)0x11E28)  /* 1 full LV rate, 2 half, 4 quarter */
#define LV_LOW_RES_SETTING          (*(volatile uint8_t *)0x132A60) /* Canon's Standby: Low res. */
#define DISPLAY_DEVICE_PTR          (*(volatile uint32_t *)0xEA40)  /* +0x18: outputs, 1 LCD, 0x10 EVF */

/* For CONFIG_SGI_HANDLERS (not enabled yet). The IRQ dispatcher (0xE022E0CE)
 * calls entry [GIC id] of the table that 0x4008 points to; entries are
 * {func, arg}, an empty one gives "Illegal GIC inter...". Same as 850D.
 * 0x4008 is initialised data (0x000FBA34, copied by firmware_entry from ROM
 * 0xE1FBE8B0 to 0x4000), so it is valid before ML runs. At boot Canon
 * registers SGI 0xA, 0xB, 0xC (RPC) and 0xD (0xE0142554, 0xE01426C0,
 * 0xDFFC7BEE, 0xDFFC7E02); slots 0-9, which ML searches, are not checked on
 * the camera yet. */
#define DRYOS_SGI_HANDLERS_PTR      0x4008

/* For CONFIG_MMU (not enabled yet): Canon's MMU table template in ROM,
 * 0x4900 bytes in the layout src/mmu_utils.c expects. The bootloader
 * (0xE000D728 / 0xE000D75C) copies it from 0xE0000000 to 0xDFFC0000 and
 * fixes the TTBR0 L1 entries at +0x4800 / +0x4880; the live table read on
 * the camera differs from the template only there. We copy the template,
 * like M50 / 850D, not the live table: it is what Canon copies too, and it
 * cannot change under us (Canon's flash code temporarily unmaps ROM in the
 * live table, and patch_mmu.c reads memory flags from this table every
 * time a patch is applied). */
#define CANON_ORIG_MMU_TABLE_ADDR   0xE0000000

// GetGUIMode 0xE079A692: ldr r0,=0x8D00; ldr r0,[r0,#0x70]
#define CURRENT_GUI_MODE            (*(int*)0x8D70)

/**
 * New GUI mode numbering scheme, like R5 (IDLEHandler 0xE0BD3880:
 * START_PLAY_MODE -> SetGUIMode(0x2002), START_MENU_MODE -> SetGUIMode(0x2003))
 */
#define GUIMODE_PLAY 0x2002
#define GUIMODE_MENU 0x2003
// The ML menu opens over Canon's MENU, also from LV, as on RP.160.
// The R5 value for LV, 0xC048, is Canon's Q screen on R6 (name table
// 0xE1C585BC, low byte 0x48 = START_UNAVI_MODE; movw + SetGUIRequestMode
// at 0xE07543B4, compared in the PRESS_UNAVI handler 0xE0790296).
// While recording, Canon does not switch to its MENU (seen on camera:
// the GUI mode stayed 0 and the ML menu closed after ~0.5 s), so, as on
// 5D3 / 50D / 60D..., ML asks for no Canon dialog then and draws its
// menu over LiveView. The same during a RAW video take (module crmraw),
// which Canon does not count as recording: its MENU stops LiveView, and
// that broke the take.
extern int raw_take_running(void);      /* function_overrides.c */
#define GUIMODE_ML_MENU (RECORDING || raw_take_running() ? 0 : GUIMODE_MENU)

#define CANON_SHUTTER_RATING 300000 // Canon's official rating for R6

// PROP_EFIC_TEMP is TempSvc sensor "A" on R6 (see property.h). TempSvc
// (0xE099B132) publishes ((t16 + 8) >> 4) + 128, t16 in 1/16 deg C.
#define EFIC_CELSIUS ((int)efic_temp - 128)
#define EFIC_TEMP_HELP "Canon's temperature sensor A (I2C). Location not known."

// Movie heat timer (FEATURE_MOVIE_HEAT_TIMER, src/heat_timer.c).
// Canon's time-based heat model (0xE04E902A, once per second) keeps a
// budget from 0 to 0xFFFF and drains it by 0xFFFF / seconds (integer
// division) per second. The seconds come from this ROM table, read in
// place (literal pools 0xE04E8DC8, 0xE04E9378, 0xE04E9794; no RAM copy).
// Each row (0x2C bytes) starts with a 5-byte mode key (state, size
// class, frame rate class) matched by 0xE04E8CE6. Two 8-byte parts
// follow: standby (+0x08) and recording (+0x10, used while
// PROP_SHOOTING_TYPE is 4). Each part has the seconds (32 bit), then a
// "stop when empty" byte and, at +2, a "drain" byte. Only the seconds
// are patched. Keys, flags and the sensor thresholds stay untouched.
#define HEAT_TABLE_ADDR         0xE0D9CEA4
#define HEAT_TABLE_ROWS         24
#define HEAT_TABLE_ROW_SIZE     0x2C
#define HEAT_TABLE_STANDBY      0x08
#define HEAT_TABLE_RECORDING    0x10

// Canon's seconds per row, {standby, recording}, checked before patching.
// Rows 2 and 3 (keys 13 04 0A / 13 04 09) are most likely 4K 50/60p and
// 4K <= 30p: they match Canon's published 30 / 40 min limits. Row 1
// (key 16) is used while PROP_GUI_STATE is not 0, 6, 9 or 10 (0xE04E83D4),
// e.g. in a menu.
#define HEAT_TABLE_SECONDS { \
    {  4500,  4500 }, { 33000, 33000 }, {  1800,  1798 }, {  3600,  2400 }, \
    {  4800,  3000 }, {  3900,  2700 }, {  7500,  7500 }, {  2700,  2100 }, \
    {  3900,  3300 }, {  2700,  2100 }, {  3900,  3300 }, {  4500,  1798 }, \
    {  3600,  2400 }, {  9600,  3000 }, {  7500,  2700 }, {  7500,  7500 }, \
    {  4200,  2100 }, {  3900,  3300 }, {  4200,  2100 }, {  3900,  3300 }, \
    {  3900,  2700 }, {  2700,  2100 }, { 12000, 12000 }, { 23100, 23100 }, \
}

// Largest patched value. 0xE04E95D6 and 0xE04E965C compute the remaining
// time as budget * seconds / 0xFFFF in 32 bits, which stays below 2^31
// up to 0x7FFF s. The drain per second is then at least 2, never 0.
// Rows already above it (33000 s) are left as they are.
#define HEAT_TABLE_SECONDS_MAX  0x7FFF

// The budget the timer counts down, for "Reset heat timer". Canon's own debug
// command 0xE04E9458 sets it the same way, with a plain store. The sensor
// thresholds (+0x50..+0x82 of the model) are not touched. When the budget is
// empty in a mode that must stop, 0xE04E902A latches a stop (+0x118 = 1,
// +0x8C = 3): Canon shows its overheat warning over any menu and switches the
// camera off about 6 s later, so there is nothing to reset in that state.
#define HEAT_MODEL_PTR          (0x6EE4 + 0x10)
#define HEAT_MODEL_BUDGET       0x9C
#define HEAT_MODEL_BUDGET_FULL  0xFFFF

// Canon's error history (flash, read in RAM at *(0x45B4 + 0x6C)) keeps this word in
// each new record at +4 (E010AA3A: ldr r0,[0x45B4+0x74]; str r0,[rec+4]). Canon
// copies a lens word there on lens events (E010ACA2). ML's assert handler writes
// the assert's file hash and line into it before Canon's handler records the
// assert (id 101) and restarts, so an assert can be named after the restart even
// when ML's crash log was not written (src/init.c).
#define CANON_ERRHIST_WORD      (0x45B4 + 0x74)
// SystemIF::MapCpuBuffer.c's assert returns here (map function E07B9226, line 205 =
// size 0 or bad mode / flags). For it, the word gets the map function's caller
// instead: 0x80000000 | (caller - 0xE0000000), found above MapCpuBuffer's
// {r4-r8, lr} on the stack (12-24: long 25p IPB takes with gyro data).
#define CANON_MAPCPUBUF_ASSERT_LR 0xE07B92A7
// Canon's eFAT file system code, to name its caller on that assert (flag 0x40000000)
#define CANON_EFAT_CODE_START   0xE01E0000
#define CANON_EFAT_CODE_END     0xE0240000

// DispOperator_PropertyMasterSetDisplayTurnOffOn 0xE0751460 caches the requested
// state here (1 = on). Not yet confirmed on the camera.
#define DISPLAY_IS_ON               (*(int *)0xEF48)

/*
 * Output colour matrix of the LCD (n = 0) and EVF (n = 1), for
 * FEATURE_DISPLAY_RED_MATRIX. Addresses, standard values and the red
 * values were found and tested on this camera by andrewpoison (8e669dc27,
 * "astro red Full"); the rest is from the 1.9.0 ROM.
 *
 * Six words, a 3x3 matrix YCbCr -> G, B, R in s.12 fixed point (15-bit
 * two's complement), two coefficients per word, written by Canon in
 * 0xE0214338 (low half first):
 *   +0x48 = G.Y | G.Cb << 16   +0x4C = G.Cr
 *   +0x50 = B.Y | B.Cb << 16   +0x54 = B.Cr
 *   +0x58 = R.Y | R.Cb << 16   +0x5C = R.Cr
 * The standard set is BT.601 (1.0, -0.344, -0.714 / 1.0, 1.772, 0 /
 * 1.0, 0, 1.402); it is the only matrix in the ROM's display parameter
 * blocks (0xE0FC9E20, 0xE1C8871C and three more).
 */
#define DISP_MATRIX_ADDR(n)     (0xD282B048 + 0x10000 * (n))
#define DISP_MATRIX_STD         { 0x7A7E1000, 0x00007493, 0x1C5A1000, 0x00000000, 0x00001000, 0x0000166F }
#define DISP_MATRIX_ONE         0x1000      /* 1.0 */
#define DISP_MATRIX_CPU         0           /* Canon's display tasks run on CPU0 (andrewpoison, 8e669dc27) */

/* Output status word, readable at any time (8e669dc27). Canon writes the
 * matrix only if (status & 0x30) (0xE06B2EA4); 0x37 = clock and output on,
 * as read while the output shows an image (8e669dc27). */
#define DISP_OUT_STATUS(n)      (0xD2823000 + 0x10000 * (n))
#define DISP_OUT_RUNNING        0x37

/* Canon's matrix setter 0xE01B8882 (IRQs off, as cli()) writes the six words
 * and then calls 0xE020902C, which returns without the latch write to
 * 0xD282302C only when [DISP_UPDATE_MODE(n)] != 1 and the state of the
 * output's channel (0xE0209DCA) is 2. In that state Canon's own matrix
 * update is a plain store, as ours; andrewpoison wrote only there. */
#define DISP_UPDATE_MODE(n)     (0x1615C8 + 4 * (n))
#define DISP_OUT_CHANNEL(n)     (0x2F76C + 4 * (n))
#define DISP_CHANNEL_STATE(ch)  (0x1E1B4 + 4 * ((ch) != 0))
#define DISP_CHANNEL_RUNNING    2

#define GMT_FUNCTABLE               0xE0CD1B00           // from gui_main_task 0xE04DE3F8 (memcpy 0x1C)
#define GMT_NFUNCS                  0x7                  // size of table above

// eventprocs lvae_set* from 0xE072A842 on; all field offsets identical to R5
#define LVAE_STRUCT                 0x120334
#define CONTROL_BV      (*(uint16_t*)(LVAE_STRUCT+0x28)) // via "lvae_setcontrolbv"
#define CONTROL_BV_TV   (*(uint16_t*)(LVAE_STRUCT+0x42)) // via "lvae_setcontrolaeparam"
#define CONTROL_BV_AV   (*(uint16_t*)(LVAE_STRUCT+0x44)) // via "lvae_setcontrolaeparam"
#define CONTROL_BV_ISO  (*(uint16_t*)(LVAE_STRUCT+0x46)) // via "lvae_setcontrolaeparam"
#define CONTROL_BV_ZERO (*(uint16_t*)(LVAE_STRUCT+0x48)) // via "lvae_setcontrolaccumh"
#define LVAE_DISP_GAIN  (*(uint16_t*)(LVAE_STRUCT+0x74)) // via "lvae_setdispgain"
#define LVAE_MOV_M_CTRL (*(uint8_t* )(LVAE_STRUCT+0x24)) // via "lvae_setmoviemanualcontrol"

/*
 * LvInfoToggle_Update 0xE08C1B90 ("LvInfoToggle_Update ToggleIndex:%d -> %d").
 * R6 has 9 states (0..8) and no "TURNOFF" string. Seen on camera: on the
 * LCD 3 is the clean INFO screen, as on R5; the EVF has its own INFO cycle
 * here, 0 nothing over the image (exposure in the strip below it),
 * 1 minimal info, 2 full info. 6: the LCD's shooting settings on black, no image.
 */
#define LV_OVERLAYS_MODE MEM(0x20F70)
extern int lv_display_is_evf(void);     /* faceyuv.c: the EVF alone is on */
#define LV_OVERLAYS_MODE_CLEAN (lv_display_is_evf() ? 0 : 3)
#define LV_OVERLAYS_MODE_NO_IMAGE 6
/* one item of Canon's info over the LiveView, 1 while it is shown: on the INFO screens with icons, and for
 * a while on the clean one too (half press, a turned dial, a mode change, the end of a clip). Seen on
 * camera in photo and movie mode. Not for the EVF: its first INFO screen always has Canon's strip */
#define CANON_LV_INFO_SHOWN (MEM(0x20BEC) && !lv_display_is_evf())
/* FEATURE_INFO_ON_CANON_SCREENS: one place (centre, top) for all modes, free on every INFO screen:
 * photo and movie, LCD and EVF, also with the histogram and the level (seen on camera). Between
 * aperture and ISO there is room only in movie mode M without auto ISO */
#define CANON_INFO_X 330
#define CANON_INFO_Y 342
/* the battery %, next to Canon's battery icon: on its right on the LCD in movie mode, under it in photo
 * mode (the IS icon is on its right), over it in the EVF (it is in the bottom right corner) */
#define CANON_BATT_X    (lv_display_is_evf() ? 693 : is_movie_mode() ? 300 : 388)
#define CANON_BATT_Y    (lv_display_is_evf() ? 452 : is_movie_mode() ? 18 : 46)
#define CANON_BATT_FONT (!lv_display_is_evf() && is_movie_mode() ? FONT_MED_LARGE : FONT_MED)

/* In the EVF's clean screen Canon draws the movie REC timer in the bottom
 * right corner of the image (EVF rows 817..860 of 960, ML y ~430..453),
 * over ML's bottom bar (ML y 416..447). Canon repaints the timer every
 * second and erases ML's pixels under it (battery, "100%"), which come back
 * only at ML's next bar redraw: they blink (issue #9). In the EVF the
 * bottom bar of the 3:2 layout goes up by this much (src/lens.c). */
#define EVF_BOTTOMBAR_LIFT 26
#define EVF_DISPLAY_ACTIVE lv_display_is_evf()

/* Canon's REC label (top right) and, in the EVF, its REC time (bottom right) on the image,
 * in ML coordinates, measured on Canon's final output: { EVF, x1, y1, x2, y2 }. The red REC
 * frame leaves them free (src/cropmarks.c). */
#define REC_FRAME_GAPS { \
    { 0, 622,   8, 708,  32 }, \
    { 1, 634, -22, 712,   2 }, \
    { 1, 604, 428, 682, 454 }, \
}

/* How the camera is held, from the GUI's copy of PROP_CAMERA_POSTURE (0x8003009D; photo, movie
 * and while recording, checked on camera): 0 level, 1 / 2 vertical (1: the screen's left side is
 * up, as Canon turns the viewfinder's info, E078E0F2), 3 not known, 4 upside down.
 * CAMERA_POSTURE_TURN: 0, 1, 2, or -1 not known */
#define CAMERA_POSTURE (MEM(0x16954) ? MEM(MEM(0x16954) + 0x1C08) : 0)
#define CAMERA_POSTURE_TURN ({ \
    uint32_t posture_ = CAMERA_POSTURE; \
    posture_ == 3 ? -1 : posture_ > 2 ? 0 : (int) posture_; \
})

/* Canon's focus distance scale (Shooting info. disp. > Focus distance disp,
 * issue #9): dialog DlgLiveViewShootDistanceBar, state at 0x21130.
 * +4 dialog handle, +0x40 = 1 while shown (E0B176AA), +0xC layout table
 * for the current display and posture (E0B17146, ROM). The table is a list
 * of (item, x, y, w, h) words, relative to the dialog: entry 0 is the bar,
 * entry 2 the first distance label above it. The dialog itself sits at
 * dialog +0x2C (y; +0x28 x, +0x30/+0x34 size, set per display by
 * E0751D90): -29 in the EVF (720x540), 0 on the LCD (720x480). Canon GUI
 * row = dialog y + item y; ML y = row + os.y0 (EVF os.y0 -30, LCD 0).
 * Landscape EVF: rows 402..445, over ML's bottom bar; LCD: rows 324..367,
 * clear of it (src/lens.c). */
#define CANON_FOCUS_SCALE_SHOWN (MEM(0x21134) && MEM(0x21170) == 1)
#define CANON_FOCUS_SCALE_LAYOUT MEM(0x2113C)
#define CANON_FOCUS_SCALE_DIALOG_Y ((int) MEM(MEM(0x21134) + 0x2C))

/* Beeps (CONFIG_BEEP_SE, src/beep.c). "Speaker Volume" 1..5 scales the
 * samples. SE_BEEP_OBJ: pointer to Canon's sound-effect object, set by
 * SE_Initialize 0xE085DFB4; +0x48 PCM channel state, 3 = idle
 * (SE_PlayPWMWait 0xE085E380 polls it). */
#define ASIF_MAX_VOL 5
#define SE_BEEP_OBJ  0xE628

// AeProcessSetting 0xE0725E9A; ISOMin via " >> ISOMin:%d" (LVAE_STRUCT - 0x48, as on R5)
#define LVAE_ISO_STRUCT 0x1202EC
#define LVAE_ISO_MIN    (*(uint8_t* )LVAE_ISO_STRUCT + 0x0E ) // via string: ISOMin:%d

/*
 * DISP_VRAM pointers are over 32 bits on DIGIC X (IBus addresses), see R5.
 * LV buffers are not usable yet.
 */
#define YUV422_LV_BUFFER_1   0x0
#define YUV422_LV_BUFFER_2   0x0
#define YUV422_LV_BUFFER_3   0x0

#define YUV422_LV_BUFFER_DISPLAY_ADDR 0x0
#define YUV422_LV_PITCH               1024       // depends on display type

#define YUV422_HD_BUFFER_DMA_ADDR 0x0 // it expects this to be shamem_read(some_DMA_ADDR)

/* ML's LV image instead: Canon's FaceYuv buffer, the whole frame; its size
 * follows the LV mode (CONFIG_FACEYUV_LV, faceyuv.c) */

/* CONFIG_LV_DISPLAY_WINDOW: Canon's LCD / EVF window records, .data
 * 0x245C8 (ROM image 0xE1FDEE78), 0x30 bytes each: panel w,h; VRAM w,h;
 * area w,h (the box the resizer fills); visible w,h; visible offset x,y in
 * the area; position x,y in the VRAM. Lookup 0xE080BEC4 (key dev << 12 |
 * sub << 8 | mode << 4 | aspect) returns a pointer into it, read at each
 * display setup. Records: 0x0 LCD 3:2, 0x4 LCD movie, 0xA EVF 3:2, 0xE EVF
 * movie, 0x32 / 0x3C HDMI 1080p / 2160p 3:2 (all with area = visible).
 * Open gate shows its frame through the 3:2 records (display aspect 0, which
 * every output has; the stills 4:3 view, aspect 2, has no 2160p HDMI record:
 * the lookup then read the words after the table, seen on camera as a small
 * image in a corner of the HDMI picture).
 * 4K DCI (17:9) keeps Canon's movie windows: 0x4, 0xE, 0x36 / 0x3D HDMI 1080p / 2160p movie. */
#define LV_DISP_WIN_TABLE         0x245C8
#define LV_DISP_WIN_ROM           0xE1FDEE78
#define LV_DISP_WIN_RECORDS       { 0x0, 0x4, 0xA, 0xE }
#define LV_DISP_WIN_FRAME_RECORDS { 0x0, 0xA, 0x32, 0x3C }
#define LV_DISP_WIN_MOVIE_RECORDS { 0x4, 0xE, 0x36, 0x3D }
/* HDMI 3:2 record -> the 16:9 one of the same output */
#define LV_DISP_WIN_FILL_RECORDS  { { 0x32, 0x36 }, { 0x3C, 0x3D } }

/* FEATURE_ANAMORPHIC_PLAYBACK: the display aspect of Canon's playback
 * image box. Graphics.c (photos, movies, review) gets the box of a layout
 * and output from 0xE03FDBC6 / 0xE03FDBF2, which call
 * PLAY_DISP_ASPECT_FUNC(output, box w, box h, &aspect w, &aspect h): the
 * nearest of 3:2, 4:3, 16:9, 256:135, 1:1 (box h x 1.2 for output 9). Its
 * only callers are those two; the aspect goes only to the graphics
 * engine's SetDispAspect (0xE05BE16A, struct 0x13BA10 +4 / +8), read by
 * the photo fit (IMP CalcPlayResize 0xE04A16B4) and copied into the movie
 * player's output (MVP_SetPlayParam 0xE04ECF4A, fit 0xE04035B8). The
 * first 8 bytes do not depend on their address, so the hook runs them
 * itself and goes on in Canon's code (tweaks.c). Page 0xE03F0000. */
#define PLAY_DISP_ASPECT_FUNC       0xE03FD4F4
#define PLAY_DISP_ASPECT_FUNC_BYTES 0xF0, 0xB5, 0x09, 0x28, 0x85, 0xB0, 0x1D, 0x46 /* push {r4-r7,lr}; cmp r0,#9; sub sp,#0x14; mov r5,r3 */

/* WRONG! */
#define HALFSHUTTER_PRESSED         0

/* CONFIG_SW12_VIA_CC: Canon's shutter switch path, read only by ML.
 * "cc" is Canon's CameraConductor object; CC_SW1_CBR / CC_SW2_CBR (stubs.S)
 * write its switch bytes and post its switch events. From andrewpoison's
 * port (227138ec7, r6_interval.h), rechecked in the 1.9.0 ROM. */
#define CC_SW_CC_PTR        0x10AB8 // cc as the two callbacks read it, without a NULL check
#define CC_SW_CC_PTR_POST   0x68C4  // cc as their event post reads it ([0x68C0+4], 0xE0287C2E)
#define CC_SW_CC_PTR_WRAP   0x108D4 // cc as the switch wrapper reads it ([0x108D0+4], 0xE06D30AE)
#define CC_SW_MGR_PTR       0x1E444 // MPU switch manager ([0x1E440+4]); [mgr] = callbacks, SW1 at +0, SW2 at +4
#define CC_SW_HACK_QUEUE    0x1E43C // != 0: Canon diverts switch events into a queue (0xE0376E1E)
#define CC_SELF_RELEASE_CB  0x108A8 // != 0: Canon's own self-release macro is running ([0x108A0+8], 0xE031DCF8)
#define CC_EVENT_FLAG       0x008   // [cc+]: event flag of the post; 0 or odd = Canon asserts
#define CC_SW_EVENTS_PEND   0x018   // [cc+]: class-2 events pending (the post ORs them in)
#define CC_SW_EVENTS_WORK   0x050   // [cc+]: class-2 events being handled
#define CC_SW_EVENT_MASK    0x3C00  // SW1 on 0x400, SW1 off 0x800, SW2 on 0x1000, SW2 off 0x2000
#define CC_SW1_BYTE         0x0DF   // [cc+]: SW1 held; the SW1 callback stores its status here
#define CC_SW2_BYTE         0x0E0   // [cc+]: SW2 held; the SW2 callback stores its status here
#define CC_SW_GATE          0x2E0   // [cc+]: != 0: the switch wrapper drops switch events
// How far a release is (sw12_hold_sw2() in src/lens.c): CC state, set by
// CC_ChangeCurrentCCState 0xE07020D8, and the release sequence flag, set to 1
// by ActReleaseSequenceStart (0xE031DD14 / 0xE031DD18), cleared by ActRelSeqComp
#define CC_STATE            0x294   // [cc+]
#define CC_RELSEQ_CC        0xB54   // [cc+]: release sequence running
#define CC_RELSEQ           0x108AC // [0x108A0+0xC]: the same flag, ActRelSeq's copy
// CC states in andrewpoison's camera traces: 1 / 3 idle, 2 SW1 taken,
// 4 release accepted (SW2 off here = RELEASE_STOP), 5 SHOOT_START,
// 6 EXPOSURE_END, 12 bulb
#define CC_STATE_SHOOT_START  5
#define CC_STATE_EXPOSURE_END 6
#define CC_STATE_BULB         12

#define NUM_PICSTYLES 11 // R5, unverified

#define AUDIO_MONITORING_HEADPHONES_CONNECTED 0
#define INFO_BTN_NAME               "INFO"
#define Q_BTN_NAME                  "Q/SET"

#define MIN_MSLEEP 11
#define PLAY_MODE (gui_state == GUISTATE_PLAYMENU && CURRENT_GUI_MODE == GUIMODE_PLAY)
#define MENU_MODE (gui_state == GUISTATE_PLAYMENU && CURRENT_GUI_MODE == GUIMODE_MENU)

/* Canon's card format dialogs, for CONFIG_RESTORE_AFTER_FORMAT (src/debug.c).
 * See docs/r6/PORTING-NOTES.md. Each word is the dialog
 * pointer, 0 while the dialog is closed:
 * - Begin (the confirmation): set by StartMnCardFormatBeginApp 0xE0BAD43C,
 *   cleared by StopMnCardFormatBeginApp 0xE0BAD0FC or TERMINATE_WINSYS.
 *   The drive it formats is the u16 before it: 1 = A: (slot 1), 2 = B:
 *   (slot 2), as FIO_GetDriveName(wDriveNo - 1) and "%c:" = 'A' + StorageID.
 * - Execute (the progress): set by StartMnCardFormatexcuteApp 0xE0BDEBB8,
 *   before Begin is closed; cleared by StopMnCardFormatexcuteApp 0xE0BDE51E
 *   at progress 100, on an error or on TERMINATE_WINSYS.
 * Begin dialog items: 3 title, 4 "Format cardN", 5 "All data will be
 * lost!", 8 / 9 used / total size (template 0xA1). INFO reaches the dialog
 * as PRESS_INFO and is swallowed there; the low level format is on ERASE.
 * No FORMAT_STR_LOC: no format dialog is left while ML is restored. */
#define DIALOG_MnCardFormatBegin   (0x354CC)
#define DIALOG_MnCardFormatExecute (0x3ACF8)
#define FORMATTING_CF_CARD (*(volatile uint16_t *)0x354C8 == 1) /* formatting A: */
#define FORMAT_BTN       BGMT_INFO
#define FORMAT_BTN_NAME  "[INFO]"

/* Two SD slots, one device struct each: sd_device index of A: / B:
 * (0xE0190FC8: index = StorageID == 1 ? 0 : 1), for src/bootflags.c. */
#define SD_DEVICE_INDEX_A 1
#define SD_DEVICE_INDEX_B 0

/* WRONG: copied straight from 200d/50d via R5 */
// Definitely wrong / hacks / no testing at all:
#define IMGPLAY_ZOOM_LEVEL_ADDR (0x2CBC) //wrong

extern int winsys_bmp_dirty_bit_neg;
#define WINSYS_BMP_DIRTY_BIT_NEG MEM(&winsys_bmp_dirty_bit_neg) // faked via function_overrides.c
#define FOCUS_CONFIRMATION 0 // wrong, but safe, no focus lock

#define LV_BOTTOM_BAR_DISPLAYED 0x0 // wrong, fake bool
// this block all copied from 50D (via R5), and probably wrong, though likely safe
#define FASTEST_SHUTTER_SPEED_RAW 160
#define MAX_AE_EV 2
#define FLASH_MAX_EV 3
#define FLASH_MIN_EV -10
#define COLOR_FG_NONLV 80
#define AF_BTN_HALFSHUTTER 0
#define AF_BTN_STAR 2
// another block copied from 50D (via R5)
#define GUIMODE_WB 5
// 9 is the 50D value, unverified on R6. With BGMT_Q defined, a match would make
// Q on the shooting screen open the ML focus menu (menu.c) - off until known.
#define GUIMODE_FOCUS_MODE -1
#define GUIMODE_DRIVE_MODE 8
#define GUIMODE_PICTURE_STYLE 4
#define GUIMODE_Q_UNAVI 0x18
#define GUIMODE_FLASH_AE 0x22
#define GUIMODE_PICQ 6

// all these MVR ones are junk, don't try and record video.
// MVR_190_STRUCT is the R5 address and NOT valid on R6; movie features stay disabled.
#define MVR_190_STRUCT (*(void**)0x1ed8)
#define div_maybe(a,b) ((a)/(b))
/* Not known on R6. 1, not a made-up 70: since RECORDING works (from
 * PROP_SHOOTING_TYPE), bitrate.c pauses ML's LiveView tasks while
 * MVR_BUFFER_USAGE > buffer.warning.level (30..100), so any fake value at
 * or above the user's level would stall them during every recording.
 * Not 0: an unsigned "0 > level" is a -Wtype-limits error. */
#define MVR_BUFFER_USAGE 1
#define MVR_FRAME_NUMBER (*(int*)(220 + MVR_190_STRUCT))
#define MVR_BYTES_WRITTEN MEM((212 + MVR_190_STRUCT))

// Clip length limit, for FEATURE_OVERRIDE_MOVIE_30_MIN_LIMIT (verified,
// unlike the MVR values above). MVR_TIME_LIMIT_FUNC (0xE074ECC6, no
// arguments) returns the limit in ms: the literal 1799000 (29:59), or 449000
// (7:29) when 0xE07A99EA() == 1 (High Frame Rate). Canon has no other value,
// none for 50p / 59.94p. It is read again each second while recording: the
// DlgLiveView per-second handler (call at 0xE0BD265A) stops the clip when
// the elapsed ms equals it. The only other callers cap the remaining-time
// display at limit / 1000 s (0xE08CCF96, 0xE08CD034). No code branches into
// the function past its entry.
// movtweaks.c replaces it with its own (an 8-byte hook, function_hook_patch),
// which gives each frame rate its limit. Page 0xE0740000: one remapped page.
#define MVR_TIME_LIMIT_FUNC 0xE074ECC6
#define MVR_TIME_LIMIT_FUNC_CODE { 0x10, 0xB5, 0x5A, 0xF0, 0x8F, 0xFE, 0x01, 0x28 } /* push {r4,lr}; bl 0xE07A99EA; cmp r0,#1 */
#define MVR_IS_HIGH_FRAME_RATE() (((int (*)(void)) 0xE07A99EB)() == 1) /* Canon's own test, Thumb */
// Callers that get the real limit, by return address. These are the only
// three bl sites in the ROM, and no data pointer to the function exists:
// - 0xE0BD265E: the clip-stop check (bl at 0xE0BD265A);
// - 0xE08CD038: the remaining time, min(card, limit / 1000) (0xE08CD028),
//   for the shooting-screen time item (0xE060B6CE, shows minutes with
//   MVR_DISPLAY_PATCHES), OlcRecordTime (0xE096CAB6, clamps to 59:59 by
//   itself) and the record-start checks (0xE074D484, 0xE074D53E, 0xE08CD06C);
// - 0xE08CCF9A: the card remaining time (0xE08CCF32) in the state where
//   Canon shows the limit instead (GUI+0x4C == 1); its only live caller
//   is 0xE08CD028 above.
// Any other caller would get at most MVR_TIME_LIMIT_DISPLAY_MAX_SEC (59:59),
// which every minutes:seconds display can show.
#define MVR_TIME_LIMIT_FULL_CALLERS    { 0xE0BD265E, 0xE08CD038, 0xE08CCF9A }
#define MVR_TIME_LIMIT_DISPLAY_MAX_SEC (60 * 60 - 1)
// At the limit Canon shows "Movie recording stopped" and drops every key,
// REC included, until a real button press closes the notice. The hook ends
// the clip itself at the clip-stop check, with the function that Canon calls
// there and for the REC key: no notice, REC works as soon as the file is
// closed. Canon's recording state (read on camera, 2026-12-25): 0 idle, 2
// starting, 3 recording, 5 closing the file.
#define MVR_TIME_LIMIT_STOP_CALLER 0xE0BD265E
#define MVR_REC_STATE   MEM(0x1654C)
#define MVR_REC_TIME_MS MEM(0x8E90)     /* set just before the check */
#define MVR_END_RECORDING() (((int (*)(void)) 0xE0BD1E4D)()) /* Thumb; 0 = refused, the clip goes on */

// The mode dial, for FEATURE_REC_FROM_PHOTO (src/rec_from_photo.c). CameraConductor keeps
// the switches in a struct: a movie byte and the dial's position. The Movie position sets
// both and posts both events (read on camera, 2026-12-25); then CC changes mode by itself.
#define MODE_SWITCH_STATE   MEM(0x10A88)
#define MODE_SWITCH_READY   (MODE_SWITCH_STATE != 0)
#define MODE_SWITCH_MOVIE   (*(volatile uint8_t *)(MODE_SWITCH_STATE + 0xFD))
#define MODE_SWITCH_DIAL    (*(volatile uint8_t *)(MODE_SWITCH_STATE + 0x10D))
#define MODE_SWITCH_PHYSICAL MEM(MODE_SWITCH_STATE + 0x27C) /* where the real dial is; only read */
#define MODE_DIAL_MOVIE     0x14
#define MODE_SWITCH_EVENT_DIAL  0x38000000
#define MODE_SWITCH_EVENT_MOVIE 0x50000400
#define MODE_SWITCH_EVENT_PHOTO 0x50000800
#define MODE_SWITCH_POST(event) (((void (*)(uint32_t)) 0xE0287BB1)(event)) /* Thumb */
#define MODE_SWITCH_SEND()      (((void (*)(void)) 0xE0287B73)())          /* Thumb */

// The MP4 writer limits the clip length too. mp4wInitializeMmlibParam
// (0xE05F07CA, run at each recording start) sizes the per-file sample
// tables for 108000 entries (pool word 0xE05F0BE8; one entry per video
// frame), and MmLibCompose asserts when one is full (Err 70, 0xE03E7120).
// The tables restart only at a new file, and on exFAT the R6 does not
// split at 4 GB. On camera, with the capacity set to 1800, FHD 29.97p
// stopped with Err 70 at about 60 s.
//
// MVR_WRITER_PATCHES (applied by movtweaks.c together with the time limit,
// only when the limit is above Canon's, all or none):
// {address, Canon's value, new value, is an instruction}
// - capacity 108000 -> 216000 entries: 60:03 at 59.94p, 72:00 at 50p,
//   2:00:07 at 29.97p, 2:24:00 at 25p;
// - the table sizes in bytes that go with it: 8-byte tables x2;
//   composition offsets (ctts) 8 x capacity (Canon sized them for 2/3 of
//   the frames, the ratio measured on IPB clips; x2 would leave 0.1 % at
//   60:00, 59.94p);
// - AAC (IPB Light) gets a sample count limit of its own. Canon compares the
//   AAC sample count with the shared capacity (ldr r0,[r5,#0x24];
//   cmp sb,r0 at 0xE03E6EB8): 46.875 samples per second, so 216000 would
//   stop the clip with Err 70 at 76:48. cmp.w sb,#0x54000 instead: 344064
//   samples, 2:02:20. Its table (4 bytes per sample, pool word 0xE05F0BEC)
//   is 4 x 344064 (Canon's 345600 held only 86400 of the 108000 it
//   allowed). LPCM has no such table: its sample count is a sum;
// - the audio chunk table (stsc) 0x8000 -> 0x20000 bytes, 4096 -> 16384
//   entries (lsls r1,r2,#12 -> #14 at 0xE05F08D2). Canon does not check it
//   (its count is compared with the capacity, not with this size): AAC adds
//   about 2.1 per second (measured), so it overflowed silently from
//   32.7 min; now 2:10. LPCM adds one only when the samples per chunk
//   change;
// - the moov buffers (one per file set) 4 -> 8 MB, mov.w fp,#0x400000 at
//   0xE05F02B0. The moov builder has no capacity check; measured on camera
//   about 1176 B/s at 50p with AAC (moov 524260 B for 303 s), so a 60 min
//   moov is about 4.3 MB at 50p and 4.9 MB at 59.94p. The third buffer
//   (moov read back from an existing file, 0xE05F032C) stays 4 MB.
//   Unpatched, a 4..8 MB header would take Canon's path for headers over
//   4 MB (finalize, 0xE05EDAF0), which appends zeros in 1 MB steps; when the
//   free box is shorter than its <= 511 B alignment pad, the header file
//   gets up to 511 extra bytes (about 0.1-0.2 % of such clips, from the
//   ROM). The two 4 MB compares (0xE03A38D6, 0xE05EDAF0) move to 8 MB, so
//   a 4..8 MB header takes the same path as Canon's own headers.
// At 1:59:59, 29.97p: 215,758 frames of the 216,000, AAC 337,453 samples of
// the 344,064, about 15,000 stsc entries; moov about 4.3 MB (LPCM) or 5.9 MB
// (AAC) of the 8 (estimated from the 50p clips).
// Writer pool (MovRecResource, 193.5 MiB) peak on camera: 163.9 MiB with
// the tables doubled, 173 MiB with these but the AAC limit and stsc 16384
// (4K 50p / 59.94p, HFR, FHD); those two add 1.1 MiB (both file sets).
// Tested on camera: a 60 min FHD 50p IPB Light (AAC) clip stopped at
// 59:59 with a 4.46 MB moov and checked fine on a PC (ffprobe, ffmpeg).
// Canon's player refused it, see MVR_PLAYBACK_PATCHES.
// Pages: 0xE05F0000, 0xE03A0000, 0xE03E0000, 0xE05E0000; with the time
// limit, the player, the time display and the heat timer, 8 remapped pages
// (CONFIG_MMU_RUNTIME_PAGES in internals.h).
#define MVR_WRITER_PATCHES { \
    { 0xE05F0BE4,     864000,    1728000, 0 }, /* 8-byte tables x2 */ \
    { 0xE05F0BE8,     108000,     216000, 0 }, /* capacity x2 */ \
    { 0xE03E6EB8, 0x45816A68, 0x2FA8F5B9, 1 }, /* AAC samples: cmp.w sb,#0x54000 */ \
    { 0xE05F0BEC,     345600,    1376256, 0 }, /* AAC table: 4 x 344064 */ \
    { 0xE05F0BF0,     576000,    1728000, 0 }, /* ctts: 8 x capacity */ \
    { 0xE05F08D0, 0x0311200D, 0x0391200D, 1 }, /* audio stsc 4096 -> 16384 */ \
    { 0xE05F02B0, 0x0B80F44F, 0x0B00F44F, 1 }, /* moov buffers 4 -> 8 MB */ \
    { 0xE05F032C, 0xF5B14659, 0xF5B104D1, 1 }, /* 3rd buffer: 8 << 19 = 4 MB */ \
    { 0xE03A38D8, 0xD2030F80, 0xD2030F00, 1 }, /* cmp 4 -> 8 MB */ \
    { 0xE05EDAF0, 0x0F80F5B0, 0x0F00F5B0, 1 }, /* cmp 4 -> 8 MB */ \
}

// Recording to two cards at once (Canon's Rec. to multiple) runs a second
// MP4 writer with its own tables and moov buffers: with the set above
// (+24 MiB per writer) the writer pool (193.5 MiB) runs out at REC start
// from about 45 Mbit/s (Err 70, MovRecResource.c:1504; GitHub issue #1).
// MVR_WRITER_PATCHES_LIGHT is used instead while two cards record, about
// +1.4 MiB per writer (docs/r6/VIDEO-UNLOCKS.md): Canon's capacity
// (108000 frames: 59:59 at 29.97p, 30:01 at 59.94p) and 4 MB moov buffers
// (about 3.3 MB at most at 59:59, <= 30p); AAC gets its own cap,
// cmp.w sb,#0x2A000 (172032 samples, 61:09) with its table 4 x 172032; the
// ctts table 8 x capacity, so Canon's check (against the capacity) guards it
// (Canon's 576000 B held only 72000 entries); stsc 16384 entries as above.
// The two 4 -> 8 MB compares stay as in the full set: they cost nothing and
// are read at the finalize after the stop. Limits with two cards:
// MVR_TIME_LIMIT_MAX_LIGHT_SEC up to 30p, Canon's 29:59 at 50p / 59.94p,
// 7:29 at high frame rate.
#define MVR_WRITER_PATCHES_LIGHT { \
    { 0xE03E6EB8, 0x45816A68, 0x3F28F5B9, 1 }, /* AAC samples: cmp.w sb,#0x2A000 */ \
    { 0xE05F0BEC,     345600,     688128, 0 }, /* AAC table: 4 x 172032 */ \
    { 0xE05F0BF0,     576000,     864000, 0 }, /* ctts: 8 x capacity */ \
    { 0xE05F08D0, 0x0311200D, 0x0391200D, 1 }, /* audio stsc 4096 -> 16384 */ \
    { 0xE03A38D8, 0xD2030F80, 0xD2030F00, 1 }, /* cmp 4 -> 8 MB */ \
    { 0xE05EDAF0, 0x0F80F5B0, 0x0F00F5B0, 1 }, /* cmp 4 -> 8 MB */ \
}
#define MVR_TIME_LIMIT_MAX_LIGHT_SEC (60 * 60)
// The card slots a movie is recorded to: bit 0 slot 1, bit 1 slot 2 (3 with
// Rec. to multiple, 1 with Standard; read on camera, 2026-11-29), the
// "RecMedia" byte at [[0x81E4]] + 0x1B0.
#define MVR_REC_MEDIA_PTR 0x81E4
#define MVR_REC_MEDIA_OFF 0x1B0

// Canon's playback erase dialog (DlgPlayErase.c), for
// FEATURE_ERASE_BOTH_CARDS (src/tweaks.c). State struct at 0x22610:
// +0 the dialog, set by PlayErase_Start 0xE0555B80, 0 after
// PlayErase_Stop 0xE05553FE; +8 where it was opened from (0: the image
// is the player's current file, [0x13A338 + 0xDC], read by 0xE0739360;
// 1: [0x16F4C + 8], read by 0xE0573128). The erase itself (0xE0555340)
// passes that handle to FM_RemoveFile.
// FileMgr object handles: bits 31-30 drive (1 = A: slot 1, 2 = B: slot 2),
// 29-28 kind, 27-18 folder number, 17-4 file number, 3-0 file type
// (encoder 0xE07B2224, decoder 0xE07B224C).
#define PLAY_ERASE_DIALOG       0x22610
#define PLAY_ERASE_FROM_OFF     8
#define PLAY_CUR_FILE_HANDLE    (0x13A338 + 0xDC)
#define PLAY_CUR_FILE_HANDLE_2  (0x16F4C + 8)

// Canon's AF frame GUI context (GMT "WAKU", 0x2C50 bytes, allocated by
// 0xE06BF54A; field names from its log compare 0xE01482E6), for
// FEATURE_FACE_ONLY_AF (src/focus.c): dwFaceNum (number of detected faces,
// 0/1 on camera with Face+Tracking, People: eyes or a face in profile count,
// the back of a head does not) and the GMT copy of
// PROP_TVAF_CONTINUOUS_STATE (1 Movie Servo AF running, 0 paused; written by
// the GMT property callback 0xE014AB86). Read on camera, 2026-12-23.
#define FACE_AF_CTX_PTR         0x1ECD8
#define FACE_AF_FACE_NUM_OFF    0x6FC
#define FACE_AF_TVAF_STATE_OFF  0x640
// LvFrameType (SetLvFrameType 0xE0170E06): 5 a face with its eyes (the eye
// frame is built only then), 4 a face without eyes (profile), 2 no face.
// Leaving the frame, 5 -> 4 comes 110-150 ms before the face count drops.
#define FACE_AF_FRAME_TYPE_OFF  0x700
#define FACE_AF_FRAME_EYE       5

// Canon's player rejects clips longer than 30 min ("Cannot playback
// movie", no crash): reading a movie's info (mvpGetMovieInfoCBR 0xE04EC1AE
// -> CheckMovieFileInfo 0xE04EBC90 -> ChkTotalFrame 0xE04EB8A2) allows at
// most fps x 1800 s of video frames. The moov itself is read into the
// player's 270 MB region, so its size is not the limit for a single file.
// MVR_PLAYBACK_PATCHES (applied with MVR_WRITER_PATCHES) raise the frame
// count limit, in page 0xE04E0000:
// - 20/24/25/30/50p: cmp.w r1,r3,lsl #3 (r3 = 225 x fps) -> lsl #6, 4 h
//   (lsl #5, 2 h, would leave 25p and 24.00p 20 frames at 1:59:59);
// - 23.976p: movw r0,#0xA894 -> mov.w r0,#0x40000, 3 h;
// - 29.97p: movw r0,#0xD2BA -> mov.w r0,#0x40000, 2.4 h;
// - 59.94p: literal 0x1A574 (loaded only at 0xE04EB91C) -> 0x80000, 2.4 h.
// Not changed: the in-camera editor (cutting) keeps its own 30 min and 4 MB
// limits, so long clips may not be trimmed on the camera.
#define MVR_PLAYBACK_PATCHES { \
    { 0xE04EB8DC, 0x0FC3EBB1, 0x1F83EBB1, 1 }, /* 20..50p: fps x 1800 -> x 14400 */ \
    { 0xE04EB8F4, 0x0094F64A, 0x2080F44F, 1 }, /* 23.976p: 43156 -> 262144 */ \
    { 0xE04EB904, 0x20BAF24D, 0x2080F44F, 1 }, /* 29.97p: 53946 -> 262144 */ \
    { 0xE04EBBB4, 0x0001A574, 0x00080000, 0 }, /* 59.94p: 107892 -> 524288 */ \
}

// The shooting-screen time item (LiveView item 0x3B, 0xE060B6CE) prints
// "%02d:%02d". While recording it shows the elapsed time in total minutes
// (61:00, 119:59). In standby it shows the remaining time with minutes % 60
// (divmod by 60 twice at 0xE060B76A..0xE060B77B), so a 1:29:59 limit read
// 29:59. MVR_DISPLAY_PATCHES (applied with MVR_WRITER_PATCHES) drop the
// second divmod: standby also shows total minutes (89:59, 119:59), the same
// 5 characters. r0 is the quotient of the first divmod; r3 = seconds is set
// next (0xE060B77C) and r1 is not read after. No code branches into
// 0xE060B776..0xE060B77D. Page 0xE0600000.
#define MVR_DISPLAY_PATCHES { \
    { 0xE060B774, 0xF0D6213C, 0xBF004602, 1 }, /* movs r1,#60; blx.. -> mov r2,r0; nop */ \
    { 0xE060B778, 0x460AEC9A, 0xBF00BF00, 1 }, /* ..divmod; mov r2,r1 -> nop; nop */ \
}

// REC to the card with Canon's HDMI display "camera + external monitor"
// (FEATURE_HDMI_DUAL_REC, movtweaks.c). PROP_DUAL_OUTPUT (0x8002005E, read
// by 0xE07AE3BC from the GUI property cache) is Canon's saved setting Shoot 8 >
// HDMI display: 1 = camera + external monitor, 0 = monitor only (camera
// 12-04: writing 0 changed the menu). It is 1 with or without a cable; the
// live state (LCD/EVF and HDMI together) is JudgeDualOutput 0xE05124E2, posted
// by PostDualOutputStatus 0xE05124B2 (copy at 0xEFA8). With the setting 1,
// Canon allows REC only with HDMI connected, timecode HDMI and the REC command
// on, and records nothing: the REC only starts an external recorder. Without a
// cable it refuses REC ("PHYSICAL_CONNECT"), and its REC indicator reads HDMI.
// - IsEnableCommonMovieStart (0xE08CD066): with PROP_DUAL_OUTPUT == 1, REC
//   needs HDMI connected + timecode HDMI + REC command, else refused
//   ("IsEnableHDMIDualProhibitREC");
// - IsAvailMovieRecTime (0xE08CD134): with PROP_DUAL_OUTPUT == 1 the card
//   free-time check is skipped ("HDMI Dual Prohibit REC");
// - BeginMovieRecSequenceReplyLvDrivingMode (0xE0BD280A): with
//   PROP_DUAL_OUTPUT == 1 the Main / Proxy card destinations passed to
//   MVR_StartRecord are cleared (0xE0BD2A8C / 0xE0BD2A90).
// The patches make these three reads take the "not dual" path. Every other
// reader of PROP_DUAL_OUTPUT (GUI, display, power save) is untouched, so both
// screens stay on. Pages 0xE08C0000, 0xE0BD0000.
#define HDMI_DUAL_REC_PATCHES { \
    { 0xE08CD0A8, 0xF988F6E1, 0xBF002000, 1 }, /* bl PROP_DUAL_OUTPUT -> movs r0,#0; nop */ \
    { 0xE08CD138, 0xF940F6E1, 0xBF002000, 1 }, /* bl PROP_DUAL_OUTPUT -> movs r0,#0; nop */ \
    { 0xE0BD2A88, 0xD1032801, 0xE0032801, 1 }, /* cmp r0,#1; bne -> cmp r0,#1; b */ \
}
/* Canon's HDMI display setting is camera + monitor (PROP_DUAL_OUTPUT, Thumb). Not the live state:
 * callers also check the display outputs (tweaks.c hdmi_info_wanted) */
#define HDMI_DUAL_OUTPUT_ACTIVE() (((int (*)(void)) 0xE07AE3BD)() == 1)
/* Recording time left on the card in seconds, before the clip length limit (see MVR_TIME_LIMIT_FUNC);
 * -1 = no recording possible. Only reads properties. For FEATURE_TALLY_LIGHT */
#define CARD_REC_TIME_LEFT() (((int (*)(void)) 0xE08CCF33)())
// Canon's once-per-boot notice "Cannot record to card when display is set to
// [camera+monitor] while connected via HDMI" (MainGuide entry 19, checker
// 0xE07598D8) shows while this word is 1 and PROP_DUAL_OUTPUT is 1, then
// Canon sets it to 0 (setter 0xE079BB26: [0x8F00]+0x5C). Initial value 1.
#define HDMI_DUAL_REC_NOTICE_FLAG 0x8F5C

// Display layers per output (CONFIG_DISP_LAYERS, DISP_Layer* in stubs.S): a requester id
// asks a layer off on one output; Canon's ids seen: 5, 6, 0x3B, 0x200 (HDMI alone: every
// panel layer off), 0x83... ML's id is not used in ROM. Layer bits: 0x10 the image,
// 0x0E Canon's GUI (OSD | IDX | REP), which holds ML's drawing too.
// lv_display_outputs() (faceyuv.c): 0x1 LCD, 0x10 EVF, 0x1000 HDMI (seen 0x3000 alone).
// Movie exposure in sensor lines (docs/r6/PORTING-NOTES.md): SetTgParam
// (0xE03248A6) copies each frame's parameters to 0x130A68: +0 VD, +0xE AccumH (exposure, in
// lines). Line time [0x11EE0] in 10 ns units (42.22 us at 4K <= 30p). Canon's debug command
// lv_debug_acc keeps a line count at 0x11EBC that SetTgParam puts over AccumH when it is not 0.
// Camera 12-04, 4K 25p, Canon 1/80: AccumH 293 (1/80.84); 0x11EBC = 474 -> AccumH 474,
// 1/49.97 (180.1 deg), LV brighter; 0 -> 293 again.
#define FRAME_SHUTTER_LINES             (*(volatile uint16_t *) (0x130A68 + 0xE))
#define FRAME_VD_LINES                  (*(volatile uint32_t *) 0x130A68)
#define FRAME_LINE_TIME_X100            (*(volatile uint32_t *) 0x11EE0)
#define FRAME_SHUTTER_LINES_OVERRIDE    (*(volatile uint32_t *) 0x11EBC)
// The LiveView's AE with a fixed exposure (Canon's lvae_setcontrolaeparam): while the word is 1 it
// uses these s16 Code768 (768 per stop): Tv, Av, ISO, 0. It knows them, so its gains, metering and
// auto ISO stay right. (The gain word next to the line count, 0x11E58, only works in whole stops.)
#define LV_AE_FIXED_ON                  (*(volatile uint32_t *) 0xE228)
#define LV_AE_FIXED                     ((volatile int16_t *) 0x120376)
// The LiveView exposure in use: s16 [1] = Av of the open lens, [2] = Tv, [3] = ISO, Code768
#define LV_AE_STATE                     ((const volatile int16_t *) (0x142464 + 0x90 * *(volatile uint32_t *) 0x1777C))

// FEATURE_PHOTO_FINE_SHUTTER (src/photo_shutter.c).
// Canon's shutter setting for photos, Code768 (input of the exposure calculation), the lens' lowest
// Av, and the Av and ISO the calculation gives for the next photo
#define PHOTO_AE_TV                     (*(volatile int16_t *) 0x146EB2)
#define PHOTO_AE_AV_MIN                 (*(volatile int16_t *) 0x146EC6)
#define PHOTO_AE_AV_OUT                 (*(volatile int16_t *) 0x146F96)
#define PHOTO_AE_ISO_OUT                (*(volatile int16_t *) 0x146F9E)
// The copy of the chosen exposure into the data of a shot (PhotoOperator, shot, chosen values):
// a leaf with one caller, replaced whole. Page 0xE0740000, as MVR_TIME_LIMIT_FUNC.
#define PHOTO_EXP_COPY_FUNC             0xE074C43A
#define PHOTO_EXP_COPY_FUNC_BYTES       0xD2, 0xF8, 0x9C, 0x30, 0x01, 0x2B, 0x2C, 0xD0 /* ldr.w r3,[r2,#0x9c]; cmp r3,#1; beq */
// one line of the electronic shutter's readout
#define PHOTO_LINE_TIME_US              21.33f
// CameraConductor: GUI state +0x940 is 0 on the shooting screens (1 menu and playback, 9 Q, 0xF AF
// point); the main dial's photo function: 0xD, 0x54, 0x56 = Tv
#define CC_DATA                         (*(volatile uint32_t *) 0x108CC)
// 1: LOCK is on and Canon's Multi function lock has the main dial in its list. Memory reads only
#define MAIN_DIAL_LOCKED()              (((int (*)(uint32_t, int)) 0xE0717D2F)(CC_DATA, 1))
#define PHOTO_MAIN_DIAL_FUNC            (*(volatile uint32_t *) (*(volatile uint32_t *) (CC_DATA + 0x34FC) + 0x1AC))
// The shutter button half pressed: the camera's, or a remote's (also over USB)
#define PHOTO_HALF_PRESS()              (*(volatile uint8_t *) (CC_DATA + 0x0DF) || *(volatile uint8_t *) (CC_DATA + 0x118))
// An external flash that will fire (PhotoOperator: flash there, firing not disabled in Canon's menu).
// Canon asks the flash from the half press on, and for some seconds: before, nobody knows
#define PHOTO_OPERATOR                  (*(volatile uint32_t *) 0x10788)
#define PHOTO_FLASH_ON()                (PHOTO_OPERATOR && *(volatile uint8_t *) (PHOTO_OPERATOR + 0x264) \
                                         && *(volatile uint32_t *) (PHOTO_OPERATOR + 0x2C4) != 1)
// (not on the rear INFO screen without image, LV_OVERLAYS_MODE 6: it shows Canon's own setting)
#define PHOTO_MAIN_DIAL_FREE()          (*(volatile uint32_t *) (CC_DATA + 0x940) == 0 \
                                         && (LV_OVERLAYS_MODE != 6 || EVF_DISPLAY_ACTIVE) \
                                         && (PHOTO_MAIN_DIAL_FUNC == 0xD || PHOTO_MAIN_DIAL_FUNC == 0x54 || PHOTO_MAIN_DIAL_FUNC == 0x56))
// The shutter speed on Canon's LiveView screens. DrawUtil_GetTvStringData (buf, with "1/")
// makes its text from Canon's setting: for the LiveView field (widget 0xA7, drawn by
// LV_TV_FIELD_DRAW) and Canon's LiveView Tv dialog; playback, menus and the other screens have
// their own code. Display only: no property, exposure or metadata. The field shows at most
// 6 characters, digits, '.' and '/' only. movtweaks.c hooks it (Movie > Shutter): the
// first 8 bytes are 4 whole instructions, not PC-relative. Page 0xE0600000, as MVR_DISPLAY_PATCHES.
#define LV_TV_TEXT_FUNC                 0xE060AA92
#define LV_TV_TEXT_FUNC_BYTES           0xF0, 0xB5, 0x0C, 0x46, 0x8D, 0xB0, 0x05, 0x46 /* push {r4-r7,lr}; mov r4,r1; sub sp,#0x34; mov r5,r0 */
#define LV_TV_TEXT_MAX                  6
// Canon's own redraw of that field, in task CtrlSrv: (dialog, 1 = also with nothing changed),
// then its flush. The LiveView dialog is 0 while Canon has none
#define LV_DIALOG                       (*(volatile uint32_t *) (0x16248 + 4))
#define LV_TV_FIELD_DRAW(dlg)           (((void (*)(uint32_t, int)) 0xE060AB73)(dlg, 1))
#define LV_DIALOG_FLUSH(dlg)            (((void (*)(uint32_t)) 0xE05E09BF)(dlg))

#define DISP_LAYER_ML_ID        0x3E0
#define DISP_LAYER_IMG          0x10
#define DISP_LAYER_GUI          0x0E
// Canon's AF frames (IDX): a hardware plane of its own, in front of the GUI's. Off while
// ML's menu is shown (menu.c), with an id of its own: DISP_LAYER_GUI includes this layer
#define DISP_LAYER_AF_FRAMES    0x04
#define DISP_LAYER_ML_MENU_ID   0x3E2
#define DISP_OUTPUT_PANEL       0x0001
#define DISP_OUTPUT_LINE        0x1000

// Longest limits, given MVR_WRITER_PATCHES (216000 frames): 2 h (1:59:59)
// up to 30p, 1 h (59:59) at 50p / 59.94p (60:03 at 59.94p).
#define MVR_TIME_LIMIT_MAX_SEC          (2 * 60 * 60)
#define MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC (60 * 60)
// High Frame Rate (119.88p / 100p, no audio) is stored as a slow-motion clip
// at 29.97p / 23.976p / 25p (not checked on a file: Canon's player plays these
// clips, and ChkTotalFrame refuses any other fps code), so Canon's 7:29 is the
// player's 30 min check
// (ChkTotalFrame, MVR_PLAYBACK_PATCHES), not a writer limit: 7:29 at 119.88p
// is 53,826 frames, 29.97p allows 53,946. With the long-clip patches
// (limits above Canon's 29:59), 29:59 fits:
// - writer: 29:59 at 119.88p = 215,664 frames of the 216,000 (ctts too);
// - moov: 18.55 B per frame measured on a 50p clip, so about 4 MB of the 8;
// - player: 262,144 frames at 29.97p / 23.976p (36 min at 119.88p), 360,000
//   at 25p (60 min at 100p).
// Up to Canon's 29:59 nothing is patched and high frame rate keeps 7:29.
#define MVR_TIME_LIMIT_HFR_CANON_SEC (7 * 60 + 29)
#define MVR_TIME_LIMIT_MAX_HFR_SEC (29 * 60 + 59)

// Pointer to Canon's time zone struct (layout: get_time_zone in src/util.c); zone table of 33
// cities, the indexes are the makernote TimeZoneCity codes (read on the camera 2026-12-09:
// zone 19 Paris +60 min; layout from andrewpoison's R6.190 port notes).
#define CANON_TIME_ZONE 0x6F38

// XCM_New 0xE0174FA4 allocates the XCM on the heap, so there is no fixed address.
// XCM_GetContext 0xE0175274 returns xcm + idx*0x7A0 + 0x10; context 0 = XCM + 0x10 (as on R5).
#define XCM_PTR *(unsigned int *)0x14B2D8   // _pXCM
#define XIMR_CONTEXT ((unsigned int *)(XCM_PTR + 0x10))

// CONFIG_COMPOSITOR_DEDICATED_LAYER (src/compositor.c, compositor-r6.c).
// XCM source layer i: +0 MARV, +4 area x, y, w, h (u16) = the part of the
// layer that fills the output (XCM_SetSourceArea 0xE01755E8). Canon sets
// the area of its layers 0 and 1 at each screen change (E09D2BDA), in its
// 1024x540 GUI canvas: LCD 720x480 at (152,30), EVF 720x540 at (152,0),
// HDMI 960x540 at (32,0) (table E1027F58). ML's (0,0) is canvas (152,30).
#define XCM_SOURCE_AREA(xcm, layer) ((volatile uint16_t *)((uintptr_t)(xcm) + 0x1704 + (layer) * 0x24))
#define COMPOSITOR_CANVAS_X0 152
#define COMPOSITOR_CANVAS_Y0 30
// RENDERER flag: Canon renders its GUI at 2x into the whole 2048x1080
// surfaces (setter 0xE0235BBE, never called; 0 on the camera)
#define RENDERER_2X_FLAG (*(volatile uint32_t *)(0x183C4 + 0x30))

// CONFIG_XIMR_IN_CTRLSRV (src/bmp.c): Canon's GUILock "PreparingOSDVram"
// state, 1 from GUILock_BeginPreparingOSDVram (0xE0783D06) to
// GUILock_EndPreparingOSDVram (0xE0783D52) during an LCD <-> EVF switch;
// setter 0xE0783388, getter 0xE078334A (byte at 0xF044 - 0x80 + 3).
#define GUILOCK_PREPARING_OSD_VRAM (*(volatile int8_t *)(0xF044 - 0x80 + 3))
