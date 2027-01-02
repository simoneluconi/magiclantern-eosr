/* Lines and numbers over the camera's own waveform (cine_waveform.h): without them the diagram shows a shape, but not which brightness it stands for.
 * A white line with its number at 0, 20, 40, 60, 80 and 100 percent, and a black one without a number in the middle between each two, as on the EOS
 * R5 C. Around the trace stands a thin white frame that covers nothing of it. Where 0 and 100 percent are the darkest and the brightest step that is
 * counted, the lower and the upper edge of the frame are their lines: crushed blacks and clipped whites stay visible. Canon Log has room below 0 and
 * above 100 percent, so there both lines stand in the trace.
 *
 * They do not stand in the map of the waveform but in Magic Lantern's own layer, which the display lays over Canon's symbols and over the trace.
 * So they stay white and black whatever the trace does, the opacity of the diagram does not change them, and the processor draws them once and not
 * for each map.
 *
 * Magic Lantern draws other things there too, and clears the layer when the screen changes. So only free points are drawn on, now and then a look
 * tells whether the lines are still there, and only points that we have drawn and that still have our color are erased. */
#include "dryos.h"
#include "bmp.h"
#include "cine_ml.h"
#include "cine_waveform_inside.h"

#define LEVELS 11               /* 0, 10, 20 ... 100 percent */
#define WIDEST 512
#define MAP_LINES 128

/* ---- from points of the display to points of Magic Lantern's layer ----
 * Canon's symbols and Magic Lantern have 720 x 480 points on the rear screen and 720 x 540 in the viewfinder, where the first 30 rows have negative
 * numbers: compositor.c lays the one layer over the same part of the screen as the other. free: right of Canon's column of symbols */
static const struct screen { int32_t wide, high, rows, first_row, free; } screens[2] =
{
    { CINE_REAR_WIDTH, CINE_REAR_HEIGHT, 480, 0, 85 },
    { CINE_FINDER_WIDTH, CINE_FINDER_HEIGHT, 540, -30, 46 },
};
#define SCREEN_COLUMNS 720

/* Where all of it stands, in points of the layer. Only numbers of one size, so that two can be compared as memory */
struct place
{
    int32_t rows[LEVELS];       /* of the lines, 0 percent first. That of the frame when its edge is the line */
    int32_t middles[LEVELS];    /* rows of the numbers */
    int32_t from, to;           /* columns of the lines, "to" is the one behind the last */
    int32_t left, right, top, bottom;   /* the frame, all four belong to it */
    int32_t sides;              /* 0: the diagram is as wide as the screen, the frame has only its upper and its lower edge */
    int32_t numbers;            /* first column of the numbers: three digits wide, a short one stands at the right */
    int32_t large;              /* a point of a digit is so many points wide and high */
};

/* ---- digits: five columns, seven rows, the first column in the highest of five bits. Each has a black edge around it ---- */

#define DIGIT_COLUMNS 5
#define DIGIT_ROWS 7
#define DIGIT_STEP 6                                /* from one digit to the next */
#define NUMBER_COLUMNS (3 * DIGIT_STEP - 1)
static const uint8_t digits[10][DIGIT_ROWS] =
{
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E },
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E },
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E },
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, { 0x1F, 0x01, 0x02, 0x04, 0x04, 0x08, 0x08 },
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C },
};

/* Is this point of a digit white? x, y: from its left upper corner, they can lie beside it */
static uint32_t is_lit(uint32_t digit, int32_t x, int32_t y, int32_t large)
{
    return x >= 0 && y >= 0 && x < DIGIT_COLUMNS * large && y < DIGIT_ROWS * large && (digits[digit][y / large] >> (DIGIT_COLUMNS - 1 - x / large) & 1);
}

/* White, black beside a white point, or nothing */
static uint8_t color_in_digit(uint32_t digit, int32_t x, int32_t y, int32_t large)
{
    if (is_lit(digit, x, y, large))
        return COLOR_WHITE;
    for (int32_t i = 0; i < 9; i++)
        if (is_lit(digit, x + i % 3 - 1, y + i / 3 - 1, large))
            return COLOR_BLACK;
    return COLOR_EMPTY;
}

/* ---- the places ---- */

/* The 10-bit code of a brightness in percent. Canon Log has black at 64 and 100 percent at 940, all other movies use all codes */
static int32_t code_of_percent(int32_t percent, uint32_t curve)
{
    return curve == CINE_CURVE_LOG || curve == CINE_CURVE_LOG_3 ? (6400 + 876 * percent) / 100 : 1023 * percent / 100;
}

