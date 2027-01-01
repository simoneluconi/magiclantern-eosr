/** \file
 * dci4k for the R6 1.9.0: 4096x2160 (17:9, the full sensor width) at 4K 50p and 59.94p.
 *
 * Canon's 4K UHD chain develops and stores 4096x2160 and then keeps the centre 3840. Four
 * words make the display / record resize, the frame ring and the encoder take the whole
 * width. Canon's setting stays 4K UHD: nothing is stored in the camera, and a start without
 * ML is stock. (Canon's own hidden DCI setting is not used: docs/r6/HIDDEN-FEATURES.md.)
 *
 * 50p and 59.94p only: Canon's rows for these rates are level 5.2 already, which allows
 * 4096x2160. Up to 29.97p use open gate 3:2 and crop it (faster readout than Canon's 4K).
 *
 * The words are read when the LiveView and a recording are set up. They go in at a menu LV
 * stop (ML's or Canon's menu, or a short stop asked from the core), and out as soon as the
 * setting no longer fits and the LiveView is not running with them.
 */

#include <module.h>
#include <dryos.h>
#include <property.h>
#include <propvalues.h>
#include <menu.h>
#include <patch.h>
#include <bmp.h>
#include <config.h>

/* src/patch_mmu.c (not declared in patch.h for modules) */
extern int mmu_reserve_pages_for_patches(const struct patch * patches, uint32_t count);
/* src/tweaks.c: a short LV stop (Canon's MENU mode for a moment) */
extern int lv_stop_request(const char * what, int (*done)(void), int max_ms);
extern int lv_stop_pending(void);
extern void lv_stop_mode_changed(void); /* wait again until the LiveView is settled */
extern int rec_busy(void);             /* a recording, its start and its file close too */
/* platform: how much of the shown width ML's LV image (Canon's FaceYuv) holds */
extern void lv_faceyuv_width(int num, int den);
/* platform: Canon's AF frames and touch on the whole sensor width (af_frames.c) */
extern int lv_af_patches(struct patch * p);
extern void lv_af_frames(int cols, int frame);
/* src/debug.c: ML/LOGS/DEBUG.LOG (Debug > Debug logs) */
extern WEAK_FUNC(ret_0) int debug_log_enabled(void);
extern WEAK_FUNC(ret_0) int debug_log_line(const char * who, const char * text);
/* the crmraw module: RAW video on / a take running */
extern WEAK_FUNC(ret_0) int crm_raw_active(void);
extern WEAK_FUNC(ret_0) int crmraw_busy(void);

#define RD32(a) (*(volatile uint32_t *)(a))

static void d4_log(const char * fmt, ...)
{
    if (ml_shutdown_requested || !debug_log_enabled()) return;
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    debug_log_line("dci4k", buf);
}

static CONFIG_INT("dci4k.on", d4_ui, 0);

/* one byte of a switch table each (movie size 5 = UHD takes the 4096 case), but the third:
 * 4096x2160 gets UHD's ring index (3), which the fourth makes 4096 wide */
struct d4_word { uint32_t addr, stock, val; const char * what; };
static const struct d4_word d4_words[] =
{
    { 0xE03761B8, 0x08080608, 0x06080608, "4K DCI: resize width 4096" },
    { 0xE03879B8, 0x10240D24, 0x0D240D24, "4K DCI: encoder and MP4 size 4096x2160" },
    { 0xE03B85B4, 0x2704D109, 0x2703D109, "4K DCI: size index 3" },
    { 0xE03BB4DC, 0x1A16130E, 0x1D16130E, "4K DCI: frame ring 4096x2160" },
};
#define D4_N COUNT(d4_words)
#define D4_AF 2                         /* lv_af_patches */
#define D4_COLS 5472                    /* sensor columns the 4096 show */
static int d4_af_in;                    /* the AF frame patches are in */

static volatile int d4_in;              /* the words are in */
static volatile int d4_reload;          /* the LiveView that runs may have started without them */
static volatile int d4_win;             /* the screens show 17:9 */
/* for other modules (gyrolog): 1 while 4096x2160 is what gets recorded */
int dci4k_active(void) { return d4_in; }
static const char * d4_why = "";        /* why the last apply was refused */
static volatile int d4_dis;             /* Canon's Movie digital IS: its own movie path, not tried */

