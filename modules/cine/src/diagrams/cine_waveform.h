#ifndef _cine_waveform_h_
#define _cine_waveform_h_

/* A waveform that the camera's own chip counts (DIGIC X), over the live picture of a movie, on every picture. The processor does not
 * touch the maps. It hands them from the unit to the display, and draws the lines and numbers into Magic Lantern's own layer above the diagram: once,
 * and again when they change or something has erased them.
 * Canon's firmware has the unit and a display layer for it, but does not use them in this camera.
 *
 *   cine_waveform.c        may the diagram be over the picture now, and if not, why
 *   cine_waveform_driver.c the unit: each call for it, the steps from the live view to the map on the display and back
 *   cine_waveform_layer_driver.c   the layer of the display on which the diagram stands
 *   cine_waveform_program.c    is Canon's program the known one, and the right of the unit to write into memory
 *   cine_waveform_open_driver.c    may the unit open with this live view? Asked by the hook, on core 1
 *   cine_waveform_plan.c   size, place and colors of the diagram as numbers for the unit and for the display
 *   cine_scale.c           lines and numbers in Magic Lantern's layer, above the diagram
 *   cine_waveform_task.c   what is wanted, what is in the way, when the changes go into Canon's program and out of it
 *   cine_canon_api.c       Canon's functions that all of these call
 *   cine_hooks_driver.c    the changes in Canon's program
 *   cine_camera.h          which file has the addresses, picture sizes and places on the display: cine_r6_190.h
 *
 * Only files with a name that ends in _driver.c decide what a unit of the chip does and when. They call functions of Canon's for it, which write the
 * registers. _canon_api.c: the interface to Canon's program, which of its functions are called. All others calculate, or draw with Magic Lantern.
 *
 * The unit tests run all of these on a PC too, with a camera of their own behind them (tests/README.md). */

/* ---- what the unit needs of the camera ----
 *
 * Picture    comes straight from the live view, inside the chip. No EDMAC channel, no copy of the picture.
 * Maps       the unit writes them into memory by itself: 0x14000 bytes for each picture, 2.5 MB a second at 30p, 5 MB at 60p.
 *            Four of them (CINE_MAPS_MANY), so that it never writes into one that a display may still show. They are not allocated:
 *            the place is fixed (CINE_MAPS), and cine_waveform_task.c looks whether Canon uses it.
 * The right  each memory window has a list of the parts of the chip that may use it. The writer of this unit (number 0x46) is in
 * to write   none, and Canon stops the camera when it writes all the same. So Canon gets a copy of the lists with it in window 2.
 * Interrupts 0x1C5 (the counter is empty) and 0x185 (a map is finished), with Canon's own handlers. Nobody else may have them.
 * Power      units 8, 3, 9 and 4 of the chip have to be on, as Canon has them in the live view of a movie. They are only looked at,
 *            never switched on. In photo mode Canon leaves 9 and 4 off: this is why there is no waveform.
 * Core       Canon opens and closes the unit on core 1, so each call for it is made there.
 * Display    one layer that Canon has for this diagram and does not use.
 * Program    two changes, both only in RAM: the hook at CINE_HOOK and the address of the lists at CINE_LIST_WORD.
 *
 * Another camera needs a file of its own like cine_r6_190.h: the addresses, the check sums, the picture sizes that the unit takes, and
 * memory for the maps that belongs to nobody. */

#include <stdint.h>
#include "cine_camera.h"
#include "cine_pointer.h"

/* ---- what the user chooses, in one word, so that a change is seen at once ---- */

enum { CINE_SIZE_NORMAL, CINE_SIZE_TWICE, CINE_SIZE_FULL, CINE_SIZES_MANY };      /* full: over the whole picture */
enum { CINE_TRACE_WHITE, CINE_TRACE_GREEN, CINE_TRACE_AMBER, CINE_TRACES };       /* the colors of the trace: cine_waveform_plan.c */
enum { CINE_OPACITY_100, CINE_OPACITY_80, CINE_OPACITY_60, CINE_OPACITY_40, CINE_OPACITY_20, CINE_OPACITIES };   /* percent, of trace and background */
/* left: 0 right side, 1 left side. scale: 1 with lines and numbers. The opacity comes to it with | CINE_OPACITY(n) */
#define CINE_CHOICE_MAKE(size, left, scale, trace) ((size) | (left) << 4 | (scale) << 8 | (trace) << 12)
#define CINE_OPACITY(n) ((n) << 16)
#define CINE_CHOICE_SIZE(c)  ((c) & 15u)
#define CINE_CHOICE_LEFT(c)  ((c) >> 4 & 1u)
#define CINE_CHOICE_SCALE(c) ((c) >> 8 & 1u)
#define CINE_CHOICE_TRACE(c) ((c) >> 12 & 15u)
#define CINE_CHOICE_OPACITY(c) ((c) >> 16 & 15u)

