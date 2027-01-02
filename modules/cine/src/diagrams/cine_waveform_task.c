/* What the task of the module does every 20 ms: is all as the waveform needs it, when do the changes go into Canon's program and out of it, and when
 * does the unit draw. See cine_waveform.h.
 *
 * The unit opens only together with a live view. A menu holds that off, so there the three patches go in and out, and nothing has to be stopped. Only
 * when the menu was closed before they were in, or another feature comes and they are not out yet, the live view is stopped for a moment.
 *
 * While the row is off nothing is changed in Canon's program, nothing is opened and no memory is taken. The same as long as RAW video, open gate or 4K
 * DCI is on: Magic Lantern has the memory for them, and the waveform comes back by itself when they are off again. */
#include "dryos.h"
#include "module.h"
#include "config.h"
#include "property.h"
#include "lens.h"
#include "mem.h"
#include "timer.h"
#include "cine_ml.h"
#include "cine_waveform_inside.h"
#include "cine_hooks.h"
#include "cine_log.h"

#define HELD_MS 500         /* so long a menu has held the live view off before something is changed: nothing of the old one is at work then */
#define TRIES 3             /* openings in a row that fail, then it gives up until the row is switched on again */
#define FREE_MS 500         /* so long nothing is in the way before the live view is stopped for the patches */
#define NO_ANSWER_MS 1500   /* and so long, with the patches in, for the unit to open by itself */
#define FIRST_MAP_MS 10000  /* so long an open unit has for its first map */
#define SURE_MS 10000       /* and after so long with maps an opening was good */
#define TELL_MS 1000        /* so long it waits with a message */
#define LEAST_FREE (2304 * 1024)    /* bytes: 2 MB for others, and what the patches take */

/* modules/dci4k: 1 while 4096 x 2160 is what gets recorded. modules/crmraw: 1 while it records RAW video. 0 without these modules */
extern WEAK_FUNC(ret_0) int dci4k_active(void);
extern WEAK_FUNC(ret_0) int crmraw_busy(void);

static int since(int ms) { return (int)(get_ms_clock() - ms); }

/* ---- what is in the way ---- */

static int is_on(const char *setting)
{
    const struct config_var *var = module_get_config_var(setting);
    return var && *var->value;
}

/* 4K DCI is at work, or begins at the next stop of the live view: it says so itself only when its own patches are in */
static int is_dci_on(void)
{
    return dci4k_active() || (is_on("dci4k.on") && video_mode_size_code == 5 && (video_mode_fps_x100 == 5000 || video_mode_fps_x100 == 5994));
}

/* A feature for which the waveform gives its memory and its patches back. RAW video needs the memory. The live picture of open gate has more lines, and a
 * size that the unit does not know stops the camera: cine_opening_decide() refuses it too. With 4K DCI nobody has tried the waveform yet */
static uint32_t feature_first(void)
{
    return is_on("crmraw.on") ? CINE_RAW : is_on("opengate.mode") ? CINE_OPEN_GATE : is_dci_on() ? CINE_DCI : CINE_FINE;
}

/* Is it known already that the next live view has a size that the unit cannot take? cine_waveform_open_driver.c reads the same words in the hook */
static uint32_t next_size_is_other(void)
{
    const uint32_t record = word(CINE_PICTURE), width = cine_pointer_is_valid(record, 0xE8u) ? word(record + 0xE0u) : 0;
    return width && !cine_picture_counted_width(width, word(record + 0xE4u));
}

/* What the user has to change before a waveform can come. HDMI: the diagram is made for the rear screen and the viewfinder only */
static uint32_t lasting_obstacle(void)
{
    const uint32_t feature = feature_first();
    return !is_movie_mode() ? CINE_PHOTO : feature ? feature : video_mode_fps < 24 || video_mode_fps > 60 ? CINE_OTHER_RATE
        : cine_has_external_display() ? CINE_CABLE : next_size_is_other() ? CINE_OTHER_SIZE : CINE_FINE;
}