/* the camera's screens and HDMI: 17:9 with thin bars, not squeezed into 16:9. Canon reads it
 * when it sets up a LiveView */
static void d4_window(int on)
{
    d4_win = on;
    lv_display_window_set_movie_frame(on ? 256 : 0, on ? 135 : 0);
}

static int d4_fits(int size, int fps)
{
    return size == 5 && (fps == 5000 || fps == 5994);
}

/* Canon posts a new setting before it starts the LiveView for it, also from one to the other
 * without a stop in between: the window goes back right here (the words, at the next step, are
 * of no use to any other LiveView). Canon may be switching the LiveView for a moment: a stop
 * asked from the core waits until it is settled again */
PROP_HANDLER(PROP_MOVIE_CONTROL_PARAM)
{
    static int last_size, last_fps;
    if (len < PROP_MOVIE_CONTROL_PARAM_LEN) return;
    int size = ((uint8_t *) buf)[8], fps = buf[1];
    if (size != last_size || fps != last_fps) lv_stop_mode_changed();
    last_size = size;
    last_fps = fps;
    if (d4_win && !d4_fits(size, fps)) d4_window(0);
}

PROP_HANDLER(PROP_MOVIE_CROP_MODE)
{
    if (d4_win && buf[0]) d4_window(0);
}

PROP_HANDLER(PROP_MOVIE_DIGITAL_IS)
{
    d4_dis = buf[0] != 0;
    if (d4_win && d4_dis) d4_window(0);
}

/* ------------------------------------------------------------------------
 * the LiveView's state (as in the opengate module)
 * ------------------------------------------------------------------------ */

#define D4_LVCOND_PTR   0x11404         /* LiveView conductor, +0x38 = 1: stopped, sensor off */
#define D4_LVCOND_SUSP  0x38
#define D4_STOP_MS      500
#define D4_PATH         0x12B0C         /* LiveView path id: 3 = 4K movie */
#define D4_PATH_4K      3

static uint32_t d4_rd(uint32_t a)
{
    if (a & 3) return 0;
    if (a < 0x1000 || a >= 0x80000000 || (a >= 0x40000000 && a < 0x40001000)) return 0;
    return RD32(a);
}

static int d4_lv_suspended(void)
{
    return d4_rd(d4_rd(D4_LVCOND_PTR) + D4_LVCOND_SUSP) == 1;
}

/* a menu LV stop: it began in a running LiveView and has lasted D4_STOP_MS */
static int d4_from_lv, d4_stop_since;

static int d4_stop_now(void)
{
    return !rec_busy() && !lv && d4_from_lv && is_menu_mode() && d4_lv_suspended();
}

static void d4_stop_sample(void)
{
    if (lv && !rec_busy()) d4_from_lv = 1;
    else if (is_play_or_qr_mode()) d4_from_lv = 0;
    if (!d4_stop_now()) d4_stop_since = 0;
    else if (!d4_stop_since) d4_stop_since = get_ms_clock() | 1;
}

static int d4_menu_stop(void)
{
    return d4_stop_since && d4_stop_now() && get_ms_clock() - d4_stop_since >= D4_STOP_MS;
}

/* ------------------------------------------------------------------------
 * the setting
 * ------------------------------------------------------------------------ */

/* 0 = it fits, else what is in the way */
static const char * d4_blocked(void)
{
    if (!is_movie_mode()) return "Movie mode only.";
    if (crm_raw_active() || crmraw_busy()) return "RAW video is on.";
    if (!d4_fits(video_mode_size_code, video_mode_fps_x100))
        return "Set Canon movie size to 4K 50p or 59.94p.";
    if (video_mode_movie_crop) return "Turn Canon movie cropping OFF.";
    if (d4_dis) return "Turn Canon Movie digital IS OFF.";
    return 0;
}

static int d4_want(void)
{
    return d4_ui && !d4_blocked();
}

/* ------------------------------------------------------------------------
 * in and out
 * ------------------------------------------------------------------------ */

