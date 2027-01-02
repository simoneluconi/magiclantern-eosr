/* The camera and the firmware that this module is for: chosen here and nowhere else. A port to another one adds a file like cine_r6_190.h and
 * names it here, or in the call of make: CFLAGS_CAMERA='-DCINE_CAMERA_FILE=\"cine_r6_190.h\"'. cine.c asks the camera whether it is that one. */
#ifndef _cine_camera_h_
#define _cine_camera_h_
#ifndef CINE_CAMERA_FILE
#define CINE_CAMERA_FILE "cine_r6_190.h"
#endif
#include CINE_CAMERA_FILE
#endif