/* What speaks against the diagram over the picture now. A clip is no obstacle: cine_view_check() knows when one is too much */
static uint32_t obstacle(void)
{
    const uint32_t lasting = lasting_obstacle();
    if (lasting)
        return lasting;
    if (gui_menu_shown() || CURRENT_GUI_MODE)
        return CINE_COVERED;
    const struct cine_camera camera = { .movie = 1, .live = lv != 0, .idle = lv && liveview_display_idle() };
    return cine_view_check(&camera);
}

static int is_busy(void) { return RECORDING || crmraw_busy() || cine_camera_is_busy(); }

/* ---- the memory of the maps: does Canon use it? ---- */

#define BLOCK 0x2000u
static uint32_t sums[80];

/* Looks at all of it once. first: only notes the sums. 1: something has changed since the last look */
static int memory_has_changed(int first)
{
    static const uint32_t watched[2] = CINE_MEMORY;
    int changed = 0;
    for (uint32_t at = watched[0], n = 0; at < watched[1] && n < LENGTH(sums); at += BLOCK, n++)
    {
        uint32_t sum = 0xFFFFFFFF;
        for (uint32_t i = 0; i < BLOCK; i += 4)
            sum = cine_crc32_word_add(sum, word(at + i));
        if (!first && sum != sums[n] && !changed++)
            cine_log_write("the memory of the maps has changed, first at %x", at);
        sums[n] = sum;
        if (n % 8 == 7)
            msleep(10);
    }
    return changed != 0;
}

#define WATCH_MS 5000
static int check_begun, checked;            /* the camera is as we know it: found out once, not again for each On */
static uint32_t check_failed;               /* why not. The next On looks again */

/* Is Canon's program the known one, and does nobody use the memory of the maps for 5 seconds of live view? Only reads, so also while the row is off: then
 * the waveform is there as soon as the menu is closed. A menu interrupts it, but what is written meanwhile is seen after it */
static void check_step(void)
{
    static int last, watched_ms;
    if (checked || check_failed)
        return;
    if (is_busy() || obstacle())
        last = 0;
    else if (!check_begun)
    {
        check_failed = cine_canon_is_known() ? CINE_FINE : CINE_OTHER_PROGRAM;
        check_begun = !check_failed;
        last = watched_ms = 0;
        if (check_failed)
            cine_log_write("Canon's program is not the known one, first at %x", cine_program_difference());
        else
            memory_has_changed(1);
    }
    else if (!last || since(last) >= 250)
    {
        watched_ms += last ? since(last) : 0;
        last = get_ms_clock() | 1;
        check_failed = memory_has_changed(0) ? CINE_MEMORY_TAKEN : CINE_FINE;
        checked = watched_ms >= WATCH_MS && !check_failed;
        if (checked)
            cine_log_write("Canon's program is the known one, the memory of the maps is free");
    }
}

/* ---- the patches ---- */

static int patched, tries;

/* One step of the unit, and of the lines over what is seen now. They also go when the unit is closed */
static void move_diagram_on(uint32_t show, uint32_t choice)
{
    const struct cine_waveform_state *const now = &cine_waveform_state;
    const uint32_t *const layer = now->plan.layer;
    if (patched)
        cine_waveform_tick(show, choice);
    const uint32_t wanted = patched && now->shown && CINE_CHOICE_SCALE(now->choice);
    cine_scale_step(wanted ? layer : 0, wanted ? cine_picture_curve(layer[CINE_LAYER_DISPLAY]) : 0);
}

static uint32_t gave_up;                    /* why, until the row is switched on again */
static int held_since;

/* Does a menu hold the live view off for so long? */
static int is_held_for(int ms)
{
    if (!cine_hooks_live_view_is_held())
        held_since = 0;
    else if (!held_since)
        held_since = get_ms_clock() | 1;
    return held_since && since(held_since) >= ms;
}

static int unit_is_closed(void) { return !cine_unit_is_open() && !word(CINE_UNIT + 0x20u) && !word(CINE_MAP_RECEIVER); }

