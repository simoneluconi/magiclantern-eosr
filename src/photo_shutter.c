/** \file
 * Shoot > Fine shutter: the speeds between Canon's for photos, against the bands of LED lights
 * and screens. Photo mode M; the main dial goes in steps of one sensor line.
 *
 * Canon's own setting always stays on one of Canon's steps, the nearest one, so its meter is right
 * and nothing unusual is stored in the camera. The fine speed goes only into the data of each
 * shot, where Canon copies the chosen exposure (PHOTO_EXP_COPY_FUNC): all the shutters read it from
 * there. Flash and bulb are left alone; the frames of a bracketing keep their distance.
 *
 * Canon's LiveView exposes longer than the photo, with less gain, so it shows other bands, or none.
 * While a fine speed is in use its AE gets the real time and the ISO that keeps its brightness
 * (LV_AE_FIXED, and FRAME_SHUTTER_LINES_OVERRIDE for the exact line): the bands on the screen are
 * the photo's.
 */

#include "dryos.h"
#include "config.h"
#include "property.h"
#include "math.h"
#include "gui.h"
#include "menu.h"
#include "bmp.h"
#include "lens.h"
#include "patch.h"
#include "shoot.h"
#include "propvalues.h"
#include "photo_shutter.h"

#ifdef FEATURE_PHOTO_FINE_SHUTTER

#ifndef FEATURE_SHUTTER_ANGLE
#error FEATURE_PHOTO_FINE_SHUTTER needs FEATURE_SHUTTER_ANGLE (Canon's shutter field, the override's owner)
#endif

/* speeds as Canon's Code768: 768 per stop, 0 = 1 s, higher = shorter */
#define TV_MIN      (5 * 768)       /* 1/32: the longest the LiveView can show */
#define TV_MAX      (13 * 768)      /* 1/8192 */
#define TV_BULB     (-0x2100)
#define TV_NEAR     128             /* half of Canon's 1/3 stop step */
#define TV_MARGIN   12              /* so that Canon's setting doesn't go back and forth */

static CONFIG_INT("photo.shutter.fine", photo_fine, 0);
static CONFIG_INT("photo.shutter.fine.tv", photo_fine_tv, 0);

static volatile int fine_tv;        /* the speed of the next shots; 0: Canon's */
static volatile int fine_canon;     /* Canon's setting that goes with it */
static int fine_no_preview;         /* without Exposure simulation: Canon's preview */
static int fine_refused;            /* the patch did not go in */

static int photo_m(void)
{
    return !is_movie_mode() && shooting_mode == SHOOTMODE_M;
}

/* Canon's function, whole: the exposure of the next shot, from the values chosen by the AE. In
 * Canon's PhotoOpe task, more than once per shot: globals only, no waiting.
 * sel: {.., s16 Sv, Tv, Av, ..} three times: normal, bracketing (all its frames), flash */
static void photo_exp_copy(uint8_t * po, int16_t * exp, uint8_t * sel)
{
    int set = *(int *)(sel + 0x9C);
    const int16_t * v = (const int16_t *)(sel + (set == 1 ? 0x28 : set == 2 ? 0x14 : 8));
    int tv = v[2], fine = fine_tv, canon = fine_canon;
    if (fine && set != 1 && tv != TV_BULB && photo_m())
    {
        /* auto ISO moves Canon's speed a little: the fine one stays */
        if (ABS(tv - canon) < TV_NEAR && set != 2) tv = fine;
        else if (set == 2) tv += fine - canon;
    }
    exp[0] = tv;
    exp[1] = po[0x398] ? v[3] : (int16_t) 0xDF00;       /* no lens: no aperture */
    exp[2] = v[1];
    exp[6] = v[0];
    exp[3] = v[4];
}

