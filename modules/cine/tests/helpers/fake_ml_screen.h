/* Magic Lantern's own layer of the display as memory of the PC: 960 x 540 points, a number of a color each, as src/bmp.c has it */
#ifndef CINE_FAKE_ML_SCREEN_H
#define CINE_FAKE_ML_SCREEN_H
#include <stdint.h>

#define ML_COLUMNS 960
#define ML_ROWS 540
#define ML_FIRST_COLUMN (-120)
#define ML_FIRST_ROW (-30)

struct ml_screen
{
    uint8_t points[ML_ROWS][ML_COLUMNS];
    int is_missing;                     /* the memory is not there yet */
    int is_busy;                        /* somebody else holds the lock */
    int is_locked, longest_wait;        /* ms, 0 is "for ever" */
    int new_markers;                    /* how often the frame markers were asked for again */
    int points_written, written_without_lock;
    void (*at_the_lock)(void);          /* happens while it is waited for */
};
extern struct ml_screen ml_screen;
extern uint32_t ml_refresh_display_needed;

void ml_screen_clear(void);             /* as clrscr() */

#endif
