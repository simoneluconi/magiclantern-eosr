/* The unit of the chip that counts a waveform: each call for it, and the steps from the live view to the map on the display and back. See cine_waveform.h.
 *
 * Canon opens the unit only together with the live view, and closes it with the live view. In between it is ours. A call for a closed
 * unit stops the camera, and so does an address without the right to write; both are asked directly before each call, on the core on
 * which Canon closes the unit, while no other task may run there. So nothing of Canon's comes between the question and the call. The
 * interrupts stay on: the longest call, for the area, took more than 50 microseconds on the EOS R5.
 *
 * Nothing here waits. What needs time is a state, each with a limit, and every "no" is asked again: at the next live view, or after a
 * pause of 2, 5 and then 10 seconds. */
#include "cine_waveform_inside.h"

struct cine_waveform_state cine_waveform_state;

/* ---- a call for the unit ---- */

#define UNIT_CORE 1u    /* Canon's task that opens and closes the unit is bound to it */
#define HOME_CORE 0u
#define MATRIX_UNIT 0x0B000000u
#define MAPS CINE_MAPS_MANY
#define NONE MAPS

/* Is the waveform unit open? Says one bit in Canon's state of the display path. 1: yes, but Canon may have opened it for somebody else, see
 * unit_is_owned(). */
static uint32_t unit_is_open(void)
{
    return word(CINE_PATH + 8u) >> 25 & 1u;
}

/* Has the unit the right to write into the memory of the maps now? Canon has loaded its lists of memory users for the live view, and the unit is
 * in them. 1: yes. Without the right Canon stops the camera at the first write. */
static uint32_t unit_may_write(void)
{
    return word(CINE_MEMORY_SET) == 1u && byte(CINE_MEMORY_RIGHT) == 1u;
}

/* The number of the last live view for which the hook said yes. The hook runs on the other core, so the word is read with care for the order. */
static uint32_t last_opening(void)
{
    return __atomic_load_n(&cine_opening.given, __ATOMIC_ACQUIRE);
}

/* Good for a decision, never alone for a call: Canon can close the unit at any moment */
static uint32_t unit_is_owned(void)
{
    const uint32_t open = unit_is_open();
    BARRIER();  /* the number after the look at the unit: the hook writes it before Canon opens the unit */
    return open && last_opening() == cine_waveform_state.opening;
}

/* Has Canon the unit open, and is it an opening of ours? */
uint32_t cine_unit_is_open(void)
{
    return unit_is_owned();
}

/* Our task goes to the core on which Canon opens and closes the unit. Every call for the unit is made there. move_to_home_core() has to follow. */
static void move_to_unit_core(void)
{
    cine_canon.to_core(UNIT_CORE);
}

/* Our task goes back to its own core. When that did not work, "away" is set, and read_live_view() tries it again at the next tick. */
static void move_to_home_core(void)
{
    cine_canon.to_core(HOME_CORE);
    cine_waveform_state.away = cine_canon.core() != HOME_CORE;
}

/* On the right core while no other task runs (others_wait): the unit is open, and stays so until others_go */
static uint32_t check_unit_held(void)
{
    return cine_canon.core() == UNIT_CORE && unit_is_owned();
}

enum { TELL_WHOM, TELL_AREA, TELL_LEVELS, TELL_MATRIX, TELL_NO_SPOT, TELL_NO_LINE, TELL_MAP, TELL_STOP };

/* Canon's interrupt calls it at the end of each map */
static void count_map(uint32_t argument)
{
    (void)argument;
    cine_waveform_state.done++;
}

/* The call itself, one for each thing that the unit has to know. Only call_unit_checked() may come here, because a call for a closed unit stops
 * the camera.
 * what: one of TELL_WHOM to TELL_STOP. words: the numbers for it, 0 where there are none. */
static void call_unit(uint32_t what, const uint32_t *words)
{
    switch (what)
    {
        case TELL_WHOM:
            cine_canon.on_done(count_map, 0);
            break;
        case TELL_AREA:
            cine_canon.area(words);
            break;
        case TELL_LEVELS:
            cine_canon.levels(words);
            break;
        case TELL_MATRIX:
            cine_canon.matrix(MATRIX_UNIT, words);
            break;
        case TELL_NO_SPOT:
            cine_canon.spot(0, 0);
            break;
        case TELL_NO_LINE:
            cine_canon.line(0);
            break;
        default:
            cine_canon.start(words); /* a map, or nothing */
            break;
    }
}

