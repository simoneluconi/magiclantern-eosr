/* What cine_scale.c uses of src/bmp.c and src/compositor.c, compiled with Magic Lantern's real headers. See fake_ml_screen.h */
#include "dryos.h"
#include "bmp.h"
#include "cine_ml.h"
#include "fake_ml_screen.h"

void abort(void);                       /* stdlib.h and Magic Lantern's malloc() do not go together */

struct ml_screen ml_screen;
uint32_t ml_refresh_display_needed;
void *bmp_lock = &ml_screen;

static uint8_t *point(int x, int y)
{
    if (ml_screen.is_missing || x < BMP_W_MINUS || x >= BMP_W_PLUS || y < BMP_H_MINUS || y >= BMP_H_PLUS)
        abort();                        /* an ASSERT() of Magic Lantern */
    return &ml_screen.points[y - ML_FIRST_ROW][x - ML_FIRST_COLUMN];
}

int bmp_vram_indexed_ready(void) { return !ml_screen.is_missing; }
void crop_set_dirty(int value) { ml_screen.new_markers += value > 0; }
uint8_t bmp_getpixel(int x, int y) { return *point(x, y); }
void bmp_putpixel(int x, int y, uint8_t color)
{
    ml_screen.points_written++;
    ml_screen.written_without_lock += !ml_screen.is_locked;
    *point(x, y) = color;
}

void *AcquireRecursiveLock(void *lock, int ms)
{
    if (!ms || ms > ml_screen.longest_wait)
        ml_screen.longest_wait = ms ? ms : 1000000;
    if (ml_screen.is_busy)
        return (void *)9;
    if (ml_screen.at_the_lock)
        ml_screen.at_the_lock();
    ml_screen.is_locked++;
    return 0;
}
void *ReleaseRecursiveLock(void *lock)
{
    ml_screen.is_locked--;
    return 0;
}

void ml_screen_clear(void) { memset(ml_screen.points, COLOR_EMPTY, sizeof(ml_screen.points)); }