static void log_change(const char *what, uint32_t why)
{
    cine_log_write("3 patches %s: %s", what, why ? cine_reason_text(why) : "done");
    if (cine_refused.step)
        cine_log_write("refused: step %d, error %x, at %x", cine_refused.step, cine_refused.error, cine_refused.address);
    cine_refused.step = 0;
}

/* The user, another feature or the switch of the camera can be quicker than we are. The settings as they are now, not at the begin of the step */
static int opening_is_called_off(void) { return ml_shutdown_requested || !cine_row_is_on() || lasting_obstacle(); }

/* CINE_NEXT_LIVE_VIEW: not now, but the next try can be good. CINE_NOT_WANTED: called off */
static uint32_t put_patches_in(void)
{
    /* The look at the camera can be long ago. After an opening the maps are ours, then this tells nothing */
    if (!cine_opening.given && memory_has_changed(0))
        return check_failed = CINE_MEMORY_TAKEN;
    if (opening_is_called_off())            /* that look took 100 ms */
        return CINE_NOT_WANTED;
    if (GetFreeMemForAllocateMemory() < LEAST_FREE)
        return CINE_NO_MEMORY;
    const uint32_t why = cine_hooks_waveform_apply();
    patched = !why;
    held_since = 0;                         /* the next try after half a second */
    log_change("in", why);
    return why;
}

/* The same answers */
static uint32_t take_patches_out(void)
{
    const uint32_t why = unit_is_closed() ? cine_hooks_waveform_remove() : CINE_NOT_CLOSED;
    patched = why != CINE_FINE;
    held_since = 0;
    log_change("out", why);
    return why;
}

static volatile int stop_is_over;
static int is_stop_over(void) { return stop_is_over; }

static int cuts;                            /* stops in a row that a key has ended too early */

static int waits_since;                     /* the live view is free, and the waveform is not there */
static int waits_for(int ms) { return waits_since && since(waits_since) >= ms; }

static int removal_is_called_off(void) { return ml_shutdown_requested || !feature_first(); }

/* When no menu has held the live view off long enough: it stops for a moment, as Magic Lantern's own features do it.
 * work: what is done then. is_called_off: is it no longer wanted? Returns the answer of work, CINE_NOT_STOPPED, or CINE_NOT_WANTED: called off.
 * A key, as the shutter button, ends Canon's menu mode and the stop with it. Then there is nothing to wait for any more: the next step asks anew */
static uint32_t work_in_a_stop(uint32_t (*work)(void), int (*is_called_off)(void), uint32_t choice)
{
    uint32_t why = CINE_NOT_STOPPED;
    int stopped_at = 0;
    stop_is_over = held_since = 0;
    if (lv_stop_request("cine", is_stop_over, 4000))
        for (int start = get_ms_clock(); (why == CINE_NOT_STOPPED || why == CINE_NEXT_LIVE_VIEW) && since(start) < 8000; msleep(CINE_TICK_MS))
        {
            move_diagram_on(0, choice);     /* the unit is let go too */
            if (is_called_off())
                why = CINE_NOT_WANTED;
            else if (is_held_for(HELD_MS))
                why = work();
            else if (!lv)
                stopped_at = stopped_at ? stopped_at : (int)get_ms_clock() | 1;
            else if (stopped_at && !CURRENT_GUI_MODE)
            {
                cuts++;
                cine_log_write("the live view was back after %d ms, too early for the patches", since(stopped_at));
                msleep(100);                /* Magic Lantern looks every 50 ms. When it sees this itself, it does not end a mode that the key has begun */
                break;
            }
        }
    /* The hook asks when the live view comes back. Until then the user can still change a setting */
    for (int start = get_ms_clock();; msleep(CINE_TICK_MS))
    {
        cine_opening.wanted = patched && !why && !is_called_off();
        stop_is_over = 1;
        if ((lv && !CURRENT_GUI_MODE) || ml_shutdown_requested || since(start) >= 5000)
            break;
    }
    waits_since = 0;
    return why;
}

/* With the patches in, the live view only has to open anew */
static uint32_t make_ready_to_open(void) { return patched ? CINE_FINE : put_patches_in(); }

