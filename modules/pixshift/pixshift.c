/** \file
 * pixshift for the R6 1.9.0: pixel shift photos. The sensor moves by half or whole pixels between
 * the shots of a series (4, 8 or 16), and a web page (tools/pixelshift) merges them: every pixel
 * gets its real red, green and blue, less noise, and with 8 or 16 shots about twice the real
 * detail of one photo. 16 shots measure like 8 in detail: they only have less noise.
 *
 * Started from the menu: ML waits for its own timer (the tripod stops shaking), takes the whole
 * series and puts the sensor back. Tripod, still scene, stabilizer off.
 *
 * The sensor is moved as Canon moves it to the axis of a lens: a target in the shared memory of
 * the stabilizer's controller (pixshift_r6_190.h). At most 1.5 pixels, 10 um; Canon allows 450.
 * The targets are in RAM: the camera starts with the sensor at the centre.
 */

#include <module.h>
#include <dryos.h>
#include <property.h>
#include <menu.h>
#include <bmp.h>
#include <lens.h>
#include <shoot.h>
#include <zebra.h>
#include <config.h>

#include "pixshift_r6_190.h"

/* src/debug.c: ML/LOGS/DEBUG.LOG (Debug > Debug logs) */
extern WEAK_FUNC(ret_0) int debug_log_enabled(void);
extern WEAK_FUNC(ret_0) int debug_log_line(const char * who, const char * text);

static void ps_log(const char * fmt, ...)
{
    if (ml_shutdown_requested || !debug_log_enabled()) return;
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    debug_log_line("pixshift", buf);
}

static CONFIG_INT("pixshift.shots", ps_ui, 1);
static CONFIG_INT("pixshift.timer", ps_timer, 5);       /* seconds before the first shot */

static const uint8_t ps_shots[] = { 4, 8, 16 };
#define PS_CHOICES CHOICES("4 shots, 20 MP", "8 shots, 40 MP", "16 shots, 40 MP")

/* Offsets in half pixels {x, y}. The first 4 give every pixel its red, green and blue; the next
 * 4 are the same moved by half a pixel on both axes; the last 8 fill the rest of the grid */
static const uint8_t ps_grid[16][2] =
{
    { 0, 0 }, { 2, 0 }, { 2, 2 }, { 0, 2 },
    { 1, 1 }, { 3, 1 }, { 3, 3 }, { 1, 3 },
    { 1, 0 }, { 3, 0 }, { 3, 2 }, { 1, 2 },
    { 0, 1 }, { 2, 1 }, { 2, 3 }, { 0, 3 },
};

/* ------------------------------------------------------------------------
 * the sensor (shared memory: aligned 32-bit accesses only)
 * ------------------------------------------------------------------------ */

static int ps_base_x, ps_base_y1, ps_base_y2;   /* Canon's target: the centre, or a lens axis */
static volatile int ps_moved;                   /* the sensor may be away from it */
static uint32_t ps_set_y, ps_set_x;             /* the target as ML wrote it */

/* the servo holds the sensor at its target, and nothing of Canon's moves it now */
static int ps_servo_ok(void)
{
    return (PS_RD(PS_LOOP_A) >> 16) == 0 && PS_RD(PS_LOOP_B) == 0 && (PS_RD(PS_LOOP_C) & 0xFFFF) == 0
        && (PS_RD(PS_GAIN) & 0xFFFF) == PS_GAIN_ON
        && (PS_RD(PS_RAMP_A) >> 16) == 0 && (PS_RD(PS_RAMP_B) & 0xFFFF) == 0;
}

static int ps_near_centre(int v)
{
    return ABS(v - PS_CENTRE) <= PS_BASE_MAX;
}

static int ps_read_base(void)
{
    uint32_t y = PS_RD(PS_TARGET_Y);
    ps_base_y1 = y & 0xFFFF;
    ps_base_y2 = y >> 16;
    ps_base_x = PS_RD(PS_TARGET_X) & 0xFFFF;
    ps_set_y = y;
    ps_set_x = ps_base_x;
    return ps_near_centre(ps_base_x) && ps_near_centre(ps_base_y1) && ps_near_centre(ps_base_y2);
}

