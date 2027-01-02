/* What the files of this module use of Magic Lantern and of Canon's program and what has no header for modules: declared once, here */
#ifndef _cine_ml_h_
#define _cine_ml_h_

#include <stdint.h>
#include "menu.h"
#include "gui-common.h"
#include "cine_camera.h"

extern uint32_t is_cpu1_ready;                                                  /* init.c */

/* tweaks.c: a short stop of the live view. It is there with FEATURE_ANAMORPHIC_PREVIEW and CONFIG_LV_DISPLAY_WINDOW */
int lv_stop_request(const char * what, int (*done)(void), int max_ms);
int lv_stop_pending(void);

int liveview_display_idle(void);                                                /* zebra.c */

/* Magic Lantern's own layer of the display. bmp.h has the functions that draw on it */
void crop_set_dirty(int value);                                                 /* cropmarks.c: draws the frame markers again, in tenths of a second */
int bmp_vram_indexed_ready(void);                                               /* bmp.c: 1 when the memory behind bmp_vram() is there */

/* Canon's functions in stubs.S */
int DISP_LayerOnPanel(int id, int layer, int a, int b), DISP_LayerOffPanel(int id, int layer, int a, int b);
int DISP_LayerOnEvf(int id, int layer, int a, int b), DISP_LayerOffEvf(int id, int layer, int a, int b);

/* The program has these from the camera's consts.h, a module does not */
#ifndef CURRENT_GUI_MODE
#define CURRENT_GUI_MODE (*(const volatile int *)CINE_GUI_MODE)
#define GUIMODE_PLAY 0x2002
#define GUIMODE_MENU 0x2003
#define PLAY_MODE (gui_state == GUISTATE_PLAYMENU && CURRENT_GUI_MODE == GUIMODE_PLAY)    /* for PLAY_OR_QR_MODE in gui-common.h */
#endif

#endif