/* layer: from the plan, where the diagram stands on which display. curve: of the picture */
static void make_place(const uint32_t *layer, uint32_t curve, struct place *place)
{
    const struct screen *const screen = &screens[layer[CINE_LAYER_DISPLAY]];
    const uint32_t larger = layer[CINE_LAYER_LARGER];
    const int32_t left = layer[CINE_LAYER_X], top = layer[CINE_LAYER_Y], high = larger & CINE_FOUR_HIGH ? 4 : larger & CINE_TWICE_HIGH ? 2 : 1;
    const int32_t wide = larger & CINE_HALF_AS_WIDE ? WIDEST / 2 : larger & CINE_TWICE_WIDE ? WIDEST * 2 : WIDEST;
    /* The frame: the last points that lie wholly outside. A point that is partly over the trace belongs to the trace */
    place->left = left * SCREEN_COLUMNS / screen->wide - 1;
    place->right = ((left + wide) * SCREEN_COLUMNS + screen->wide - 1) / screen->wide;
    place->top = screen->first_row + top * screen->rows / screen->high - 1;
    place->bottom = screen->first_row + ((top + MAP_LINES * high) * screen->rows + screen->high - 1) / screen->high;
    place->from = place->left + 1;
    place->to = place->right;
    place->sides = place->left >= 0 && place->right < SCREEN_COLUMNS;
    if (!place->sides)
    {
        place->left = place->from;
        place->right = place->to - 1;
    }
    for (int32_t i = 0; i < LEVELS; i++)
    {
        const int32_t line = MAP_LINES - 1 - (code_of_percent(10 * i, curve) >> 3);     /* of the map: the unit counts a point in the same way */
        place->rows[i] = line == 0 ? place->top : line == MAP_LINES - 1 ? place->bottom :
            screen->first_row + (2 * (top + line * high) + high) * screen->rows / (2 * screen->high);       /* its middle */
        place->middles[i] = place->rows[i];
    }
    place->large = 2;
    for (int32_t i = 2; i < LEVELS; i += 2)
        if (place->rows[i - 2] - place->rows[i] <= DIGIT_ROWS * 2)      /* the edges of two numbers may share a row */
            place->large = 1;
    /* Beside the diagram, or inside where Canon's symbols or the side of the screen leave no room. Then the lines begin behind them, and the number of
     * an edge of the frame stands outside above or below it, with its black edge right at the line */
    place->numbers = place->from - 3 - NUMBER_COLUMNS * place->large;
    if (place->numbers <= screen->free)
    {
        place->numbers = place->from + 2;
        place->from = place->numbers + NUMBER_COLUMNS * place->large + 3;
        for (int32_t i = 0; i < LEVELS; i += LEVELS - 1)
        {
            const int32_t high_digit = DIGIT_ROWS * place->large;
            if (place->rows[i] == place->top)
                place->middles[i] = place->top - 1 - high_digit + high_digit / 2;
            if (place->rows[i] == place->bottom)
                place->middles[i] = place->bottom + 2 + high_digit / 2;
        }
    }
}

/* ---- points of the layer ---- */

enum work { LOOK, DRAW, ERASE };
#define LOOK_STEP 5             /* a look takes each fifth point across and down, the next one others: after 25 looks it was all of them */
static int32_t look_turn;

/* Which points are ours, a bit for each in the order in which all of it is drawn: another drawing can have had the same color there before.
 * Enough for 11 lines and two edges of the frame over the whole screen, its two sides and 13 digits with their edges */
#define SCREEN_ROWS_MOST 540
#define POINTS_MOST ((LEVELS + 2) * SCREEN_COLUMNS + 2 * SCREEN_ROWS_MOST + 13 * (2 * DIGIT_COLUMNS + 2) * (2 * DIGIT_ROWS + 2))
static uint32_t ours[POINTS_MOST / 32 + 1], point_number;

/* LOOK: 1 when the point is free, so ours is gone. DRAW: only on a free point. ERASE: only ours, when it has our color still. 1: it was changed */
static uint32_t work_on_point(int32_t x, int32_t y, uint8_t color, enum work work)
{
    const uint32_t number = point_number++, bit = 1u << number % 32u;
    if (number >= POINTS_MOST || x < BMP_W_MINUS || x >= BMP_W_PLUS || y < BMP_H_MINUS || y >= BMP_H_PLUS)
        return 0;
    if (bmp_getpixel(x, y) != (work == ERASE ? color : COLOR_EMPTY))
        return 0;
    if (work == LOOK)
        return 1;
    if (work == ERASE && !(ours[number / 32u] & bit))
        return 0;
    bmp_putpixel(x, y, work == DRAW ? color : COLOR_EMPTY);
    ours[number / 32u] = work == DRAW ? ours[number / 32u] | bit : ours[number / 32u] & ~bit;
    return 1;
}

/* The line between two points of one row or one column, both belong to it */
static uint32_t work_on_line(int32_t x, int32_t y, int32_t to_x, int32_t to_y, uint8_t color, enum work work)
{
    const int32_t down = x == to_x, step = work == LOOK ? LOOK_STEP : 1, first = work == LOOK ? look_turn % LOOK_STEP : 0;
    uint32_t points = 0;
    for (int32_t i = first; i <= (down ? to_y - y : to_x - x); i += step)
        points += down ? work_on_point(x, y + i, color, work) : work_on_point(x + i, y, color, work);
    return points;
}