/* 1 in; 0 not now (another feature has one of the words: open gate, until it is removed) or
 * refused, with d4_ui off */
static int d4_apply(void)
{
    struct patch p[D4_N + D4_AF];
    for (int i = 0; i < D4_N; i++)
    {
        const struct d4_word * w = &d4_words[i];
        if (RD32(w->addr) != w->stock)
        {
            static const char busy[] = "Another feature is using it.";
            if (d4_why != busy) d4_log("%08x is %08x, not stock: waiting", w->addr, RD32(w->addr));
            d4_why = busy;
            return 0;
        }
        p[i] = (struct patch) { .addr = (uint8_t *) w->addr, .old_value = w->stock, .new_value = w->val,
                                .size = 4, .is_instruction = 1, .description = w->what };
    }
    int n = D4_N + lv_af_patches(&p[D4_N]);
    int r = mmu_reserve_pages_for_patches(p, n);
    if (!r && !d4_menu_stop()) return 0;        /* the menu closed meanwhile: next time */
    int e = r ? 0 : apply_patches(p, n);        /* all or nothing */
    d4_log("in: reserve %d, apply %x, fps %d", r, e, video_mode_fps_x100);
    if (r || e)
    {
        d4_why = r == -6 ? "Low memory: restart the camera" : r ? "Not enough memory for the patches"
               : e & E_PATCH_TOO_MANY_PATCHES ? "Too many ML patches active" : "ROM patch refused";
        d4_ui = 0;
        NotifyBox(5000, "4K DCI refused:\n%s", d4_why);
        return 0;
    }
    d4_why = "";
    d4_window(1);
    lv_faceyuv_width(3840, 4096);               /* ML's LV image is Canon's UHD part */
    d4_af_in = 1;
    lv_af_frames(D4_COLS, 0);
    d4_reload = !d4_menu_stop();                /* the menu closed meanwhile: one more stop */
    if (d4_reload) d4_log("the LV started meanwhile");
    d4_in = 1;                                  /* last: the core's stop ends with it */
    return 1;
}

/* the LiveView is off (also while Canon restarts it after a change of the setting: ML's lv
 * flag doesn't follow that), or it is not the 4K movie one */
static int d4_can_remove(void)
{
    return !lv || d4_lv_suspended() || d4_rd(D4_PATH) != D4_PATH_4K;
}

static void d4_remove(const char * when)
{
    int left = 0;
    for (int i = 0; i < D4_N; i++)
    {
        const struct d4_word * w = &d4_words[i];
        if (RD32(w->addr) == w->stock) continue;
        int e = unpatch_memory(w->addr);
        if (e) d4_log("out %08x: %x", w->addr, e);
        if (RD32(w->addr) != w->stock) left++;
    }
    lv_af_frames(0, 0);
    if (d4_af_in)
    {
        struct patch p[D4_AF];
        int n = lv_af_patches(p), e = 0;
        for (int i = 0; i < n; i++) e |= unpatch_memory((uint32_t) p[i].addr);
        if (e) d4_log("out, AF frames: %x", e); /* harmless alone: they do what Canon's code did */
        d4_af_in = 0;
    }
    if (left) return;                           /* again at the next step */
    d4_window(0);
    lv_faceyuv_width(0, 0);
    d4_reload = !d4_can_remove();               /* it started meanwhile, with some of them: one more stop */
    d4_in = 0;
    d4_log("out (%s), fps %d size %d", when, video_mode_fps_x100, video_mode_size_code);
}

static int d4_settled(void)
{
    return d4_want() == d4_in && !d4_reload;
}

/* the stop asked from the core can end, or is not needed any more; with a clip running it is
 * dropped, and asked again after the clip if it still is */
static int d4_stop_done(void)
{
    return rec_busy() || crmraw_busy() || d4_settled();
}

#define D4_ASK_MS   6000                /* a stop that changed nothing: ask again after this */
#define D4_ASK_MAX  3