/* Width or height of the live picture. Canon has it in strips: first, each between, last, number of the last */
static uint32_t live_picture_size(uint32_t at)
{
    const uint32_t last = word(at + 12u);
    return word(at + 8u) + (last ? word(at) + word(at + 4u) * (last - 1u) : 0);
}

/* Has the live picture still the size of the plan? Canon can change it after this tick has looked, and with an area for another width it stops the camera */
static uint32_t picture_is_planned(void)
{
    return live_picture_size(CINE_PICTURE_NOW) == cine_waveform_state.plan.area[2] && live_picture_size(CINE_PICTURE_NOW + 16u) == cine_waveform_state.plan.area[3];
}

/* The question and one call in one piece, between move_to_unit_core() and move_to_home_core(). Only one, so that Canon's tasks wait no longer than that.
 * 0: not called */
static uint32_t call_unit_checked(uint32_t what, const uint32_t *words)
{
    if (cine_canon.others_wait())
        return 0;
    const uint32_t good = check_unit_held() && ((what != TELL_AREA && what != TELL_MAP) || picture_is_planned()) && (what != TELL_MAP || unit_may_write());
    if (good)
        call_unit(what, words);
    cine_canon.others_go();
    return good;
}

/* ---- looking ---- */

struct live { uint32_t open, joined, input, right, width, height; };

/* Notes when Canon has gone on to the next place in its ring of live pictures. One picture at most for each look, so the number is never ahead of the
 * camera, also when Canon puts the ring back to its begin: it decides when something may be done */
static void count_picture(void)
{
    const uint32_t place = word(CINE_PATH);
    cine_waveform_state.pictures += place != cine_waveform_state.place;
    cine_waveform_state.place = place;
}

/* Looks at the unit and at the live view, once for each tick. All steps of this tick decide by what is found here.
 * live: gets whether the unit is open, whether the live view waits for it, whether it has an input, whether it may write, and the size of the
 * picture. */
static void read_live_view(struct live *live)
{
    if (cine_waveform_state.away)
        move_to_home_core();
    live->open = unit_is_open();
    live->joined = word(CINE_PATH + 0x58u) >> 4 & 1u;     /* the live view waits for the unit */
    live->input = word(CINE_UNIT);
    live->right = unit_may_write();
    live->width = live_picture_size(CINE_PICTURE_NOW);
    live->height = live_picture_size(CINE_PICTURE_NOW + 16u);
    count_picture();
}

/* ---- the layer of the display ---- */

/* Takes the diagram off the display. */
static void hide_layer(void)
{
    if (cine_waveform_state.shown)
        cine_layer_hide(cine_waveform_state.plan.layer[CINE_LAYER_DISPLAY]);
    cine_waveform_state.shown = 0;
}

/* 1: Canon has refused it */
static uint32_t show_layer(uint32_t map)
{
    const uint32_t display = cine_waveform_state.plan.layer[CINE_LAYER_DISPLAY];
    if (!cine_waveform_state.shown && cine_layer_prepare(display, &cine_waveform_state.plan))
        return 1;
    /* Canon can have gone to the other display meanwhile, or begun another live view. The next tick sees it */
    if (word(CINE_DISPLAY) != display || live_picture_size(CINE_PICTURE_NOW) != cine_waveform_state.width
            || live_picture_size(CINE_PICTURE_NOW + 16u) != cine_waveform_state.height || !unit_is_owned())
        return 0;
    if (cine_layer_show(&cine_waveform_state.plan, map))
        return 1;
    cine_waveform_state.why = CINE_FINE;
    cine_waveform_state.shown = 1;
    return 0;
}

/* ---- the steps ---- */

#define NO_FIRST_MAP 10u    /* ticks: the first map also waits for the next picture to begin */
#define NO_NEXT_MAP 5u
#define MAPS_SURE 100u      /* so many good maps, and the faults before them are forgotten */