/* x, y in half pixels from Canon's position. Both vertical coils in one write: the sensor
 * doesn't turn. The other halfword of the horizontal one is kept */
static void ps_move(int x, int y)
{
    int ux = COERCE((x * PS_UNITS_100PX + 100) / 200, 0, PS_MOVE_MAX);
    int uy = COERCE((y * PS_UNITS_100PX + 100) / 200, 0, PS_MOVE_MAX);
    ps_set_y = ((uint32_t) (ps_base_y2 + uy) << 16) | (uint32_t) (ps_base_y1 + uy);
    ps_set_x = ps_base_x + ux;
    ps_moved = 1;
    PS_WR(PS_TARGET_Y, ps_set_y);
    PS_WR(PS_TARGET_X, (PS_RD(PS_TARGET_X) & 0xFFFF0000) | ps_set_x);
}

/* the target is still the one ML wrote: Canon has not moved the sensor to its own */
static int ps_mine(void)
{
    return PS_RD(PS_TARGET_Y) == ps_set_y && (PS_RD(PS_TARGET_X) & 0xFFFF) == ps_set_x;
}

/* Back to Canon's position; not over a newer one of Canon's. Nothing at power off: a photo may
 * still be exposing, and the next start has the sensor at the centre anyway */
static void ps_home(void)
{
    if (!ps_moved || ml_shutdown_requested) return;
    if (ps_mine()) ps_move(0, 0);
    ps_moved = 0;
}

/* the distance from the place ML asked for, the worst axis, in units */
static int ps_error(void)
{
    uint32_t a = PS_RD(PS_POS_Y1), b = PS_RD(PS_POS_Y2X);
    int e1 = (int) (a >> 16) - (int) (ps_set_y & 0xFFFF);
    int e2 = (int) (b & 0xFFFF) - (int) (ps_set_y >> 16);
    int e3 = (int) (b >> 16) - (int) ps_set_x;
    return MAX(ABS(e1), MAX(ABS(e2), ABS(e3)));
}

/* wait until the sensor stands at its target: 10 readings in a row. It takes 15 to 40 ms; it
 * doesn't while the stabilizer works */
