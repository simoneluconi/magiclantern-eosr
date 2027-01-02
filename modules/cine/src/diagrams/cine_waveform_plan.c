/* What a choice of the user means for the unit and for the layer of the display: size, place, colors. Only calculation. See cine_waveform.h */
#include "cine_waveform_inside.h"

#define CELLS 512u      /* from one line of the map to the next */
#define LINES 128u
#define BACKGROUND 153u         /* of 255: behind the map the picture is darker, but there */

/* The colors of the trace, as 0xRRGGBB. The more points of the picture fall into a cell, the brighter it is in this color. For another color add a
 * line here, its number in cine_waveform.h and its name to the row Trace Color in cine.c */
static const uint32_t traces[CINE_TRACES] =
{
    [CINE_TRACE_WHITE] = 0xFFFFFF,      /* looks gray, as Magic Lantern's own waveform */
    [CINE_TRACE_GREEN] = 0x00FF00,
    [CINE_TRACE_AMBER] = 0xFFB319,
};

static const uint8_t opacities[CINE_OPACITIES] = { 255, 204, 153, 102, 51 };   /* 100, 80, 60, 40, 20 percent of 255 */

/* Writes a color in the form that the display wants: red, green, blue and opacity, a word each.
 * to: gets the four words. rgb: the color as 0xRRGGBB. opacity: 0 to 255. */
static void split_color(uint32_t *to, uint32_t rgb, uint32_t opacity)
{
    to[0] = rgb >> 16 & 0xFFu;
    to[1] = rgb >> 8 & 0xFFu;
    to[2] = rgb & 0xFFu;
    to[3] = opacity;
}

/* The rear screen and the viewfinder in points. left, right: so far from the sides a diagram stands. free: below this line it never covers Canon's
 * histogram, also not the large one */
static const struct display { uint16_t width, height, left, right, free; } displays[2] = {
    { CINE_REAR_WIDTH, CINE_REAR_HEIGHT, CINE_REAR_MARGINS, CINE_REAR_FREE },
    { CINE_FINDER_WIDTH, CINE_FINDER_HEIGHT, CINE_FINDER_MARGINS, CINE_FINDER_FREE },
};

/* Left edge of a diagram in the middle */
static uint32_t center_left(const struct display *display, uint32_t wide)
{
    const uint32_t left = (display->width - wide) / 2u;
    return left & 15u ? (left & ~15u) + 4u : left;
}

/* Size and place on the display.
 * choice: size and side. display: the display in points. layer: gets the numbers for Canon's function, all others in it are 0 before. */
static void make_layer(uint32_t choice, const struct display *display, uint32_t *layer)
{
    /* half as wide; twice as high; twice as wide and four times as high, or only that where the display is too narrow */
    static const uint8_t larger[] = { [CINE_SIZE_NORMAL] = CINE_HALF_AS_WIDE, [CINE_SIZE_TWICE] = CINE_TWICE_HIGH,
        [CINE_SIZE_FULL] = CINE_TWICE_WIDE | CINE_FOUR_HIGH };
    const uint32_t size = CINE_CHOICE_SIZE(choice), full = size == CINE_SIZE_FULL, narrow = full && 2u * CELLS > display->width;
    const uint32_t wide = size == CINE_SIZE_NORMAL ? CELLS / 2u : full && !narrow ? 2u * CELLS : CELLS, high = LINES << size;
    const uint32_t middle = (display->height - high) / 2u;
    layer[4] = CELLS;
    layer[5] = LINES;
    layer[CINE_LAYER_X] = full ? center_left(display, wide) : CINE_CHOICE_LEFT(choice) ? display->left : display->width - display->right - wide;
    layer[CINE_LAYER_Y] = full || middle > display->free ? middle : display->free;
    layer[CINE_LAYER_COLUMNS] = CELLS;
    layer[CINE_LAYER_LINES] = LINES;
    layer[CINE_LAYER_LARGER] = narrow ? CINE_FOUR_HIGH : larger[size];
}

/* Makes the plan of the diagram: every number that the unit, the colors and the layer on the display get for the user's choice. It changes nothing
 * on the camera.
 * choice: made with CINE_CHOICE_MAKE(). width, height: the live picture. display: 0 rear screen, 1 viewfinder. plan: gets the numbers.
 * Returns 1: ready. 0: the unit cannot take this picture size, or there is no such choice, as a settings file can hold anything. Then the plan must
 * not be used. */
uint32_t cine_plan_make(uint32_t choice, uint32_t width, uint32_t height, uint32_t display, struct cine_plan *plan)
{
    const uint32_t counted = cine_picture_counted_width(width, height), trace = CINE_CHOICE_TRACE(choice);
    if (!counted || display > 1u || CINE_CHOICE_SIZE(choice) >= CINE_SIZES_MANY || trace >= CINE_TRACES || CINE_CHOICE_OPACITY(choice) >= CINE_OPACITIES)
        return 0;

    const uint32_t area[] = { 0, 0, width, height, counted, height, 0, CELLS };
    for (uint32_t i = 0; i < LENGTH(plan->area); i++)
        plan->area[i] = area[i];

    plan->color[0] = display;
    split_color(plan->color + 1, 0, BACKGROUND);
    split_color(plan->color + 5, traces[trace], 255);       /* for the count 255, which a trace does not have: it ends at 254 */
    for (uint32_t i = 0; i < 4; i++)
        split_color(plan->color + 9 + 4 * i, traces[trace], 255);

    plan->opacity = opacities[CINE_CHOICE_OPACITY(choice)];
    for (uint32_t i = 0; i < LENGTH(plan->layer); i++)
        plan->layer[i] = 0;
    plan->layer[CINE_LAYER_DISPLAY] = display;
    make_layer(choice, &displays[display], plan->layer);
    return 1;
}