/* ---- why there is no waveform ---- */

enum cine_why
{
    CINE_FINE,
    CINE_NOT_WANTED,
    CINE_NEXT_LIVE_VIEW,
    CINE_PHOTO,
    CINE_RAW,
    CINE_OPEN_GATE,
    CINE_DCI,
    CINE_OTHER_RATE,
    CINE_CABLE,
    CINE_HOT,
    CINE_CANON_ERROR,
    CINE_MAGNIFIED,
    CINE_COVERED,         /* a menu or a message of Canon's, only for a moment */
    CINE_CLIP_FIRST,      /* the card is too slow for the clip: until its end the memory bus belongs to it alone */
    CINE_OTHER_PICTURE,
    CINE_OTHER_SIZE,
    CINE_HDR,
    CINE_NO_POWER,
    CINE_BUSY,
    CINE_OTHER_PROGRAM,
    CINE_NO_PATCH,
    CINE_NO_ROOM,
    CINE_NO_MEMORY,
    CINE_MEMORY_TAKEN,
    CINE_NOT_STOPPED,
    CINE_NOT_CLOSED,
    CINE_NOT_OPEN,
    CINE_NO_RIGHT,
    CINE_NO_START,        /* the unit is not left alone after the opening */
    CINE_NO_MAP,
    CINE_NO_LAYER,
    CINE_WHYS
};
const char *cine_reason_text(uint32_t why);

/* ---- the opening: written by the hook on core 1, read by everybody ---- */

enum
{
    CINE_LOG_MODE, CINE_LOG_WIDTH, CINE_LOG_HEIGHT,
    CINE_LOG_P10, CINE_LOG_P14, CINE_LOG_P18, CINE_LOG_P1C,
    CINE_LOG_POWER,                                   /* four words: units 8, 3, 9, 4 */
    CINE_LOG_CLEARED = CINE_LOG_POWER + 4,          /* handler, cores, receiver */
    CINE_LOG_FINISHED = CINE_LOG_CLEARED + 3,
    CINE_LOG_SET = CINE_LOG_FINISHED + 3, CINE_LOG_RIGHT,
    CINE_LOG_WORDS
};

struct cine_opening
{
    uint32_t wanted;        /* written by the task: the hook may say yes */
    uint32_t asked;         /* number of the live view that Canon prepares */
    uint32_t given;         /* and of the last one that got the unit */
    uint32_t answered;      /* the same as asked, when the words below belong to it */
    uint32_t why;           /* enum cine_why */
    uint32_t condition;     /* which one failed, 1 for the first of the table; 0: none */
    uint32_t value;         /* and what stood there */
    uint32_t parameters;    /* where Canon's parameters of this live view are */
    uint32_t core;          /* on which core the hook was, for the log */
    uint32_t log[CINE_LOG_WORDS];
};
extern struct cine_opening cine_opening;

/* ---- what the unit and its display layer get ---- */

struct cine_plan
{
    uint32_t area[8];       /* 0, 0, size that goes in, size that is counted, kind of diagram, cells in a line of the map */
    uint32_t color[25];     /* display, then six colors: background, one for the count 255, one for each quarter of a line of the map */
    uint32_t layer[14];
    uint32_t opacity;       /* of trace and background, 255: nothing shines through */
};
enum { CINE_LAYER_DISPLAY = 0, CINE_LAYER_LOW = 2, CINE_LAYER_HIGH = 3, CINE_LAYER_X = 8, CINE_LAYER_Y = 9,
       CINE_LAYER_COLUMNS = 10, CINE_LAYER_LINES = 11, CINE_LAYER_LARGER = 12 };
/* layer[CINE_LAYER_LARGER]: how many points a cell gets, across and down. None of them: one */
enum { CINE_TWICE_HIGH = 0x01, CINE_TWICE_WIDE = 0x02, CINE_FOUR_HIGH = 0x04, CINE_HALF_AS_WIDE = 0x20 };

/* 0: no plan for this picture or this choice */
uint32_t cine_plan_make(uint32_t choice, uint32_t width, uint32_t height, uint32_t display, struct cine_plan *plan);

/* Canon's number for the curve of the live picture. Canon Log has black and white at other levels */
enum { CINE_CURVE_LOG = 2, CINE_CURVE_LOG_3 = 5 };
uint32_t cine_picture_curve(uint32_t display);

/* cine_scale.c, every 20 ms: draws the lines and numbers, or erases them. layer: of the plan, 0: none are wanted. curve: of the picture */
void cine_scale_step(const uint32_t *layer, uint32_t curve);

/* ---- the steps ---- */

enum { CINE_CLOSED, CINE_SETTLING, CINE_LEAVING, CINE_READY, CINE_COUNTING, CINE_STOPPING, CINE_LOST };