static int ps_settle(void)
{
    int good = 0;
    for (int i = 0; i < 60; i++)
    {
        msleep(10);
        good = ps_error() <= PS_NEAR ? good + 1 : 0;
        if (good >= 10) return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------------
 * the series
 * ------------------------------------------------------------------------ */

static volatile int ps_start;           /* asked from the menu */
static volatile int ps_running;
static volatile int ps_cancel;

static int ps_aeb;                      /* Canon's exposure bracketing, 0 = off */
PROP_HANDLER(PROP_AEB)
{
    ps_aeb = buf[0];
}

/* Is the stabilizer on? A lens with a switch: the switch. Any other lens: Canon's menu, which is
 * there only for them. In photo mode the stabilizer waits for the shot and the sensor stands
 * still until then, so its position tells nothing: a series with it on had shifts up to almost a
 * pixel off (2027-01-01). Not lens_info.IS: another property writes something else there */
static int ps_lens_switch;              /* the lens has a stabilizer with its own switch */
static int ps_lens_on;                  /* that switch is on */
static int ps_menu_off;                 /* Canon's "IS mode": 1 = off */

PROP_HANDLER(PROP_LENS_STATIC_DATA)
{
    const uint8_t * d = (const uint8_t *) buf;
    if (len > PS_LENS_IS_FUNCTION) ps_lens_switch = d[0] && d[PS_LENS_IS_SWITCH] && d[PS_LENS_IS_FUNCTION];
}

PROP_HANDLER(PROP_LENS_DYNAMIC_DATA)
{
    if (len > PS_LENS_ST3) ps_lens_on = ((const uint8_t *) buf)[PS_LENS_ST3] & 4;
}

PROP_HANDLER(PS_PROP_IS_MODE)
{
    ps_menu_off = buf[0] == 1;
}

static int ps_stabilized(void)
{
    return ps_lens_switch ? ps_lens_on : !ps_menu_off;
}

/* the settings: 0 = fine, else what is in the way */
static const char * ps_blocked(void)
{
    if (is_movie_mode()) return "Photo mode only.";
    if (shooting_mode == SHOOTMODE_BULB) return "Not in bulb.";
    /* R6 values: 10 s, 2 s, continuous. The continuous drive modes are fine: one photo per press */
    if (drive_mode == 0x10 || drive_mode == 0x11 || drive_mode == 7) return "Turn Canon's self-timer off.";
    if (!(pic_quality & 0x600)) return "Set the image quality to RAW.";     /* src/lens.c */
    if (ps_aeb) return "Turn bracketing off.";
    if (ps_stabilized()) return "Turn the stabilizer off.";
    if (is_intervalometer_running()) return "Stop the intervalometer.";
    return 0;
}

static int ps_file_number(void)
{
    return get_shooting_card()->file_number;
}

/* Canon's shooting object, where the press goes; 0 = not as expected, no press then */
static uint32_t ps_cc(void)
{
    uint32_t cc = MEM(CC_SW_CC_PTR);
    if (cc < 0x1000 || cc >= 0x40000000 || (cc & 3) || MEM(CC_SW_CC_PTR_POST) != cc) return 0;
    uint32_t ev = MEM(cc + CC_EVENT_FLAG);
    return ev && !(ev & 1) ? cc : 0;
}

static int ps_byte(uint32_t a)
{
    return *(volatile uint8_t *) a;
}

/* the user's finger is on the shutter button */
static int ps_button(uint32_t cc)
{
    return ps_byte(cc + CC_SW1_BYTE) || ps_byte(cc + CC_SW2_BYTE);
}

static int ps_exposing(void)
{
    return (MEM(PS_JOB_A) | MEM(PS_JOB_B)) & PS_JOB_EXPOSING;
}

/* ML's own press is over and Canon has taken note */
static int ps_released(uint32_t cc)
{
    return !ps_byte(cc + PS_CC_RMT_SW1) && !ps_byte(cc + PS_CC_RMT_SW2);
}

/* Let the button go. Canon's callbacks drop a press or a release, without a word, when another
 * remote has an event waiting: a release must arrive, or the real button stays dead */
static int ps_let_go(uint32_t cc)
{
    for (int i = 0; i < 30; i++)
    {
        if (!i || ps_byte(cc + PS_CC_RMT_SW2)) PS_SW2(0, PS_SW2_ARG);
        if (!ps_byte(cc + PS_CC_RMT_SW2) && (!i || ps_byte(cc + PS_CC_RMT_SW1))) PS_SW1(0, PS_NO_AF);
        if (ps_released(cc)) return 1;
        msleep(100);
    }
    return 0;
}

static int ps_sequence(uint32_t cc)
{
    return MEM(cc + CC_RELSEQ_CC) || MEM(CC_RELSEQ);
}

/* nothing pressed, no photo under way, no press waiting to be handled */
static int ps_ready(uint32_t cc)
{
    int state = MEM(cc + CC_STATE);
    return (state == 1 || state == 3) && !ps_sequence(cc) && !ps_exposing() && !MEM(cc + PS_CC_SOURCE)
        && ps_released(cc) && !MEM(CC_SELF_RELEASE_CB) && !MEM(cc + PS_CC_INTERVAL)
        && !((MEM(cc + CC_SW_EVENTS_PEND) | MEM(cc + CC_SW_EVENTS_WORK)) & CC_SW_EVENT_MASK);
}

/* One photo without autofocus: the full press that Canon's USB remote makes, with its "no AF"
 * bit, so the focus is the same in the whole series. Back when the sensor may move again: the
 * last row is read out (not at Canon's "exposure end", earlier than that with the electronic
 * shutter). 0 = taken, else why not */
static const char * ps_release(void)
{
    uint32_t cc = ps_cc();
    if (!cc) return "The camera is busy.";

    for (int t = 0; !ps_ready(cc) || !lv; t++)
    {
        if (ps_button(cc)) return "Shutter button pressed.";
        if (ps_cancel || ml_shutdown_requested) return "Cancelled.";
        if (ps_blocked()) return ps_blocked();
        if (t >= 3000) return "The camera is busy.";        /* 30 s: a slow card */
        msleep(10);
    }
    if (ps_button(cc)) return "Shutter button pressed.";
    if (ps_cancel || ml_shutdown_requested) return "Cancelled.";
    if (ps_blocked()) return ps_blocked();
    if (!ps_mine() || !ps_servo_ok()) return "The stabilizer moved the sensor.";

    PS_SW1(1, PS_NO_AF);
    int ok = 0;
    for (int t = 0; t < 30 && !ok; t++)
    {
        msleep(10);
        ok = MEM(cc + PS_CC_SOURCE) == 1 && MEM(cc + CC_STATE) == 2;
    }
    if (!ok)
    {
        ps_let_go(cc);
        return "The camera refused the shot.";
    }
    msleep(100);

    /* SW2 is let go once the photo has started: earlier it would stop it */
    PS_SW2(1, PS_SW2_ARG);
    int started = 0;
    for (int t = 0; t < 200 && !started; t++)
    {
        msleep(10);
        int state = MEM(cc + CC_STATE);
        started = ps_exposing() && (state == CC_STATE_SHOOT_START || state == CC_STATE_EXPOSURE_END);
    }
    int free = ps_let_go(cc);
    if (!started && !ps_exposing()) return "The camera didn't take the photo.";

    /* the longest shutter speed is 30 s, twice that with the noise reduction's dark frame */
    int t0 = get_ms_clock(), away = 0, stabilized = 0, pressed = 0;
    while (ps_exposing())
    {
        if (get_ms_clock() - t0 > 75000) return "The photo doesn't end.";
        /* a stabilizer that works only during the shot; the shutter's own shake is shorter */
        away = MEM(cc + CC_STATE) == CC_STATE_SHOOT_START && ps_error() > PS_AWAY ? away + 1 : 0;
        if (away >= 10) stabilized = 1;
        if (ps_button(cc)) pressed = 1;         /* it may have moved the focus */
        msleep(10);
    }
    if (!free) return "The shutter stays pressed:\nturn the camera off and on.";
    return stabilized ? "Turn the stabilizer off." : pressed ? "Shutter button pressed." : 0;
}

/* a wait that the user can stop; 0 = go on */
static const char * ps_wait(int ms)
{
    uint32_t cc = ps_cc();
    for (int t = 0; t < ms; t += 50)
    {
        msleep(50);
        if (ps_cancel || ml_shutdown_requested) return "Cancelled.";
        if (cc && ps_button(cc)) return "Shutter button pressed.";
    }
    return 0;
}

/* 0 = all done, else why it stopped */
static const char * ps_series(int n, int * taken)
{
    const char * why;
    if (!ps_servo_ok() || !ps_read_base()) return "The stabilizer is busy.";
    if (!ps_settle()) return "Turn the stabilizer off.";

    for (int s = ps_timer; s > 0; s--)
    {
        NotifyBox(1500, "Pixel shift in %d s", s);
        if ((why = ps_wait(1000))) return why;
    }

    /* the screen may have gone off, and the stabilizer with it */
    if (!lv) return "LiveView went off.";
    if (!ps_servo_ok() || !ps_read_base()) return "The stabilizer is busy.";

    int number = ps_file_number();
    for (int i = 0; i < n; i++)
    {
        if (ps_cancel || ml_shutdown_requested) return "Cancelled.";
        if ((why = ps_blocked())) return why;
        NotifyBox(3000, "Pixel shift: %d / %d", i + 1, n);
        ps_move(ps_grid[i][0], ps_grid[i][1]);
        if (!ps_settle()) return ps_servo_ok() ? "Turn the stabilizer off." : "The stabilizer stopped.";

        int t0 = get_ms_clock();
        if ((why = ps_release())) return why;
        (*taken)++;

        /* one new file per shot, not two; up to 30 s with a slow card */
        for (int t = 0; t < 600 && ps_file_number() == number; t++)
            if ((why = ps_wait(50))) return why;
        number = number >= 9999 ? 1 : number + 1;
        if (ps_file_number() != number) return "Not one file per shot.";
        ps_log("shot %d: file %d, in %d ms", i + 1, number, get_ms_clock() - t0);
    }
    return 0;
}

static void ps_run(int n)
{
    int before = ps_file_number(), taken = 0;
    ps_cancel = 0;
    ps_running = 1;
    /* the menu closes, the LiveView comes back */
    for (int t = 0; t < 100 && (gui_menu_shown() || !lv || !display_idle()); t++) msleep(50);
    const char * why = ps_blocked();
    if (!why && !lv) why = "Use it in LiveView or the viewfinder.";
    if (!why)
    {
        msleep(300);
        why = ps_series(n, &taken);
    }
    ps_home();
    ps_running = 0;
    ps_log("%d of %d shots after number %d%s%s", taken, n, before, why ? ": " : "", why ? why : "");
    if (why && taken) NotifyBox(6000, "Pixel shift stopped at %d / %d:\n%s", taken, n, why);
    else if (why) NotifyBox(6000, "Pixel shift: %s", why);
    else NotifyBox(5000, "Pixel shift: %d photos taken.", n);
}

static void ps_task(void * unused)
{
    TASK_LOOP
    {
        msleep(50);
        if (ml_shutdown_requested) break;
        if (!ps_start) continue;
        ps_run(ps_shots[COERCE(ps_ui, 0, COUNT(ps_shots) - 1)]);
        ps_start = 0;
    }
}

static unsigned int ps_keypress(unsigned int key)
{
    if (ps_running && (key == MODULE_KEY_MENU || key == MODULE_KEY_PRESS_SET))
    {
        ps_cancel = 1;
        return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------------
 * menu
 * ------------------------------------------------------------------------ */

static MENU_SELECT_FUNC(ps_start_select)
{
    if (ps_start || is_movie_mode()) return;
    ps_start = 1;
    gui_stop_menu();
}

static MENU_UPDATE_FUNC(ps_update)
{
    static const char * sizes[] = PS_CHOICES;
    MENU_SET_VALUE("%s", sizes[COERCE(ps_ui, 0, COUNT(ps_shots) - 1)]);
    const char * why = ps_blocked();
    if (why) MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "%s", why);
}

static struct menu_entry ps_menu[] =
{
    {
        .name     = "Pixel shift",
        .select   = ps_start_select,
        .update   = ps_update,
        .icon_type = IT_ACTION,
        .help     = "SET: takes the series after the timer. MENU stops it.",
        .help2    = "Tripod, RAW, stabilizer off. A web page merges the files.",
        .children = (struct menu_entry[])
        {
            {
                .name    = "Series",
                .priv    = &ps_ui,
                .max     = COUNT(ps_shots) - 1,
                .choices = PS_CHOICES,
                .help    = "4: true colors. 8: twice the detail, the best choice.",
                .help2   = "16: the same detail as 8, with less noise.",
            },
            {
                .name    = "Timer",
                .priv    = &ps_timer,
                .max     = 30,
                .unit    = UNIT_TIME,
                .help    = "Wait before the first shot: the tripod stops shaking.",
            },
            MENU_EOL,
        },
    },
};

/* ------------------------------------------------------------------------
 * module
 * ------------------------------------------------------------------------ */

static unsigned int ps_init(void)
{
    if (!is_camera("R6", "1.9.0"))
    {
        printf("pixshift: R6 1.9.0 only\n");
        return CBR_RET_ERROR;
    }
    menu_add("Shoot", ps_menu, COUNT(ps_menu));
    task_create("pixshift_task", 0x1a, 0x1000, ps_task, 0);
    return 0;
}

static unsigned int ps_deinit(void)
{
    ps_cancel = 1;
    ps_home();
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(ps_init)
    MODULE_DEINIT(ps_deinit)
MODULE_INFO_END()

MODULE_CBRS_START()
    MODULE_CBR(CBR_KEYPRESS, ps_keypress, 0)
MODULE_CBRS_END()

MODULE_PROPHANDLERS_START()
    MODULE_PROPHANDLER(PROP_AEB)
    MODULE_PROPHANDLER(PROP_LENS_STATIC_DATA)
    MODULE_PROPHANDLER(PROP_LENS_DYNAMIC_DATA)
    MODULE_PROPHANDLER(PS_PROP_IS_MODE)
MODULE_PROPHANDLERS_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(ps_ui)
    MODULE_CONFIG(ps_timer)
MODULE_CONFIGS_END()