static void d4_step(void)
{
    static int asked, asks;             /* time of the last request, 0 none; requests in a row */
    d4_stop_sample();

    /* back to a fitting setting with the words still in: the window was given back */
    if (d4_in && !d4_win && d4_want()) { d4_window(1); d4_reload = 1; }

    if (d4_settled()) { asked = asks = 0; return; }
    if (rec_busy() || crmraw_busy()) { asked = asks = 0; return; }
    int want = d4_want();

    /* out: at once while no 4K movie LiveView runs with the words */
    if (!want && d4_can_remove())
    {
        d4_remove(lv ? "other LV" : "LV stopped");
        return;
    }
    if (want && d4_menu_stop())
    {
        if (d4_in) d4_reload = 0;               /* the next LiveView starts with everything in */
        else d4_apply();
        return;
    }
    /* the movie LiveView runs: a short stop. Asked at once, the core makes it when the LiveView
     * is settled, and REC in photo mode waits for it. Also to take the words out: from 4K 50p
     * to 25p in Canon's Q menu the LiveView can go on with them (a clip started before the stop
     * is a good 4096x2160 one at 25p) */
    if (asked && !lv_stop_pending() && get_ms_clock() - asked > D4_ASK_MS) asked = 0;
    if (lv && !gui_menu_shown() && !asked && asks < D4_ASK_MAX
        && lv_stop_request("4K DCI", d4_stop_done, 4000))
    {
        asked = get_ms_clock() | 1;
        asks++;
        d4_log("LV stop asked (%s%s), %d", want ? "in" : "out", d4_reload ? ", again" : "", asks);
    }
}

static void d4_task(void * unused)
{
    TASK_LOOP
    {
        msleep(50);
        if (ml_shutdown_requested) break;
        d4_step();
    }
}

/* ------------------------------------------------------------------------
 * menu
 * ------------------------------------------------------------------------ */

static MENU_UPDATE_FUNC(d4_update)
{
    const char * blocked = d4_blocked();
    if (d4_ui && !d4_in) MENU_SET_VALUE("Waiting");
    if (d4_in) MENU_SET_RINFO("4096x2160");

    if (rec_busy() && !d4_settled())
        MENU_SET_WARNING(MENU_WARN_INFO, "Recording: changes wait until it stops.");
    else if (d4_ui && blocked)
        MENU_SET_WARNING(MENU_WARN_ADVICE, "%s", blocked);
    else if (d4_ui && !d4_in)
        MENU_SET_WARNING(MENU_WARN_INFO, "%s", d4_why[0] ? d4_why : "Applies while this menu is open.");
    else if (!d4_ui && d4_why[0])
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Refused: %s", d4_why);
}

static struct menu_entry d4_menu[] =
{
    {
        .name   = "4K DCI",
        .priv   = &d4_ui,
        .max    = 1,
        .update = d4_update,
        .help   = "4096x2160 at 50p and 59.94p: the full sensor width, 17:9.",
        .help2  = "Set 4K 50p or 59.94p, crop OFF. On when this menu closes.",
    },
};

/* ------------------------------------------------------------------------
 * module
 * ------------------------------------------------------------------------ */

static unsigned int d4_init(void)
{
    if (!is_camera("R6", "*"))
    {
        printf("dci4k: R6 only\n");
        return CBR_RET_ERROR;
    }
    menu_add("Movie", d4_menu, COUNT(d4_menu));
    task_create("dci4k_task", 0x1a, 0x1000, d4_task, 0);
    return 0;
}

static unsigned int d4_deinit(void)
{
    /* at power off touch nothing: the words are in RAM, stock at the next start */
    if (ml_shutdown_requested) return 0;
    if (d4_in && !rec_busy() && d4_can_remove()) d4_remove("module unloaded");
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(d4_init)
    MODULE_DEINIT(d4_deinit)
MODULE_INFO_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(d4_ui)
MODULE_CONFIGS_END()

MODULE_PROPHANDLERS_START()
    MODULE_PROPHANDLER(PROP_MOVIE_CONTROL_PARAM)
    MODULE_PROPHANDLER(PROP_MOVIE_CROP_MODE)
    MODULE_PROPHANDLER(PROP_MOVIE_DIGITAL_IS)
MODULE_PROPHANDLERS_END()