/* Goes on to another state. "since" counts the ticks in it from 0. */
static void enter_state(uint32_t state)
{
    cine_waveform_state.state = state;
    cine_waveform_state.since = 0;
}

/* Goes on to another state in which two live pictures have to pass first, see two_pictures_passed(). */
static void enter_state_and_wait(uint32_t state)
{
    cine_waveform_state.wait = cine_waveform_state.pictures;
    enter_state(state);
}

/* Have two live pictures passed since enter_state_and_wait()? Then nothing from before is still under way in the unit. 1: yes. */
static uint32_t two_pictures_passed(void)
{
    return cine_waveform_state.pictures - cine_waveform_state.wait >= 2u;
}

/* No address any more. The picture at work may still be written: two pictures later all is quiet */
static void stop_unit(void)
{
    static const uint32_t nothing[6];
    move_to_unit_core();
    const uint32_t told = call_unit_checked(TELL_STOP, nothing);
    move_to_home_core();
    cine_waveform_state.to_stop = !told && unit_is_owned();
    count_picture();    /* one that began before the stop is none of the two */
}

/* Something did not work: the unit is stopped, the diagram goes, and after a pause it is tried again.
 * why: the reason for the user, enum cine_why. When Canon has just closed the unit, it is no fault, and nothing is noted. */
static void note_fault(uint32_t why)
{
    if (!unit_is_owned())
        return;     /* Canon has closed the unit, which is no fault: the next tick sees it */
    if (cine_waveform_state.state == CINE_COUNTING)
    {
        stop_unit();
        hide_layer();
    }
    cine_waveform_state.why = why;
    cine_waveform_state.tries++;
    enter_state(CINE_LOST);
}

/* State CINE_LOST: waits 2 seconds after the first fault, 5 after the second and 10 after each further one, then begins again. */
static void retry_after_fault(void)
{
    if (cine_waveform_state.since >= (cine_waveform_state.tries <= 1u ? 2u : cine_waveform_state.tries == 2u ? 5u : 10u) * SECOND)
        enter_state_and_wait(CINE_SETTLING);
}

/* Takes back the 1 in Canon's parameters: from then on the live view does not wait for the unit, and a late map cannot hold it up */
static uint32_t release_live_view(void)
{
    const uint32_t parameters = word(CINE_PARAMETERS);
    if (parameters != cine_opening.parameters || !cine_pointer_is_valid(parameters, PARAMETERS_BYTES))
        return 0;
    const uint32_t enabled = word(parameters + ENABLED);
    if (enabled == 1u)
    {
        move_to_unit_core();
        const uint32_t alone = !cine_canon.others_wait();
        /* not the 1 of a newer opening: Canon prepares a live view on this core too */
        if (alone && check_unit_held() && cine_opening.asked == cine_waveform_state.opening && word(CINE_PARAMETERS) == parameters
                && word(parameters + ENABLED) == 1u)
        {
            cine_canon.write(parameters + ENABLED, 0);
            cine_waveform_state.left = 1;
        }
        if (alone)
            cine_canon.others_go();
        move_to_home_core();
    }
    return enabled <= 1u && cine_waveform_state.left;     /* 0 is right only when it was our own */
}

/* Canon's own first setting has to pass before our 1 is taken back, or that picture would never be complete */
static void wait_for_start(const struct live *live)
{
    if (live->joined || live->input)
        cine_waveform_state.wait = cine_waveform_state.pictures;
    if (two_pictures_passed())
    {
        if (release_live_view())
            enter_state_and_wait(CINE_LEAVING);
        else
            note_fault(CINE_NO_START);
    }
    else if (cine_waveform_state.since > SECOND)
        note_fault(CINE_NO_START);
}

/* State CINE_LEAVING: the live view shall let go of the unit. After two pictures the unit gets our function count_map() for its interrupt, and is
 * ready to count. When Canon still uses the unit, or no pictures come for a second, it is a fault. */
static void take_over_unit(const struct live *live)
{
    if (live->joined || live->input)
        note_fault(CINE_NO_START);
    else if (two_pictures_passed())
    {
        move_to_unit_core();
        const uint32_t told = call_unit_checked(TELL_WHOM, 0);
        move_to_home_core();
        if (told)
            enter_state(CINE_READY);
    }
    else if (cine_waveform_state.since > SECOND)
        note_fault(CINE_NO_START);
}