struct cine_waveform_state
{
    uint32_t state, since;      /* since: ticks */
    uint32_t opening;           /* number of the opening that these words belong to */
    uint32_t why;               /* fault of the unit, until the next good map */
    uint32_t tries;             /* faults since the last time that all was good */
    uint32_t pictures, place;   /* looks since the start that found a new live picture, Canon's place in its ring of them */
    uint32_t clip_first;        /* this clip needs the memory for itself */
    uint32_t wait;              /* number of a picture or map */
    uint32_t left, to_stop, away;
    uint32_t choice, width, height;
    uint32_t writing, finishing, last[2];   /* maps; last: the one shown last on each display */
    uint32_t shown, hidden[2];
    uint32_t seen, quiet, maps;
    volatile uint32_t done;     /* finished maps since the start, counted by Canon's interrupt */
    struct cine_plan plan;
};
extern struct cine_waveform_state cine_waveform_state;

/* What Magic Lantern knows about the camera */
struct cine_camera { uint32_t movie, live, idle; };

/* CINE_FINE: the waveform belongs over the picture now */
uint32_t cine_view_check(const struct cine_camera *camera);
/* Every 20 ms, on core 0. show: the waveform belongs over the picture */
void cine_waveform_tick(uint32_t show, uint32_t choice);
/* 1: a clip runs, or a photo or a clip is written */
uint32_t cine_camera_is_busy(void);
/* 1: Canon has the unit open, and it is an opening of ours */
uint32_t cine_unit_is_open(void);
/* The hook asks this on Canon's task. 1: the unit opens together with this live view */
uint32_t cine_opening_decide(uint32_t parameters, uint32_t zero, uint32_t one);

/* Before the two changes. 1: Canon's program is the known one, and cine_lists is ready */
uint32_t cine_program_is_known(void);
uint32_t cine_program_difference(void);     /* for the log: where the first part begins that is another one, 0: none */
uint32_t cine_lists_make(void);
#define CINE_LISTS_WORDS 211u
extern uint32_t cine_lists[CINE_LISTS_WORDS];

#define CINE_MAPS_MANY 4u
/* 1: Canon refused it. The map is noted in cine_waveform_state.last: nobody writes into it until both displays have another one */
uint32_t cine_layer_show(struct cine_plan *plan, uint32_t map);
uint32_t cine_layer_prepare(uint32_t display, const struct cine_plan *plan);  /* its colors, before the first map. Not 0: Canon has refused it */
void cine_layer_hide(uint32_t display);

/* ---- for the task of the module and its row in the menu: cine_waveform_task.c ---- */

#define CINE_TICK_MS 20
/* Every CINE_TICK_MS, also while the row is off. choice: CINE_CHOICE_MAKE() */
void cine_waveform_step(uint32_t on, uint32_t choice);
/* cine.c: the switch as it is now. A step can take seconds, when the live view has to stop for it */
uint32_t cine_row_is_on(void);
/* What is in the way, enum cine_why, for the menu */
uint32_t cine_waveform_status(uint32_t on);
/* 1: the camera was looked at since the start, so the waveform comes as soon as the menu is closed */
uint32_t cine_waveform_is_checked(void);

/* ---- Canon's side: cine_canon_api.c on the camera, a camera of words in the test ---- */

struct cine_canon
{
    uint32_t (*read)(uint32_t address);
    void (*write)(uint32_t address, uint32_t value);
    uint32_t (*core)(void);
    int (*others_wait)(void);       /* no other task runs on this core from now on, interrupts do; not 0: refused, then no others_go() */
    int (*others_go)(void);
    void (*to_core)(uint32_t core);
    void (*on_done)(void (*done)(uint32_t), uint32_t argument);
    void (*area)(const uint32_t *words);
    void (*levels)(const uint32_t *words);
    void (*matrix)(uint32_t unit, const uint32_t *words);
    void (*spot)(uint32_t on, const uint32_t *edges);
    void (*line)(uint32_t line);
    void (*start)(const uint32_t *words);
    int (*color)(const uint32_t *words);
    int (*opacity)(uint32_t display, uint32_t opacity);
    int (*show)(const uint32_t *words);
    uint32_t (*hide[2])(uint32_t who, uint32_t layer, uint32_t zero, uint32_t zero_too);
    uint32_t (*unhide[2])(uint32_t who, uint32_t layer, uint32_t zero, uint32_t zero_too);
};
extern const struct cine_canon cine_canon;
uint32_t cine_core_number(void);     /* cine_core.c, for .core of this table */

/* ---- the sum over a part of Canon's program or of the memory: cine_crc.c. It begins with 0xFFFFFFFF ---- */

uint32_t cine_crc32_word_add(uint32_t crc, uint32_t word);
uint32_t cine_crc32_byte_add(uint32_t crc, uint32_t byte);

#endif /* _cine_waveform_h_ */
