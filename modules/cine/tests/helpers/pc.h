/* gcc puts this file in front of each source file with headers of Magic Lantern that is compiled for a PC (-include): the real headers, with the few things
 * changed that need the camera. So a test sees the same structures and macros as the camera does. */
#ifndef CINE_PC_H
#define CINE_PC_H

#include <stdint.h>
#include <string.h>
#include "compiler.h"
#undef SIZE_CHECK_STRUCT                    /* the sizes of Canon's records, but a pointer has 8 bytes here */
#define SIZE_CHECK_STRUCT(name, size) struct size_of_##name
#include "dryos.h"

/* A word that Magic Lantern reads at a fixed address of the camera. cine_ml.h has it for the camera, together with the next two */
extern volatile int pc_gui_mode;
#undef CURRENT_GUI_MODE
#define CURRENT_GUI_MODE pc_gui_mode
#define GUIMODE_PLAY 0x2002
#define GUIMODE_MENU 0x2003
#define PLAY_MODE (gui_state == GUISTATE_PLAYMENU && CURRENT_GUI_MODE == GUIMODE_PLAY)

#endif