/* A number with its middle in this row */
static uint32_t work_on_number(const struct place *place, int32_t row, uint32_t number, enum work work)
{
    const int32_t large = place->large, top = row - DIGIT_ROWS * large / 2, step = work == LOOK ? LOOK_STEP : 1;
    const int32_t from_x = work == LOOK ? look_turn % LOOK_STEP - 1 : -1, from_y = work == LOOK ? look_turn / LOOK_STEP - 1 : -1;
    uint32_t points = 0;
    int32_t left = place->numbers + 2 * DIGIT_STEP * large;
    do
    {
        for (int32_t y = from_y; y <= DIGIT_ROWS * large; y += step)
            for (int32_t x = from_x; x <= DIGIT_COLUMNS * large; x += step)
            {
                const uint8_t color = color_in_digit(number % 10u, x, y, large);
                if (color != COLOR_EMPTY)
                    points += work_on_point(left + x, top + y, color, work);
            }
        left -= DIGIT_STEP * large;
        number /= 10u;
    } while (number);
    return points;
}

/* The frame, all lines and numbers. Returns how many points were free (LOOK) or were changed */
static uint32_t work_on_all(const struct place *place, enum work work)
{
    uint32_t points = 0;
    point_number = 0;
    if (work == LOOK)
        look_turn = (look_turn + 1) % (LOOK_STEP * LOOK_STEP);
    points += work_on_line(place->left, place->top, place->right, place->top, COLOR_WHITE, work);
    points += work_on_line(place->left, place->bottom, place->right, place->bottom, COLOR_WHITE, work);
    if (place->sides)
    {
        points += work_on_line(place->left, place->top + 1, place->left, place->bottom - 1, COLOR_WHITE, work);
        points += work_on_line(place->right, place->top + 1, place->right, place->bottom - 1, COLOR_WHITE, work);
    }
    for (int32_t i = 0; i < LEVELS; i++)
    {
        const int32_t row = place->rows[i];
        if (row != place->top && row != place->bottom)
            points += work_on_line(place->from, row, place->to - 1, row, i % 2 ? COLOR_BLACK : COLOR_WHITE, work);
        if (i % 2 == 0)
            points += work_on_number(place, place->middles[i], 10 * i, work);
    }
    return points;
}

/* DRAW or ERASE, while nobody else draws and no half picture goes to the display. 0: not now. Magic Lantern holds the lock while it draws or copies its
 * layer: 10 ms are waited for it at most, the next tick asks again. The same when its menu has opened meanwhile: that draws there now */
static uint32_t is_done(const struct place *place, enum work work)
{
    if (AcquireRecursiveLock(bmp_lock, 10))
        return 0;
    const uint32_t may_draw = !gui_menu_shown();
    if (may_draw && work_on_all(place, work))
    {
        ml_refresh_display_needed = 1;
        if (work == ERASE)
            crop_set_dirty(2);          /* frame markers that were drawn over ours in the same color: Magic Lantern draws them anew, after 0.2 s */
    }
    ReleaseRecursiveLock(bmp_lock);
    return may_draw;
}

/* ---- one step ---- */

#define SOON 5u                 /* ticks from one look to the next */
#define LONGEST (2u * SECOND)   /* and at most, when something erases the lines again and again */

/* Every 20 ms. Draws the lines when the waveform comes, again when something has erased them, and erases them when it goes.
 * layer: of the plan, while the waveform is seen with lines. 0: no lines. curve: of the picture, it decides which levels are 0 and 100 percent. */
void cine_scale_step(const uint32_t *layer, uint32_t curve)
{
    static struct place drawn;
    static uint32_t is_drawn, wait, pause, stood;       /* stood: ticks for which the lines were there */
    struct place place;
    if (gui_menu_shown())
    {
        is_drawn = 0;           /* the menu clears the layer when it opens and when it closes: nothing in it is ours */
        return;
    }
    /* The memory comes some time after the start. Magic Lantern copies it into no other layer than its own (refresh_yuv_from_rgb() in bmp.c):
     * as long as it has none, the waveform is seen without lines */
    if (!(layer || is_drawn) || !bmp_vram_indexed_ready())
        return;
    if (layer)
        make_place(layer, curve, &place);
    if (is_drawn && (!layer || memcmp(&place, &drawn, sizeof(place))))
    {
        if (!is_done(&drawn, ERASE))
            return;
        is_drawn = 0;
    }
    if (!layer)
        return;
    if (!is_drawn)
    {
        memset(ours, 0, sizeof(ours));
        is_drawn = is_done(&place, DRAW);
        drawn = place;
        wait = pause = SOON;
        stood = 0;
        return;
    }
    if (wait && --wait)
        return;
    if (!work_on_all(&drawn, LOOK))
    {
        wait = SOON;
        stood += SOON;
        if (stood >= SECOND)
            pause = SOON;
    }
    else if (is_done(&drawn, DRAW))
    {
        wait = pause;
        stood = 0;
        pause = 2u * pause < LONGEST ? 2u * pause : LONGEST;    /* each time later: no endless game with another drawing that wants the same place */
    }
}