/* ---- one step ---- */

/* Another stop helps only when the live view was not asked, or something was in the way that goes away by itself */
static int is_worth_a_stop(void)
{
    const uint32_t why = cine_opening.why;
    return cine_opening.answered == cine_opening.given || why == CINE_NOT_WANTED || why == CINE_BUSY || why == CINE_HOT || why == CINE_CANON_ERROR
        || why == CINE_MAGNIFIED;
}

/* Why is the waveform not there, though nothing is in its way? */
static uint32_t what_is_wrong(void)
{
    return cine_unit_is_open() ? cine_waveform_state.why : cine_opening.answered != cine_opening.given ? cine_opening.why : patched ? CINE_NOT_OPEN : CINE_FINE;
}

static void give_up(uint32_t why)
{
    cine_log_write("gives up: %s", cine_reason_text(why));
    gave_up = why;
}

/* On: the patches go in as soon as a menu holds the live view off, and the unit opens when the menu closes */
static void open_step(uint32_t choice)
{
    const uint32_t lasting = lasting_obstacle();
    const int open = cine_unit_is_open(), held = is_held_for(HELD_MS), in_menu = !patched && !lasting && held;
    /* A setting changes in a menu, so this is right before the next live view asks. A size that comes later meets the hook's own list of sizes */
    cine_opening.wanted = patched && !lasting;
    uint32_t why = patched && held && !unit_is_closed() ? CINE_NOT_CLOSED : check_failed;
    if (!why)
    {
        if (!checked || is_busy() || (patched && !open && !is_worth_a_stop()))
            return;
        if (!in_menu && (obstacle() || cuts >= TRIES || !waits_for(open ? FIRST_MAP_MS : patched ? NO_ANSWER_MS : FREE_MS)))
            return;
        if (tries == TRIES)
            why = patched && what_is_wrong() ? what_is_wrong() : CINE_NOT_STOPPED;
        else
        {
            const int cuts_before = cuts;
            tries++;
            why = in_menu ? put_patches_in() : work_in_a_stop(make_ready_to_open, opening_is_called_off, choice);
            if (why == CINE_NOT_WANTED || cuts != cuts_before)
                tries--;                    /* it was no failure */
            if (why == CINE_NOT_WANTED || why == CINE_NOT_STOPPED || why == CINE_NEXT_LIVE_VIEW)
                return;                     /* the next try can be good */
        }
    }
    if (why)
        give_up(why);
}

/* Off, given up, or another feature comes first: the patches go out as soon as a menu holds the live view off. Until then the hook opens nothing, so the
 * picture need not stop for that. Only for a feature that wants the memory it stops, when its menu was closed too early */
static int removal_stops;                   /* for this feature */
static void put_back_step(uint32_t feature, uint32_t choice)
{
    static int removals;                    /* in this menu */
    cine_opening.wanted = 0;
    if (!cine_hooks_live_view_is_held())
        removals = 0;
    if (patched && removals < 2 * TRIES && is_held_for(HELD_MS) && !is_busy())
    {
        removals++;
        take_patches_out();
    }
    if (patched && feature && removal_stops < TRIES && waits_for(FREE_MS))
    {
        removal_stops++;
        work_in_a_stop(take_patches_out, removal_is_called_off, choice);
    }
}

static uint32_t told;                       /* on the screen last. Each reason once, until the waveform was there */
static int box_is_there;

/* Why nothing comes. As long as all goes well there is no text over the picture */
static void tell_step(void)
{
    const uint32_t lasting = gave_up ? gave_up : lasting_obstacle();
    const uint32_t why = lasting ? lasting : cuts >= TRIES ? CINE_NOT_STOPPED : patched && !cine_unit_is_open() && !is_worth_a_stop() ? what_is_wrong() : CINE_FINE;
    if (cine_waveform_state.shown)
        told = 0;
    else if (why && why != told && waits_for(TELL_MS))
    {
        told = why;
        box_is_there = 1;
        NotifyBox(3000, "HW Waveform:\n%s", cine_reason_text(why));
    }
}

