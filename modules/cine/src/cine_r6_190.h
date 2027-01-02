/* The module cine on the EOS R6 with firmware 1.9.0: every address and number that differs from camera to camera.
 * Read from the firmware by comparing it with the EOS R5 2.2.1, where the same code was used on a camera. What each name means stands
 * where it is used. cine_camera.h chooses this file. */
#ifndef _cine_r6_190_h_
#define _cine_r6_190_h_

#define CINE_CAMERA             "R6"
#define CINE_FIRMWARE           "1.9.0"
#define CINE_GUI_MODE         0x00008D70  /* what Canon's GUI shows: CURRENT_GUI_MODE */

/* The two changes in Canon's program */
#define CINE_HOOK             0xE07FF118  /* the display path is prepared: Canon clears the enable word of the unit */
#define CINE_HOOK_BACK        0xE07FF121  /* 8 bytes behind it, Thumb. A plain number: it goes into assembler text */
#define CINE_LIST_WORD        0xE04A4154  /* address of the lists of memory users, read when the live view opens */
#define CINE_LIST_CRC         0x632173EC

/* Words that are only read */
#define CINE_PARAMETERS       0x0000E988  /* pointer: Canon's parameters of the display path */
#define CINE_PICTURE          0x0000E998  /* pointer: +E0 width, +E4 height of the live picture about to be opened */
#define CINE_PICTURE_NOW      0x0014E78C  /* eight words: size of the live picture in strips */
#define CINE_UNIT_USERS       0x00178CA8  /* one count for each unit of the chip */
#define CINE_PICTURE_WAITS    0x00018294
#define CINE_TRIGGER          0x0000FB50
#define CINE_TRIGGER_GOOD     0xD2403330
#define CINE_INTERRUPTS       0x000FA634  /* handler and argument for each number, behind them the cores */
#define CINE_CLEARED_HANDLER  0xE08D1C3B  /* Canon's handler of interrupt 1C5 */
#define CINE_FINISHED_HANDLER 0xE06F60B9  /* and of 185 */
#define CINE_MAP_RECEIVER     0x0002D140
#define CINE_CLEARED_RECEIVER 0x00037C7C
#define CINE_CLEARED_CANON    0xE0887B2F  /* what Canon leaves in it after the first opening */
#define CINE_PATH             0x0001C978  /* state of the display path */
#define CINE_UNIT             0x0002D988  /* state of the unit */
#define CINE_PHOTO_JOB        0x00009DEC  /* two words: a photo is taken or written */
#define CINE_CLIP             0x0001654C  /* movie recording: 0 idle, 1 button pressed, 3 recording */
#define CINE_RECORDER         0x00009CCC  /* pointer: Canon's recorder for movies */
#define CINE_RECORDER_CLIP    0x28        /* in it, pointer: the recorder of the clip */
#define CINE_CLIP_BUFFER      0x2304      /* and in that one, how full its memory is, in percent; at 100 Canon stops the clip */
#define CINE_MEMORY_SET       0x00004F40  /* 1: the lists for the live view are loaded */
#define CINE_MEMORY_RIGHT     0x00013445  /* byte, 1: the unit may write into memory window 2 */
#define CINE_LIVE_MODE        0x00012A9C  /* number of the live view mode */
#define CINE_HDR_MOVIE        {15, 22}    /* HDR movie: another reader of the chip is at work */
#define CINE_DISPLAY          0x00008D0C  /* 0 rear screen, 1 viewfinder */
#define CINE_OUTPUT           0x0000EA94  /* the same, larger ones on a cable */
#define CINE_OUTPUT_4K        0x0000EAA8  /* bit 2: 4K over HDMI */
#define CINE_HEAT             0x0000484C
#define CINE_ERROR            0x000046F4
#define CINE_MAGNIFY          0x00020724  /* 1: not magnified */
#define CINE_OVER             0x0001625C  /* what stands over the live picture: 3 Quick Control, 61 a message */
#define CINE_DISPLAY_RECORD   0x0000EA60  /* pointer: Canon's record of the displays */
#define CINE_RECORD_LIVE      0x1C34      /* in it, the live picture on the rear screen: +0 matrix, +4 range, +C curve, +14 highest code */
#define CINE_RECORD_BYTES     0x24        /* and so much behind it the same for the viewfinder */