/* Y, Cb, Cr to red, green, blue by BT.709. 0x1000 is 1, a negative factor is 0x8000 less its amount */
static const uint32_t matrix[13] = {
    0, 0, 0x3FFu, 0,
    0x1000u, 0,       0x1932u,
    0x1000u, 0x7D01u, 0x7883u,
    0x1000u, 0x1DB1u, 0,
};

/* Tells the unit what to count: the area, all levels, the colors, and no square and no line of an earlier user. In one go on the unit's core. 1: all
 * calls were made. 0: one was not, because Canon has closed the unit. */
static uint32_t configure_unit(void)
{
    static const uint32_t all_levels[2];
    move_to_unit_core();
    /* The matrix after the levels: that call loads the one of BT.601 */
    const uint32_t all = call_unit_checked(TELL_AREA, cine_waveform_state.plan.area) && call_unit_checked(TELL_LEVELS, all_levels)
        && call_unit_checked(TELL_MATRIX, matrix) && call_unit_checked(TELL_NO_SPOT, 0) && call_unit_checked(TELL_NO_LINE, 0);
    move_to_home_core();
    return all;
}

/* The next pictures go into the map behind cine_waveform_state.writing, but never into one that can still be on a display */
static uint32_t count_into_next_map(void)
{
    uint32_t map = (cine_waveform_state.writing + 1u) % MAPS;
    while (map == cine_waveform_state.last[0] || map == cine_waveform_state.last[1])
        map = (map + 1u) % MAPS;
    const uint32_t block[6] = { cine_waveform_state.plan.area[7], 0, MAP_LOW(map), MAP_HIGH, 0, 0 };
    move_to_unit_core();
    const uint32_t told = call_unit_checked(TELL_MAP, block);
    move_to_home_core();
    if (told)
    {
        cine_waveform_state.writing = map;
        cine_waveform_state.to_stop = 0;
    }
    return told;
}

/* State CINE_READY, and a diagram is wanted: makes the plan for it, sets the unit up and gives it the first map.
 * choice: what the user has chosen. live: what this tick has found. */
static void begin_counting(uint32_t choice, const struct live *live)
{
    if (live->joined || live->input)    /* Canon uses the unit again: wait until it is free */
    {
        enter_state_and_wait(CINE_SETTLING);
        return;
    }
    const uint32_t display = word(CINE_DISPLAY);
    if (!live->right)
        note_fault(CINE_NO_RIGHT);
    else if (!cine_plan_make(choice, live->width, live->height, display, &cine_waveform_state.plan))
        note_fault(CINE_OTHER_SIZE);
    else
    {
        cine_waveform_state.choice = choice;
        cine_waveform_state.width = live->width;
        cine_waveform_state.height = live->height;
        if (!configure_unit())
            return;
        cine_waveform_state.writing = cine_waveform_state.last[display];
        if (!count_into_next_map())
        {
            if (picture_is_planned())   /* or the next tick makes another plan */
                note_fault(CINE_NO_RIGHT);
            return;
        }
        cine_waveform_state.finishing = NONE;
        cine_waveform_state.maps = cine_waveform_state.quiet = 0;
        cine_waveform_state.seen = cine_waveform_state.done;
        cine_waveform_state.wait = cine_waveform_state.seen + 2u;   /* the first picture may have begun before the address */
        enter_state(CINE_COUNTING);
    }
}

/* Do the maps still come? Call it once for each tick while the unit counts.
 * now: number of finished maps so far. Returns 1: no new one for too long, the unit counts nothing. The first map may take longer than the others. */
static uint32_t watch_maps(uint32_t now)
{
    cine_waveform_state.quiet = now == cine_waveform_state.seen ? cine_waveform_state.quiet + 1u : 0;
    cine_waveform_state.seen = now;
    return cine_waveform_state.quiet >= (cine_waveform_state.maps ? NO_NEXT_MAP : NO_FIRST_MAP);
}

/* Another choice, picture or display: the unit is stopped and set up anew */
static uint32_t setup_has_changed(uint32_t choice, const struct live *live)
{
    return choice != cine_waveform_state.choice || live->width != cine_waveform_state.width || live->height != cine_waveform_state.height
        || word(CINE_DISPLAY) != cine_waveform_state.plan.layer[CINE_LAYER_DISPLAY];
}