/* One line for each change, at most 20 in a minute */
static void log_step(uint32_t on)
{
    static uint32_t opening, last = CINE_WHYS + 2;
    static int lines, minute_at;
    if (since(minute_at) >= 60000)
    {
        minute_at = get_ms_clock();
        lines = 0;
    }
    if (cine_opening.answered != opening && lines < 20)
    {
        const uint32_t *const w = cine_opening.log;
        opening = cine_opening.answered;
        lines++;
        cine_log_write("live view %d: %s, condition %d, value %x, core %d, mode %d, picture %d x %d, parameters %x %x %x %x, power %x %x %x %x, "
                       "interrupts %x %x %x, %x %x %x, memory %x %x", opening, cine_opening.given == opening ? "the unit opens" : cine_reason_text(cine_opening.why),
            cine_opening.condition, cine_opening.value, cine_opening.core, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11], w[12],
            w[13], w[14], w[15], w[16], w[17], w[18]);
    }
    const uint32_t why = !on ? CINE_NOT_WANTED : cine_waveform_state.shown ? CINE_WHYS + word(CINE_DISPLAY) % 2u : gave_up ? gave_up : obstacle() ? obstacle()
        : what_is_wrong();
    if (why == last || lines >= 20)
        return;
    last = why;
    lines++;
    cine_log_write("%s", why == CINE_WHYS ? "the waveform is on the rear screen" : why > CINE_WHYS ? "the waveform is in the viewfinder"
        : why ? cine_reason_text(why) : "nothing is in the way");
}

/* One step of everything. on, choice: the settings as they are now */
void cine_waveform_step(uint32_t on, uint32_t choice)
{
    static uint32_t was_on, last_feature;
    static int shown_at;
    /* It counts while the row is off too, so the patches go in at once. And a menu needs no stop: after it a new one may come */
    if (is_held_for(0) || cine_waveform_state.shown || on != was_on)
        cuts = 0;
    if (on != was_on)
    {
        was_on = on;
        if (check_failed)
            check_begun = checked = 0;      /* all of it again: what was written into the memory may just stand still now */
        gave_up = told = check_failed = CINE_FINE;
        tries = 0;
    }
    const int busy = is_busy();
    if (busy && box_is_there)
        NotifyBoxHide();                    /* nothing of ours over a clip */
    box_is_there &= !busy;

    const uint32_t why = obstacle(), lasting = lasting_obstacle();
    move_diagram_on(on && !gave_up && !why, choice);
    shown_at = !cine_waveform_state.shown ? 0 : shown_at ? shown_at : (int)get_ms_clock() | 1;
    if (shown_at && since(shown_at) >= SURE_MS)
        tries = 0;
    /* Something that the user has to change is told, but what goes away by itself is not */
    const int is_free = (on || patched) && lv && !gui_menu_shown() && !CURRENT_GUI_MODE && !busy && is_movie_mode() && (!why || lasting);
    waits_since = !is_free || cine_waveform_state.shown ? 0 : waits_since ? waits_since : (int)get_ms_clock() | 1;
    if (is_free && on)
        tell_step();
    log_step(on);
    check_step();
    const uint32_t feature = feature_first();
    if (feature != last_feature)
        cuts = 0;
    last_feature = feature;
    if (feature)
        tries = 0;                          /* it was no failure */
    else
        removal_stops = 0;
    if (on && !gave_up && !feature)
        open_step(choice);
    else
        put_back_step(feature, choice);
}

/* ---- for the menu ---- */

/* The reason why the row does nothing, or cannot do anything if it were on. What goes away by itself when the menu is closed is none */
uint32_t cine_waveform_status(uint32_t on)
{
    const uint32_t why = on && gave_up ? gave_up : check_failed ? check_failed : lasting_obstacle();
    return why ? why : on && patched && cine_opening.answered != cine_opening.given && !is_worth_a_stop() ? cine_opening.why : CINE_FINE;
}

uint32_t cine_waveform_is_checked(void) { return checked; }