/* 1: in place */
static int photo_exp_hook(void)
{
    static int state;               /* 0 not yet, 1 in, -1 refused */
    if (state || !job_state_ready_to_take_pic()) return state == 1;
    struct function_hook_patch hook = {
        .patch_addr = PHOTO_EXP_COPY_FUNC,
        .orig_content = { PHOTO_EXP_COPY_FUNC_BYTES },
        .target_function_addr = (uint32_t) photo_exp_copy,
        .description = "Fine shutter: the speed of a photo",
    };
    static uint8_t hook_code[8];
    struct patch p;
    convert_f_patch_to_patch(&hook, &p, hook_code);
    int err = 0;
    #ifdef CONFIG_MMU_RUNTIME_PAGES_MAX
    err = mmu_reserve_pages_for_patches(&p, 1);
    #endif
    if (!err) err = apply_patches(&p, 1);
    state = err ? -1 : 1;
    fine_refused = err;
    printf("[fine shutter] photos: %s (%d)\n", err ? "refused" : "on", err);
    return state == 1;
}

static float tv_to_us(int tv)
{
    return 1e6f * powf(2.0f, -tv / 768.0f);
}

static int us_to_tv(float us)
{
    return (int) roundf(-768.0f * log2f(us / 1e6f));
}

/* the LiveView with the photo's time, as bright as the photo; 0: Canon's own exposure */
static void photo_preview(int tv)
{
    static int canon_since = 1;         /* the LiveView is Canon's since then, 0: it is ours */
    static int focal;
    int ms = get_ms_clock();
    /* not while focusing and shooting: Canon's AF keeps its longer exposure. And for a moment when
     * the lens zooms: its Av, which the LiveView uses open, is Canon's to tell */
    if ((int) lens_info.focal_len != focal) { focal = lens_info.focal_len; tv = 0; }
    int av_min = PHOTO_AE_AV_MIN, av = PHOTO_AE_AV_OUT, iso = PHOTO_AE_ISO_OUT;
    int line = FRAME_LINE_TIME_X100, vd = FRAME_VD_LINES;
    /* without Exposure simulation the LiveView is not as bright as the photo: Canon's */
    fine_no_preview = tv && get_expsim() != 1;
    if (!tv || !lv || fine_no_preview || PHOTO_HALF_PRESS() || get_halfshutter_pressed() || line <= 0 || vd <= 3)
    {
        if (!canon_since)
        {
            FRAME_SHUTTER_LINES_OVERRIDE = 0;
            LV_AE_FIXED_ON = 0;
            canon_since = ms ? ms : 1;
        }
        return;
    }
    if (canon_since && ms - canon_since < 250) return;  /* until the state below is Canon's own */
    static int lv_av;
    if (canon_since) lv_av = LV_AE_STATE[1];
    int lines = COERCE((int) roundf(tv_to_us(tv) * 100.0f / line), 1, vd - 2);
    int16_t iso_lv = iso + av_min - av;                 /* the lens is open, the photo's is at Av */
    if (!canon_since && (int) FRAME_SHUTTER_LINES_OVERRIDE == lines
        && LV_AE_FIXED[0] == tv && LV_AE_FIXED[2] == iso_lv) return;
    uint32_t old = cli();
    LV_AE_FIXED[0] = tv;
    LV_AE_FIXED[1] = lv_av;
    LV_AE_FIXED[2] = iso_lv;
    LV_AE_FIXED[3] = 0;
    LV_AE_FIXED_ON = 1;
    FRAME_SHUTTER_LINES_OVERRIDE = lines;               /* the AE's own are rounded down */
    canon_since = 0;
    sei(old);
}

/* Canon's setting follows the fine speed, always on a step of its own (1/3 or 1/2 stop) */
static int canon_wanted, canon_wanted_ms;
static void canon_follow(int tv, int canon)
{
    int step = canon % 256 ? 384 : 256;
    int16_t near = (tv + step / 2) / step * step;
    if (near == canon || near < TV_MIN || near > TV_MAX) return;
    canon_wanted = near;
    canon_wanted_ms = get_ms_clock();
    prop_request_change(PROP_SHUTTER, &near, 2);
}