/* State CINE_COUNTING: when a map is finished, the unit gets the next one, and one look later the old one goes on the display.
 * When the user has chosen something else, or the diagram has to go, the unit is stopped here.
 * show: the unit's diagram belongs over the picture. choice: what the user has chosen. live: what this tick has found. */
static void show_next_map(uint32_t show, uint32_t choice, const struct live *live)
{
    if (!show || setup_has_changed(choice, live))
    {
        stop_unit();
        hide_layer();
        enter_state_and_wait(CINE_STOPPING);
        return;
    }
    if (!live->right)
    {
        note_fault(CINE_NO_RIGHT);
        return;
    }
    const uint32_t now = cine_waveform_state.done;    /* once: the interrupt counts on */
    if (watch_maps(now))
    {
        note_fault(CINE_NO_MAP);
        return;
    }
    if ((int32_t)(now - cine_waveform_state.wait) < 0)
        return;
    if (cine_waveform_state.finishing == NONE)
    {
        /* the picture at work still goes into the old map, so that one is finished one end later */
        const uint32_t at_work = cine_waveform_state.writing;
        if (!count_into_next_map())
        {
            if (picture_is_planned())   /* or the next tick stops the unit and makes another plan */
                note_fault(CINE_NO_RIGHT);
            return;
        }
        cine_waveform_state.finishing = at_work;
        cine_waveform_state.wait = cine_waveform_state.done + 1u;
        return;
    }
    const uint32_t map = cine_waveform_state.finishing;
    cine_waveform_state.finishing = NONE;
    if (++cine_waveform_state.maps >= MAPS_SURE)
        cine_waveform_state.tries = 0;
    if (show_layer(map))
        note_fault(CINE_NO_LAYER);
}

/* 1: the unit is closed, or it is another opening than at the last tick. Nothing of the old one counts then */
static uint32_t reset_if_reopened(const struct live *live)
{
    BARRIER();
    const uint32_t opening = last_opening();
    if (live->open && opening == cine_waveform_state.opening)
        return 0;
    cine_waveform_state.opening = opening;
    cine_waveform_state.to_stop = 0;
    if (cine_waveform_state.state != CINE_CLOSED)
    {
        hide_layer();
        cine_waveform_state.why = CINE_FINE;
        cine_waveform_state.tries = cine_waveform_state.left = 0;
        enter_state(CINE_CLOSED);
    }
    return 1;
}

/* One step of the waveform. It never waits: what needs time is a state, and the next tick goes on.
 * show: the diagram belongs over the picture now. choice: its size, side and colors.
 * The way: CLOSED, SETTLING (Canon's first setting passes), LEAVING (the live view lets go of the unit), READY, COUNTING, STOPPING and back to
 * READY. LOST after a fault. */
void cine_waveform_tick(uint32_t show, uint32_t choice)
{
    struct live live;
    read_live_view(&live);
    if (reset_if_reopened(&live))
        return;
    if (cine_waveform_state.to_stop)      /* a stop that did not reach the unit: again, and who waits for two pictures begins anew */
    {
        stop_unit();
        cine_waveform_state.wait = cine_waveform_state.pictures;
    }
    cine_waveform_state.since++;
    switch (cine_waveform_state.state)
    {
        case CINE_CLOSED:
            enter_state_and_wait(CINE_SETTLING);     /* Canon has opened the unit since the last tick */
            break;
        case CINE_SETTLING:
            wait_for_start(&live);
            break;
        case CINE_LEAVING:
            take_over_unit(&live);
            break;
        case CINE_READY:
            if (show)
                begin_counting(choice, &live);
            else    /* open, but out of Canon's way. A fault from before is over */
                cine_waveform_state.why = CINE_FINE;
            break;
        case CINE_COUNTING:
            show_next_map(show, choice, &live);
            break;
        case CINE_STOPPING:
            if (two_pictures_passed())
                enter_state(CINE_READY);
            else if (cine_waveform_state.since > SECOND)
                note_fault(CINE_NO_START);
            break;
        default:
            retry_after_fault();
            break;
    }
}