/* Canon's functions, bit 0: Thumb. Those that switch a layer on and off for each display stand in stubs.S: DISP_Layer... */
#define CINE_FN_OTHERS_WAIT   0xE03C466F  /* counts the task-switch lock of the calling task up */
#define CINE_FN_OTHERS_GO     0xE03C469B  /* and down, then lets the tasks run that wait */
#define CINE_FN_TO_CORE       0xE07B9647
#define CINE_FN_ON_DONE       0xE0888411
#define CINE_FN_AREA          0xE082F949
#define CINE_FN_LEVELS        0xE082FB1F
#define CINE_FN_MATRIX        0xE08D1341
#define CINE_FN_SPOT          0xE082FB6D
#define CINE_FN_LINE          0xE082FB71
#define CINE_FN_START         0xE08883AD
#define CINE_FN_COLOR         0xE07B1F1F
#define CINE_FN_SHOW          0xE07B1F23
#define CINE_FN_OPACITY       0xE07B1F3B

/* Address, bytes, CRC-32: Canon's program has to be the known one before anything of it is changed or called */
#define CINE_REGIONS { \
    {0xE07FEDDA, 874, 0xAB1CE7EB}, /* around the hook */ \
    {0xE04A3F98, 448, 0x2D14BDC4}, /* who reads the lists */ \
    {0xE0CC41D0, 844, 0x632173EC}, /* the lists */ \
    {0xE082F948, 458, 0xE572E7C6}, /* area */ \
    {0xE082FB1E,  18, 0x4BEFA672}, /* levels */ \
    {0xE082FB6C,   8, 0xABC3B74F}, /* spot, line */ \
    {0xE08883AC, 100, 0x019055CC}, /* start */ \
    {0xE0888410,  10, 0x7122E801}, /* on done */ \
    {0xE08D1340,  16, 0xE164C45F}, /* matrix */ \
    {0xE07B1F1E,   8, 0x60290556}, /* color, show */ \
    {0xE07B1F3A,   4, 0x6B4FD840}, /* opacity */ \
    {0xE07B0A76,  64, 0x77972E69}, /* layer on, rear screen */ \
    {0xE07B0AC8,  64, 0xACFED417}, /* layer on, viewfinder */ \
    {0xE07B0E58,  64, 0xEFD63A6D}, /* layer off, rear screen */ \
    {0xE07B0EAE,  64, 0x6AD263FA}, /* layer off, viewfinder */ \
    {0xE07B9646,  64, 0x0DE8FEF1}, /* to core */ \
    {0xE03C466E, 112, 0x3405E59A}, /* others wait, others go */ \
}

/* Live pictures for which the unit is opened: width, height, width that is counted. With any other width Canon's function for the area (CINE_FN_AREA)
 * stops the camera, so the hook asks before. That function widens 15 points to 16, by one table for 1920 and for 3840. Full HD
 * was seen on an EOS R6. The two sizes of 4K are read from this function; 4096 was seen on the EOS R5 */
#define CINE_SIZES { \
    {4096, 2160, 4096}, \
    {3840, 2160, 4096}, /* 4K with crop */ \
    {1920, 1080, 2048}, /* Full HD */ \
}

/* The displays in points, and how far from the left and from the right side the diagram stands there. All other places are calculated from
 * this. On the rear screen the left edge comes 4 points behind a multiple of 16: on the EOS R5 other columns had narrow gaps */
#define CINE_REAR_WIDTH       900
#define CINE_REAR_HEIGHT      600
#define CINE_REAR_MARGINS     116, 112
#define CINE_REAR_FREE        236         /* below Canon's histogram, as long as the camera is not held upright: the large one ends at 225 */
#define CINE_FINDER_WIDTH     1280
#define CINE_FINDER_HEIGHT    960
#define CINE_FINDER_MARGINS   144, 96
#define CINE_FINDER_FREE      432         /* here it ends at 425 */

/* Four maps, 81920 bytes each with free memory between them, in memory window 2 */
#define CINE_MAPS             0x0006A000
#define CINE_MEMORY           {0x60060000, 0x600E2000}    /* the maps and what is free before them, as the processor sees them, not cached:
                                                           * cine_waveform_task.c looks whether Canon writes there */

#endif