/* from shutter_angle_step (movtweaks.c). 1: in use, the LiveView's override is this file's */
int photo_shutter_step(void)
{
    static int in_use;
    int canon = PHOTO_AE_TV;
    int on = photo_fine && photo_m() && canon >= TV_MIN && canon <= TV_MAX && photo_exp_hook();
    if (!on)
    {
        fine_tv = 0;
        canon_wanted = 0;
        if (in_use) { in_use = 0; photo_preview(0); }
        return 0;
    }
    /* the fine speed belongs to Canon's: start from there at first, and when Canon's was changed by
     * something else than canon_follow (Q screen, touch, another dial), or didn't take the step */
    static int seen;
    int restart = !in_use && ABS(photo_fine_tv - canon) > TV_NEAR + TV_MARGIN;
    if (in_use && canon != seen && canon != canon_wanted) restart = 1;
    if (canon_wanted && canon != canon_wanted && get_ms_clock() - canon_wanted_ms > 1000) restart = 1;
    if (restart || canon == canon_wanted) canon_wanted = 0;
    if (restart) photo_fine_tv = canon;
    in_use = 1;
    seen = canon;
    int tv = photo_fine_tv;
    if (!canon_wanted && ABS(tv - canon) > TV_NEAR + TV_MARGIN) canon_follow(tv, canon);

    fine_canon = canon;
    fine_tv = tv;
    photo_preview(PHOTO_FLASH_ON() ? 0 : tv);
    return 1;
}

int photo_shutter_x100(void)
{
    int tv = fine_tv;
    /* with a flash the speed is Canon's (photo_exp_copy), and so is what the screen shows */
    return tv && tv != fine_canon && photo_m() && !PHOTO_FLASH_ON() ? (int) roundf(1e8f / tv_to_us(tv)) : 0;
}

/* in Canon's CC task too: globals only. In menus, the Q screen and the AF point selection the
 * dial is Canon's; also when Customize Dials gave it another function, and when locked */
int photo_shutter_owns_main_dial(void)
{
    return fine_tv && photo_m() && PHOTO_MAIN_DIAL_FREE();
}

int handle_photo_shutter_dial(struct event * event)
{
    if (event->param != BGMT_WHEEL_LEFT && event->param != BGMT_WHEEL_RIGHT) return 1;
    if (!photo_shutter_owns_main_dial()) return 1;
    int clicks = MAX(event->arg, 1);
    if (event->param != BGMT_WHEEL_RIGHT) clicks = -clicks;
    /* one line of the electronic shutter, or 0.2 %; at least one unit */
    int tv = photo_fine_tv;
    float us = tv_to_us(tv);
    int to = us_to_tv(MAX(us - clicks * MAX(PHOTO_LINE_TIME_US, us * 0.002f), 1.0f));
    if (to == tv) to += clicks > 0 ? 1 : -1;
    photo_fine_tv = COERCE(to, TV_MIN, TV_MAX);
    return 0;       /* Canon's shutter field and ML's bar show it */
}

static MENU_UPDATE_FUNC(photo_fine_display)
{
    if (!photo_fine) return;
    int x100 = photo_shutter_x100();
    if (x100)
    {
        char speed[12];
        shutter_fine_format(speed, sizeof(speed), x100);
        MENU_SET_VALUE("1/%s", speed);
    }
    if (fine_refused)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Patch error, see Debug > Memory patches.");
    else if (!photo_m())
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Photo mode M only.");
    else if (!fine_tv && !(PHOTO_AE_TV >= TV_MIN && PHOTO_AE_TV <= TV_MAX))
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "From 1/30 to 1/8000 only.");
    else if (fine_no_preview)
        MENU_SET_WARNING(MENU_WARN_INFO, "To see the bands on the screen: Canon's Expo. simulation on.");
}

static struct menu_entry photo_fine_menu[] = {
    {
        .name = "Fine shutter",
        .priv = &photo_fine,
        .max = 1,
        .update = photo_fine_display,
        .help = "Speeds between Canon's, for LED lights and screens. Main dial.",
        .help2 = "Best with Canon's electronic shutter. Photo mode M.",
        .depends_on = DEP_PHOTO_MODE,
    },
};

static void photo_shutter_init(void * unused)
{
    menu_add("Shoot", photo_fine_menu, COUNT(photo_fine_menu));
}
INIT_FUNC(__FILE__, photo_shutter_init);

#endif
