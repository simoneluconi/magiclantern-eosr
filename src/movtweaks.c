
/** \file
 * Tweaks specific to movie mode
 */
#include "dryos.h"
#include "bmp.h"
#include "tasks.h"
#include "debug.h"
#include "menu.h"
#include "property.h"
#include "config.h"
#include "gui.h"
#include "lens.h"
#include "math.h"
#include "shoot.h"
#include "zebra.h"
#include "fps.h"
#include "beep.h"
#include "lvinfo.h"
#include "powersave.h"
#include "patch.h"
#include "photo_shutter.h"


#ifdef FEATURE_REC_NOTIFY

/* REC/STBY notify, in the order of the menu's choices */
enum
{
    RECNOTIFY_OFF,
    RECNOTIFY_CROSSOUT,
    RECNOTIFY_TEXT,
    #ifdef CONFIG_BLUE_LED
    RECNOTIFY_BLUE_LED,
    #endif
    #ifdef FEATURE_REC_NOTIFY_BEEP
    RECNOTIFY_BEEPS,
    #endif
    #ifdef FEATURE_CROPMARKS    /* drawn in cropmarks.c */
    RECNOTIFY_FRAME,
    RECNOTIFY_FRAME_TEXT,
    #endif
    RECNOTIFY_COUNT
};

/* the choices with the REC / STBY label */
#ifdef FEATURE_CROPMARKS
#define RECNOTIFY_HAS_TEXT (rec_notify == RECNOTIFY_TEXT || rec_notify == RECNOTIFY_FRAME_TEXT)
#else
#define RECNOTIFY_HAS_TEXT (rec_notify == RECNOTIFY_TEXT)
#endif

#ifdef CONFIG_BLUE_LED
#define RECNOTIFY_LED (rec_notify == RECNOTIFY_BLUE_LED)
#else
#define RECNOTIFY_LED 0
#endif

#ifdef FEATURE_REC_NOTIFY_BEEP
    #ifndef CONFIG_BEEP
    #error This requires CONFIG_BEEP
    #endif
    #define RECNOTIFY_BEEP (rec_notify == RECNOTIFY_BEEPS)
#else
    #define RECNOTIFY_BEEP 0
#endif

#endif

#ifdef FEATURE_MOVIE_REC_KEY
#define ALLOW_MOVIE_START (movie_rec_key_action == 0 || movie_rec_key_action == 1)
#define ALLOW_MOVIE_STOP  (movie_rec_key_action == 0 || movie_rec_key_action == 2)
#endif

void update_lvae_for_autoiso_n_displaygain();

#ifdef FEATURE_FORCE_HDMI_VGA
CONFIG_INT("hdmi.force.vga", hdmi_force_vga, 0);

static int hdmi_code_array[8];

PROP_HANDLER(PROP_HDMI_CHANGE_CODE)
{
    ASSERT(len == 32);
    memcpy(hdmi_code_array, buf, 32);
}

static void ChangeHDMIOutputSizeToVGA()
{
    hdmi_code_array[0] = 2;
    prop_request_change(PROP_HDMI_CHANGE_CODE, hdmi_code_array, 32);
}

static void ChangeHDMIOutputSizeToFULLHD()
{
    hdmi_code_array[0] = 5;
    prop_request_change(PROP_HDMI_CHANGE_CODE, hdmi_code_array, 32);
} 
#endif

// WB workaround (not saved in movie mode)
//**********************************************************************
//~ CONFIG_INT( "white.balance.workaround", white_balance_workaround, 1);

static CONFIG_INT( "wb.kelvin", workaround_wb_kelvin, 6500);
static CONFIG_INT( "wbs.gm", workaround_wbs_gm, 100);
static CONFIG_INT( "wbs.ba", workaround_wbs_ba, 100);
static int kelvin_wb_dirty = 1;

#ifdef CONFIG_WB_WORKAROUND

void save_kelvin_wb()
{
    if (!lens_info.kelvin) return;
    workaround_wb_kelvin = lens_info.kelvin;
    workaround_wbs_gm = lens_info.wbs_gm + 100;
    workaround_wbs_ba = lens_info.wbs_ba + 100;
    //~ NotifyBox(1000, "Saved WB: %dK GM%d BA%d", workaround_wb_kelvin, workaround_wbs_gm, workaround_wbs_ba);
}

void restore_kelvin_wb()
{
    msleep(500); // to make sure mode switch is complete
    // sometimes Kelvin WB and WBShift are not remembered, usually in Movie mode 
    lens_set_kelvin_value_only(workaround_wb_kelvin);
    lens_set_wbs_gm(COERCE(((int)workaround_wbs_gm) - 100, -9, 9));
    lens_set_wbs_ba(COERCE(((int)workaround_wbs_ba) - 100, -9, 9));
    //~ NotifyBox(1000, "Restored WB: %dK GM%d BA%d", workaround_wb_kelvin, workaround_wbs_gm, workaround_wbs_ba); msleep(1000);
}

// called only in movie mode
void kelvin_wb_workaround_step()
{
    if (!kelvin_wb_dirty)
    {
        save_kelvin_wb();
    }
    else
    {
        restore_kelvin_wb();
        kelvin_wb_dirty = 0;
    }
}
#endif

static int ml_changing_shooting_mode = 0;
PROP_HANDLER(PROP_SHOOTING_MODE)
{
    kelvin_wb_dirty = 1;
    if (!ml_changing_shooting_mode) intervalometer_stop();
    #ifdef FEATURE_EXPO_OVERRIDE
    bv_auto_update();
    #endif
}

void set_shooting_mode(int m)
{
    if (shooting_mode == m)
    {
        /* nothing to do */
        return;
    }
    
#ifdef CONFIG_SEPARATE_BULB_MODE
    #define ALLOWED_MODE(x)  (x == SHOOTMODE_M || x == SHOOTMODE_TV || \
         x == SHOOTMODE_AV || x == SHOOTMODE_P || x == SHOOTMODE_BULB )
#else
    #define ALLOWED_MODE(x)  (x == SHOOTMODE_M || x == SHOOTMODE_TV || \
         x == SHOOTMODE_AV || x == SHOOTMODE_P )
#endif
    
    if (!ALLOWED_MODE(m) || !ALLOWED_MODE(shooting_mode))
    {
        /* only allow switching between M, Tv, Av, P and BULB */
        return;
    }
    
    #undef ALLOWED_MODE
    
    ml_changing_shooting_mode = 1;
    prop_request_change_wait(PROP_SHOOTING_MODE, &m, 4, 1000);
    msleep(500);    /* just in case, since mode switching is quite complex */
    ml_changing_shooting_mode = 0;
}

static CONFIG_INT("movie.restart", movie_restart,0);
static CONFIG_INT("movie.rec-key", movie_rec_key, 0);
static CONFIG_INT("movie.rec-key-action", movie_rec_key_action, 0);
static CONFIG_INT("movie.rec-key-long", movie_rec_key_long, 0);

#ifdef FEATURE_MOVIE_REC_KEY

static void movie_rec_halfshutter_step()
{
    if (!movie_rec_key) return;
    if (!is_movie_mode() || !liveview_display_idle() || gui_menu_shown()) return;

    if (HALFSHUTTER_PRESSED)
    {
        if (movie_rec_key_long)
        {
            // need to keep halfshutter pressed for one second
            for (int i = 0; i < 10; i++)
            {
                msleep(100);
                if (!HALFSHUTTER_PRESSED) break;
            }
            if (!HALFSHUTTER_PRESSED) return;
            info_led_on();
            NotifyBox(1000, "OK");
        }
        
        while (HALFSHUTTER_PRESSED) msleep(50);
        if (NOT_RECORDING && ALLOW_MOVIE_START) schedule_movie_start();
        else if(ALLOW_MOVIE_STOP) schedule_movie_end();
    }
}
#endif

// start with LV
//**********************************************************************

static CONFIG_INT( "enable-liveview",  enable_liveview,
    #ifdef CONFIG_5D2
    0
    #else
    1
    #endif
);

void force_liveview()
{
/* CONFIG_NO_FORCE_LIVEVIEW: ML cannot start LiveView by itself here (no
 * real BGMT_LV), callers see lv unchanged */
#if defined(CONFIG_LIVEVIEW) && !defined(CONFIG_NO_FORCE_LIVEVIEW)
    extern int ml_started;
    while (!ml_started) msleep(50);

    msleep(50);
    if (lv) return;
    info_led_on();

    /* wait for some preconditions */
    while (sensor_cleaning) msleep(100);
    while (lens_info.job_state) msleep(100);
    while (get_halfshutter_pressed()) msleep(100);

    /* paused LV? */
    ResumeLiveView();
    while (get_halfshutter_pressed()) msleep(100);

    if (CURRENT_GUI_MODE)
    {
        /* we may be in some Canon menu opened from LiveView */
        SetGUIRequestMode(0);
        msleep(1000);
    }

    if (!lv)
    {
        /* we are probably in photo mode */
        fake_simple_button(BGMT_LV);
        msleep(1500);
    }

    info_led_off();

    /* make sure LiveView is up and running */
    #ifdef CONFIG_STATE_OBJECT_HOOKS
    wait_lv_frames(3);
    #endif
#endif
}

void close_liveview()
{
    if (lv_paused)
    {
        ResumeLiveView();
    }

    if (lv)
#ifdef CONFIG_EOSM
    {
        /* To shut off LiveView switch to the info screen */
        SetGUIRequestMode(21);
        msleep(1000);
    }
#else
    {
        if (!is_movie_mode()) {
            /* in photo mode, just exit LiveView by "pressing" the LiveView button */
            fake_simple_button(BGMT_LV);
        } else {
            #if defined(CONFIG_5D2) || defined(CONFIG_50D)
            /* on these cameras, pressing the LiveView button won't start recording */
            fake_simple_button(BGMT_LV);
            #else
            /* in movie mode, pressing LiveView would start recording,
             * so go to PLAY mode instead */
            enter_play_mode();
            #endif
        }
        msleep(1000);
    }
#endif
}

static CONFIG_INT("shutter.lock", shutter_lock, 0);
static CONFIG_INT("shutter.lock.value", shutter_lock_value, 0);

#ifdef FEATURE_SHUTTER_LOCK
static void
shutter_lock_print(
    void *          priv,
    int         x,
    int         y,
    int         selected
)
{
    bmp_printf(
        selected ? MENU_FONT_SEL : MENU_FONT,
        x, y,
        "Shutter Lock  : %s",
        shutter_lock ? "ON" : "OFF"
    );
}

static void shutter_lock_step()
{
    if (is_movie_mode()) // no effect in photo mode
    {
        int shutter = lens_info.raw_shutter;
        if (shutter_lock_value == 0) shutter_lock_value = shutter; // make sure it's some valid value
        if (!gui_menu_shown()) // lock shutter
        {
            if (shutter != shutter_lock_value) // i.e. revert it if changed
            {
                //~ lens_set_rawaperture(COERCE(lens_info.raw_aperture + shutter - shutter_lock_value, 16, 96));
                msleep(100);
                lens_set_rawshutter(shutter_lock_value);
                msleep(100);
            }
        }
        else
            shutter_lock_value = shutter; // accept change from ML menu
    }
}
#endif

#ifdef CONFIG_MOVIE_RECORDING_50D_SHUTTER_HACK

CONFIG_INT("shutter.btn.rec", shutter_btn_rec, 1);

void shutter_btn_rec_do(int rec)
{
    if (shutter_btn_rec == 1)
    {
        if (rec) gui_uilock(UILOCK_SHUTTER);
        else gui_uilock(UILOCK_NONE);
    }
    else if (shutter_btn_rec == 2)
    {
        if (rec) SW1(1,0);
        else SW1(0,0);
    }
}
#endif

int movie_was_stopped_by_set = 0;

static int wait_for_lv_err_msg(int wait) // 1 = msg appeared, 0 = did not appear
{
    extern thunk ErrCardForLVApp_handler;
    for(int i = 0; i <= wait/20; i++)
    {
        if((intptr_t)get_current_dialog_handler() == (intptr_t)&ErrCardForLVApp_handler)
        {
            return 1;
        }
        msleep(20);
    }
    return 0;
}

#if defined(FEATURE_OVERRIDE_MOVIE_30_MIN_LIMIT) && defined(MVR_WRITER_PATCHES_LIGHT)
void mov_time_limit_step(void);
#endif

#ifdef FEATURE_HDMI_DUAL_REC
// REC to the card while Canon shows LV on the camera screen and on HDMI
// together (HDMI_DUAL_REC_PATCHES, consts.h). Canon reads the patched code
// only at REC start, so the patches go in or out whenever not recording.
static CONFIG_INT("movie.hdmi_dual_rec", hdmi_dual_rec, 0);
static int hdmi_dual_rec_applied = 0;

#ifdef HDMI_DUAL_REC_NOTICE_FLAG
// With the option ON, Canon's "cannot record to card" notice is wrong, so mark
// it as already shown. With the option OFF, Canon's own value comes back.
// Canon checks the flag 0.4 s after power-on, long before ML reads its config,
// and the notice it opens then (a LV guide that stays) makes the first magnify
// in that LV hang Canon's LV job cancel (Err 70). So the flag is cleared before
// Canon's init_task (hdmi_dual_rec_boot_hide_notice, init.c); the first step
// after config_load() puts Canon's value back if the option is OFF.
static int hdmi_dual_rec_notice_saved = -1;

static void hdmi_dual_rec_hide_notice(void)
{
    if (hdmi_dual_rec_notice_saved < 0)
        hdmi_dual_rec_notice_saved = MEM(HDMI_DUAL_REC_NOTICE_FLAG);
    MEM(HDMI_DUAL_REC_NOTICE_FLAG) = 0;
}

/* before Canon's init_task: only memory, no DryOS calls. Canon's .data is
 * already in RAM there (initial value 1); anything else is left alone */
void hdmi_dual_rec_boot_hide_notice(void)
{
    if (MEM(HDMI_DUAL_REC_NOTICE_FLAG) == 1)
        hdmi_dual_rec_hide_notice();
}

static void hdmi_dual_rec_update_notice(void)
{
    if (hdmi_dual_rec)
        hdmi_dual_rec_hide_notice();
    else if (hdmi_dual_rec_notice_saved >= 0)
    {
        MEM(HDMI_DUAL_REC_NOTICE_FLAG) = hdmi_dual_rec_notice_saved;
        hdmi_dual_rec_notice_saved = -1;
    }
}
#endif

static void hdmi_dual_rec_update_patches(void)
{
    static const struct { uint32_t addr, old_value, new_value, is_instruction; }
        p[] = HDMI_DUAL_REC_PATCHES;
#ifdef HDMI_DUAL_REC_NOTICE_FLAG
    hdmi_dual_rec_update_notice();
#endif
    if (hdmi_dual_rec == hdmi_dual_rec_applied || RECORDING)
        return;
    for (int i = 0; i < COUNT(p); i++)
        unpatch_memory(p[i].addr);
    hdmi_dual_rec_applied = 0;
    if (!hdmi_dual_rec)
        return;
    struct patch patches[COUNT(p)];
    for (int i = 0; i < COUNT(p); i++)
        patches[i] = (struct patch) {
            .addr = (uint8_t *)p[i].addr,
            .old_value = p[i].old_value,
            .new_value = p[i].new_value,
            .size = 4,
            .is_instruction = p[i].is_instruction,
            .description = "REC with HDMI + screen",
        };
    int err = 0;
#ifdef CONFIG_MMU_RUNTIME_PAGES_MAX
    for (int attempt = 0; attempt < 2; attempt++)
    {
        mmu_reserve_pages_for_patches(patches, COUNT(p));
        err = apply_patches(patches, COUNT(p));
        if (!(err & E_PATCH_BAD_MMU_PAGE))
            break;
    }
#else
    err = apply_patches(patches, COUNT(p));
#endif
    if (err)
    {
        hdmi_dual_rec = 0;
        NotifyBox(5000, "HDMI + screen REC patch failed (0x%x)", err);
        return;
    }
    hdmi_dual_rec_applied = 1;
}

/* 1 if a REC started now goes to the card too with camera screen + HDMI */
int hdmi_dual_rec_active(void)
{
    return hdmi_dual_rec_applied;
}

static MENU_UPDATE_FUNC(hdmi_dual_rec_display)
{
    if (hdmi_dual_rec && hdmi_dual_rec != hdmi_dual_rec_applied)
        MENU_SET_WARNING(MENU_WARN_INFO, "Takes effect after this recording.");
    else if (HDMI_DUAL_OUTPUT_ACTIVE())     /* Canon's HDMI display setting, cable or not */
        MENU_SET_WARNING(MENU_WARN_INFO, hdmi_dual_rec
            ? "Camera + monitor: the card records too (Canon shows HDMI)."
            : "Camera + monitor: Canon records nothing to the card.");
}
#endif

#ifdef FEATURE_SHUTTER_ANGLE
/* Movie > Shutter: instead of Canon's shutter, an angle of the frame, kept when the frame rate
 * changes, or a speed in steps of one sensor line (Fine: to match the flicker of LED lights and
 * screens). One setting, so never both; exact to one sensor line. The platform gives the frame's exposure in lines, the
 * line time and a line count that replaces Canon's in every frame while it is not 0
 * (CONFIG_FRAME_SHUTTER_LINES; R6: Canon's lv_debug_acc word). Movie M only: Canon's AE
 * does not know the override, so in other modes it would fight it; Canon's shutter setting
 * has no effect while ML's is set. The override is cleared outside movie M, outside
 * LiveView and when OFF, so photos and other modes are never affected. */
#ifndef CONFIG_FRAME_SHUTTER_LINES
#error FEATURE_SHUTTER_ANGLE needs CONFIG_FRAME_SHUTTER_LINES
#endif
/* The menu chooses the mode; the angle or the speed is set in the submenu or with the main dial
 * (handle_shutter_angle_dial) and kept across power cycles (180 degrees at first). */
enum { SHUTTER_CANON, SHUTTER_ANGLE, SHUTTER_FINE };
static CONFIG_INT("movie.shutter.angle.on", shutter_mode, SHUTTER_CANON);
static int shutter_mode_now;            /* in use: follows shutter_mode (shutter_angle_step) */
/* Fine: the exposure in ns, and Canon's setting it started from; 0: start from Canon's */
static CONFIG_INT("movie.shutter.fine.ns", shutter_fine_ns, 0);
static CONFIG_INT("movie.shutter.fine.tv", shutter_fine_tv, 0);
static CONFIG_INT("movie.shutter.angle.idx", shutter_angle_idx, 3);
static const int shutter_angles_x10[] = { 0, 3600, 2700, 1800, 1728, 1440, 900, 450 };
/* 1: the main dial steps the angle or the fine speed while ML's shutter is on; 0: the dial keeps
 * the function Canon's Customize Dials gives it (e.g. aperture) */
static CONFIG_INT("movie.shutter.angle.dial", shutter_angle_dial, 1);

/* shutter angle in tenths of a degree that ML keeps, or 0 */
int shutter_angle_get_x10(void)
{
    if (shutter_mode_now != SHUTTER_ANGLE) return 0;
    if (shutter_angle_idx <= 0 || shutter_angle_idx >= COUNT(shutter_angles_x10)) return 0;
    return shutter_angles_x10[shutter_angle_idx];
}

/* 1 while ML's angle or fine speed replaces Canon's shutter */
int shutter_angle_active(void)
{
    return FRAME_SHUTTER_LINES_OVERRIDE != 0 && is_movie_mode();    /* photos: photo_shutter.c */
}

/* the recorded frame rate x1000. High frame rate movies (100 / 119.88p) are set as the clip they
 * play as, 25 / 29.97p: 4x slower; in standby the sensor runs at half their rate */
static int shutter_fps_x1000(void)
{
    int fps = fps_get_current_x1000();
    #ifdef MVR_IS_HIGH_FRAME_RATE
    if (fps < 30000 && video_mode_resolution == 0 && MVR_IS_HIGH_FRAME_RATE()) fps *= 4;
    #endif
    return fps;
}

/* 100 / an exposure of so many lines: 5020 = 1/50.20 */
static int shutter_lines_to_x100(int lines)
{
    uint32_t t = (uint32_t) lines * FRAME_LINE_TIME_X100;
    return t ? (int) ((10000000000ull + t / 2) / t) : 0;
}

/* the same as text, without "1/": with the decimals that a step of one line changes */
void shutter_fine_format(char * buf, int len, int x100)
{
    if (x100 < 10000) snprintf(buf, len, "%d.%02d", x100 / 100, x100 % 100);
    else if (x100 < 100000) snprintf(buf, len, "%d.%d", x100 / 100, x100 / 10 % 10);
    else snprintf(buf, len, "%d", (x100 + 50) / 100);
}

static int shutter_angle_lines(void)
{
    int a = shutter_angle_get_x10();
    int fps = shutter_fps_x1000();
    int line_x100 = FRAME_LINE_TIME_X100;           /* 10 ns units */
    int vd = FRAME_VD_LINES;
    int lines = 0;
    if (fps <= 0 || line_x100 <= 0 || vd <= 0) return 0;
    /* angle: exposure = angle / 360 / fps; in lines: s * 1e8 / line_x100 */
    if (a)
        lines = (int) roundf((a / 3600.0f) * 1000.0f / fps * 1e8f / line_x100);
    else if (shutter_mode_now == SHUTTER_FINE && shutter_fine_ns > 0)
        lines = (shutter_fine_ns / 10 + line_x100 / 2) / line_x100;
    else
        return 0;
    /* at most the frame, less 2 lines (360 deg: Canon rounds anything over its VD) */
    return COERCE(lines, 1, vd - 2);
}

/* the fine speed in use, as shutter_lines_to_x100; 0: not in use */
int shutter_fine_get_x100(void)
{
    return shutter_mode_now == SHUTTER_FINE && shutter_angle_active()
        ? shutter_lines_to_x100(FRAME_SHUTTER_LINES_OVERRIDE) : 0;
}

/* "times" steps of one sensor line, or to another exposure in ns; > 0: shorter */
static void shutter_fine_change(int times, int ns)
{
    int line_x100 = FRAME_LINE_TIME_X100, vd = FRAME_VD_LINES;
    if (line_x100 <= 0 || vd <= 3) return;
    int lines = ns ? (ns / 10 + line_x100 / 2) / line_x100 : shutter_angle_lines() - times;
    lines = COERCE(lines, 3, vd - 2);
    shutter_fine_ns = lines * line_x100 * 10;
}

#ifdef LV_TV_TEXT_FUNC
/* The shutter speed on Canon's LiveView screens while an angle is set: Canon's setting is not
 * used then, so its field shows the real speed (e.g. 1/47.9). The hook runs Canon's function,
 * then writes ML's value over its text; with the angle OFF it leaves Canon's. Canon still
 * places, colours and hides the field. */
#define LV_TV_STR_(...) #__VA_ARGS__
#define LV_TV_STR(...) LV_TV_STR_(__VA_ARGS__)

/* Canon's function: its first 8 bytes (they do not depend on their address), then a jump to
 * the rest of it */
extern int lv_tv_text_canon(char * buf, int with_1_over);
asm(
    ".pushsection .text\n"
    ".syntax unified\n"
    ".thumb\n"
    ".align 2\n"
    ".global lv_tv_text_canon\n"
    ".type lv_tv_text_canon, %function\n"
    ".thumb_func\n"
    "lv_tv_text_canon:\n"
    "    .byte " LV_TV_STR(LV_TV_TEXT_FUNC_BYTES) "\n"
    "    ldr.w   pc, [pc, #0]\n"            /* at +8, word aligned: the literal follows */
    "    .word   " LV_TV_STR(LV_TV_TEXT_FUNC) " + 8 + 1\n"
    ".size lv_tv_text_canon, . - lv_tv_text_canon\n"
    ".popsection\n"
);

static volatile int lv_tv_x10;          /* 10 / the real shutter speed; 0: Canon's text */
static volatile int lv_tv_fine;         /* 1: always with the decimal (1/50.0) */

static int __attribute__((used)) lv_tv_text_hook(char * buf, int with_1_over)
{
    /* in CtrlSrv, Canon's GUI task: no locks, no allocation */
    int r = lv_tv_text_canon(buf, with_1_over);
    int x10 = lv_tv_x10;
    if (r != 1 || with_1_over != 1 || !x10 || buf[0] != '1' || buf[1] != '/') return r;
    char text[16];
    if (x10 >= 1000) snprintf(text, sizeof(text), "1/%d", (x10 + 5) / 10);
    else if (x10 % 10 || lv_tv_fine) snprintf(text, sizeof(text), "1/%d.%d", x10 / 10, x10 % 10);
    else snprintf(text, sizeof(text), "1/%d", x10 / 10);
    if (strlen(text) <= LV_TV_TEXT_MAX) memcpy(buf, text, strlen(text) + 1);
    return r;
}

extern int CtrlSrv_SetTimerAfter(int delay_ms, void (*cbr)(int, void *), void (*overrun_cbr)(int, void *), void *arg);
extern volatile uint32_t winsys_state[];
static volatile int lv_tv_redraw_pending;

/* in CtrlSrv: Canon draws the field again (it does so by itself only when its own setting
 * changes) */
static void lv_tv_redraw_cbr(int unused, void * arg)
{
    int tries = (int) arg;
    /* Canon's transfer deferred, a refresh batch open or the refresh off: a little later */
    int busy = winsys_state[2] || winsys_state[3] || winsys_state[4];
    if (busy && tries < 25 && DISPLAY_IS_ON &&
        !(CtrlSrv_SetTimerAfter(20, lv_tv_redraw_cbr, lv_tv_redraw_cbr, (void *)(tries + 1)) & 1))
        return;
    uint32_t dlg = LV_DIALOG;
    if (!busy && dlg && lv && DISPLAY_IS_ON && !ml_shutdown_requested)
    {
        LV_TV_FIELD_DRAW(dlg);
        LV_DIALOG_FLUSH(dlg);
    }
    lv_tv_redraw_pending = 0;
}

/* from shutter_angle_step, with ML's shutter set or not; photo_x100: the fine speed of photos */
static void lv_tv_text_step(int active, int photo_x100)
{
    static int state;                   /* the hook: 0 not yet, 1 installed, -1 refused */
    static int shown;                   /* the value of the last redraw */
    int x10 = 0, a = photo_x100 ? 0 : shutter_angle_get_x10();
    if (photo_x100)
        x10 = (photo_x100 + 5) / 10;
    else if (active && a)
        x10 = shutter_fps_x1000() * 36 / a;         /* from the angle itself: 1/50, not 1/49.97 */
    else if (active)
        x10 = (shutter_fine_get_x100() + 5) / 10;
    if (!state && x10 && !RECORDING)
    {
        static const uint8_t canon_code[8] = { LV_TV_TEXT_FUNC_BYTES };
        struct function_hook_patch hook = {
            .patch_addr = LV_TV_TEXT_FUNC,
            .target_function_addr = (uint32_t) lv_tv_text_hook,
            .description = "Shutter angle: Canon's shutter speed",
        };
        memcpy(hook.orig_content, canon_code, sizeof(canon_code));
        static uint8_t hook_code[8];
        struct patch p;
        convert_f_patch_to_patch(&hook, &p, hook_code);
        int err = 0;
        #ifdef CONFIG_MMU_RUNTIME_PAGES_MAX
        err = mmu_reserve_pages_for_patches(&p, 1);
        #endif
        if (!err) err = apply_patches(&p, 1);
        state = err ? -1 : 1;
        printf("[shutter angle] Canon's shutter speed: %s (%d)\n", err ? "refused" : "on", err);
    }
    if (state != 1) return;
    lv_tv_fine = photo_x100 || (active && !a);
    lv_tv_x10 = x10;
    if (x10 == shown || lv_tv_redraw_pending || !lv || !liveview_display_idle() || gui_menu_shown()) return;
    lv_tv_redraw_pending = 1;
    if (CtrlSrv_SetTimerAfter(10, lv_tv_redraw_cbr, lv_tv_redraw_cbr, 0) & 1) lv_tv_redraw_pending = 0;
    else shown = x10;
}
#endif

static void shutter_angle_step(void)
{
    /* the menu goes from Canon to Fine through Angle: take a mode once it stays for a moment */
    static int seen = -1, since;
    int ms = get_ms_clock();
    if (shutter_mode != seen) { seen = shutter_mode; since = ms; }
    if (!gui_menu_shown() || ms - since > 500) shutter_mode_now = seen;

    /* Canon's own exposure, once ML's has been off for some frames */
    static int canon_ns, canon_tv, ml_ms;
    int movie_m = lv && is_movie_mode() && shooting_mode == SHOOTMODE_M;
    int tv = lens_info.raw_shutter;
    if (!movie_m || FRAME_SHUTTER_LINES_OVERRIDE) ml_ms = ms;
    else if (ms - ml_ms > 300)
    {
        canon_ns = FRAME_SHUTTER_LINES * FRAME_LINE_TIME_X100 * 10;
        canon_tv = tv;
    }

    #ifdef FEATURE_PHOTO_FINE_SHUTTER
    /* Shoot > Fine shutter has the override word while it is in use */
    if (photo_shutter_step())
    {
        #ifdef LV_TV_TEXT_FUNC
        lv_tv_text_step(0, photo_shutter_x100());
        #endif
        return;
    }
    #endif

    int lines = movie_m && shutter_mode_now ? shutter_angle_lines() : 0;
    /* Fine starts from Canon's speed: the first time, and when Canon's setting was changed since */
    if (movie_m && shutter_mode_now == SHUTTER_FINE && (!shutter_fine_ns || shutter_fine_tv != tv))
    {
        if (canon_ns && canon_tv == tv)
        {
            shutter_fine_change(0, canon_ns);
            shutter_fine_tv = tv;
            lines = shutter_angle_lines();
        }
        else lines = 0;         /* not seen yet: Canon's for a moment */
    }
    /* also while recording: the line time may change at the REC start (R6: Canon's low
     * resolution standby LV, 42.22 us lines, then the recording sensor mode), and the main
     * dial can change the angle during a clip (handle_shutter_angle_dial). This task runs
     * every 50 ms in REC, so at most the clip's first frames can have the standby count */
    if ((int) FRAME_SHUTTER_LINES_OVERRIDE != lines)
        FRAME_SHUTTER_LINES_OVERRIDE = lines;
    #ifdef LV_TV_TEXT_FUNC
    lv_tv_text_step(lines != 0, 0);
    #endif
}

/* Main dial in LiveView: while ML's shutter is on and Main dial is "ML shutter", it steps
 * through the angles, or the fine speed by one sensor line, instead of the dial's Canon function
 * (by default Canon's shutter, not used then). Clockwise = shorter exposure, as Canon's shutter.
 * It stops at the ends: Canon's shutter stays in the menu, so the dial never gives it back by
 * accident. Also while recording: the new value reaches the sensor at the next
 * shutter_angle_step (50 ms). With a menu or a Canon dialog open, with ML's shutter off or with
 * Main dial "Default", the dial is Canon's.
 * On R6 Canon's CameraConductor changes Tv itself before the GUI event: the platform's
 * dial judge hook (mmu_patches.h) asks shutter_angle_owns_main_dial() and then only
 * forwards the dial to the GUI, where this handler takes it. */
int shutter_angle_owns_main_dial(void)
{
    /* called from Canon's CC task: globals only */
    return shutter_mode_now && shutter_angle_dial && shutter_angle_active();
}

int handle_shutter_angle_dial(struct event * event)
{
    if (event->param != BGMT_WHEEL_LEFT && event->param != BGMT_WHEEL_RIGHT)
        return 1;
    if (!shutter_angle_owns_main_dial())
        return 1;
    if (!liveview_display_idle())
        return 1;
    int clicks = MAX(event->arg, 1);
    if (event->param != BGMT_WHEEL_RIGHT) clicks = -clicks;
    if (shutter_mode_now == SHUTTER_FINE)
    {
        shutter_fine_change(clicks, 0);
        return 0;       /* Canon's shutter field and ML's bar show it */
    }
    int idx = shutter_angle_idx + clicks;
    shutter_angle_idx = COERCE(idx, 1, COUNT(shutter_angles_x10) - 1);
    int a = shutter_angle_get_x10();
    if (a % 10) NotifyBox(1500, "Shutter angle %d.%d" SYM_DEGREE, a / 10, a % 10);
    else NotifyBox(1500, "Shutter angle %d" SYM_DEGREE, a / 10);
    return 0;
}

/* the saved fine speed x100, in use or not; 0: none yet */
static int shutter_fine_saved_x100(void)
{
    int x100 = shutter_fine_get_x100();
    if (!x100 && shutter_fine_ns > 0) x100 = (int) ((100000000000ull + shutter_fine_ns / 2) / shutter_fine_ns);
    return x100;
}

/* the submenu's coarse step, 1/3 stop; the main dial goes line by line */
static MENU_SELECT_FUNC(shutter_fine_toggle)
{
    if (!shutter_fine_ns) return;
    shutter_fine_change(0, (int) (delta > 0 ? shutter_fine_ns / 1.259921f : MIN(shutter_fine_ns, 800000000) * 1.259921f));
    /* set by hand: it stays, also if Canon's setting was changed while Fine was off */
    shutter_fine_tv = lens_info.raw_shutter;
}

static MENU_UPDATE_FUNC(shutter_fine_display)
{
    int x100 = shutter_fine_saved_x100();
    char speed[12];
    shutter_fine_format(speed, sizeof(speed), x100);
    if (x100) MENU_SET_VALUE("1/%s", speed);
    else MENU_SET_VALUE("Default");
}

static MENU_UPDATE_FUNC(shutter_angle_display)
{
    int a = shutter_angles_x10[COERCE(shutter_angle_idx, 1, COUNT(shutter_angles_x10) - 1)];
    int x100 = shutter_fine_saved_x100();
    if (shutter_mode == SHUTTER_CANON)
        return;
    if (shutter_mode == SHUTTER_FINE)
    {
        char speed[12];
        shutter_fine_format(speed, sizeof(speed), x100);
        if (x100) MENU_SET_VALUE("Fine, 1/%s", speed);
    }
    else if (a % 10) MENU_SET_VALUE("Angle, %d.%d" SYM_DEGREE, a / 10, a % 10);
    else MENU_SET_VALUE("Angle, %d" SYM_DEGREE, a / 10);
    if (!is_movie_mode() || shooting_mode != SHOOTMODE_M)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Movie mode M only.");
    else
    {
        int lines = shutter_angle_lines();
        int r_x100 = shutter_lines_to_x100(lines);      /* 1 / exposure, x100 */
        if (r_x100)
        {
            MENU_SET_WARNING(MENU_WARN_INFO, "Exposure 1/%d.%02d s, %d lines. Canon's shutter not used.",
                             r_x100 / 100, r_x100 % 100, lines);
        }
    }
}
#endif

#ifdef FEATURE_TALLY_LIGHT
void tally_light_step();
#endif

#ifdef MVR_TIME_LIMIT_STOP_CALLER
void mov_time_limit_stop_step();
void press_rec_button();
#endif

#ifdef FEATURE_REC_FROM_PHOTO
#include "rec_from_photo.h"
#endif

void movtweak_step()
{
    #ifdef CONFIG_ALLOCMEM_REWIND
    /* keep Canon's small blocks at the bottom of its pool, so that the large free region
     * stays whole (every 50 ms: one lock and one store) */
    extern void _AllocateMemoryRewind(void);
    _AllocateMemoryRewind();
    #endif

    #ifdef CONFIG_LV_AF_SQUEEZE
    /* Canon's AF frames and touch on the desqueezed image (platform code) */
    extern void lv_af_squeeze_step(void);
    lv_af_squeeze_step();
    #endif

    #ifdef FEATURE_MOVIE_REC_KEY
    movie_rec_halfshutter_step();
    #endif

    #if defined(FEATURE_OVERRIDE_MOVIE_30_MIN_LIMIT) && defined(MVR_WRITER_PATCHES_LIGHT)
    mov_time_limit_step();
    #endif

    #if defined(CONFIG_MMU_REMAP) && defined(CONFIG_MMU_RUNTIME_PAGES_MAX)
    // remapped ROM pages and memory blocks that features no longer use go back
    mmu_release_step(RECORDING);
    #endif

    #ifdef FEATURE_HDMI_DUAL_REC
    hdmi_dual_rec_update_patches();
    #endif

    #ifdef FEATURE_SHUTTER_ANGLE
    shutter_angle_step();
    #endif

    #ifdef FEATURE_TALLY_LIGHT
    tally_light_step();
    #endif

    #ifdef FEATURE_REC_FROM_PHOTO
    rec_from_photo_step();
    #endif

    #if defined(FEATURE_MOVIE_RESTART) && defined(MVR_TIME_LIMIT_STOP_CALLER)
    mov_time_limit_stop_step();
    #elif defined(FEATURE_MOVIE_RESTART)
        static int recording_prev = 0;
        
        #if defined(CONFIG_5D2) || defined(CONFIG_50D) || defined(CONFIG_7D)
        if(!RECORDING_H264 && recording_prev && !movie_was_stopped_by_set) // see also gui.c
        #else
        if(!RECORDING_H264 && recording_prev && wait_for_lv_err_msg(0))
        #endif
        {
            if (movie_restart)
            {
                msleep(500);
                movie_start();
            }
        }
        recording_prev = RECORDING_H264;

        if(!RECORDING_H264)
        {
            movie_was_stopped_by_set = 0;
        }
    #endif
        
        if (is_movie_mode())
        {
            #ifdef CONFIG_WB_WORKAROUND
            kelvin_wb_workaround_step();
            #endif
            
            #ifdef FEATURE_SHUTTER_LOCK
            if (shutter_lock) shutter_lock_step();
            #endif
        }

        #ifdef FEATURE_FORCE_LIVEVIEW
        if ((enable_liveview && GUIMODE_MOVIE_PRESS_LV_TO_RESUME) ||
            (enable_liveview == 2 && GUIMODE_MOVIE_ENSURE_A_LENS_IS_ATTACHED))
        {
            msleep(200);
            // double-check
            if ((enable_liveview && GUIMODE_MOVIE_PRESS_LV_TO_RESUME) ||
                (enable_liveview == 2 && GUIMODE_MOVIE_ENSURE_A_LENS_IS_ATTACHED))
                force_liveview();
        }
        #endif

        //~ update_lvae_for_autoiso_n_displaygain();
        
        #ifdef FEATURE_FORCE_HDMI_VGA
        if (hdmi_force_vga && is_movie_mode() && (lv || PLAY_MODE) && !gui_menu_shown())
        {
            if (hdmi_code >= 5)
            {
                msleep(1000);
                gui_uilock(UILOCK_EVERYTHING);
                BMP_LOCK(
                    ChangeHDMIOutputSizeToVGA();
                    msleep(300);
                )
                msleep(2000);
                gui_uilock(UILOCK_NONE);
                msleep(5000);
            }
        }
        #endif
}

static CONFIG_INT("screen_layout.lcd", screen_layout_lcd, SCREENLAYOUT_3_2_or_4_3);
static CONFIG_INT("screen_layout.ext", screen_layout_ext, SCREENLAYOUT_16_10);
int* get_screen_layout_ptr() { return EXT_MONITOR_CONNECTED ? &screen_layout_ext : &screen_layout_lcd; }
int get_screen_layout() 
{
    int s = (int) *get_screen_layout_ptr();
    if (s == SCREENLAYOUT_4_3)
    {
        // the 4:3 layout is not suitable for 640x480, or when histograms are turned off
        // use the bottom 3:2 in those cases
        if (is_movie_mode() && video_mode_resolution > 1) return SCREENLAYOUT_UNDER_3_2;
        if (!histogram_or_small_waveform_enabled()) return SCREENLAYOUT_UNDER_3_2; 
        return s;
    }
    return s;
}

#ifdef FEATURE_SCREEN_LAYOUT

int screen_layout_menu_index;
MENU_UPDATE_FUNC(screen_layout_update)
{
    screen_layout_menu_index = *get_screen_layout_ptr();
}

void screen_layout_toggle(void* priv, int delta) 
{ 
    menu_numeric_toggle(get_screen_layout_ptr(), delta, 0, 4);
    screen_layout_menu_index = *get_screen_layout_ptr();
}
#endif

#ifdef FEATURE_MOVIE_RECORDING_50D

static MENU_UPDATE_FUNC(lv_movie_print)
{
    MENU_SET_VALUE(
        lv_movie_select != 2 ? "Disabled" :
        video_mode_resolution == 0 ? "1920x1080, 30fps" : 
        video_mode_resolution == 2 ? "640x480, 30fps" : "Invalid"
    );
    MENU_SET_ENABLED(lv_movie_select == 2);
}

void lv_movie_toggle(void* priv, int delta)
{
    int newvalue = lv_movie_select == 2 ? 1 : 2;
    GUI_SetLvMode(newvalue);
    if (newvalue == 2) GUI_SetMovieSize_b(1);
}

void lv_movie_size_toggle(void* priv, int delta)
{
    int s = video_mode_resolution ? 0 : 2;
    GUI_SetMovieSize_a(s);
}
#endif

#ifdef CONFIG_BLUE_LED
CONFIG_INT("rec.notify", rec_notify, 3);
#else
CONFIG_INT("rec.notify", rec_notify, 0);
#endif

#ifdef FEATURE_REC_NOTIFY

#ifdef FEATURE_CROPMARKS
/* thickness of the red REC frame, here and on the info screen with HDMI (tweaks.c) */
CONFIG_INT("rec.frame.size", rec_frame_size, 8);
#define REC_FRAME_SIZE_MAX 16

int get_rec_frame_size()
{
    return COERCE(rec_frame_size, 1, REC_FRAME_SIZE_MAX);
}

#ifdef FEATURE_VRAM_RGBA
/* opacity of the frame over the image, in steps of 10% */
CONFIG_INT("rec.frame.opacity", rec_frame_opacity, 10);

int get_rec_frame_alpha()
{
    return COERCE(rec_frame_opacity, 1, 10) * 255 / 10;
}
#endif

/* for rec_frame_draw (cropmarks.c): 0 = no frame */
int rec_frame_size_now()
{
    return rec_notify == RECNOTIFY_FRAME || rec_notify == RECNOTIFY_FRAME_TEXT ? get_rec_frame_size() : 0;
}
#endif

void rec_notify_continuous(int called_from_menu)
{
    if (!is_movie_mode()) return;

    if (RECNOTIFY_LED) // this is non-graphical notification, should also run when display is off
    {
        static int k = 0;
        k++;
        if (k % 10 == 0) // edled may take a while to process, don't try it often
        {
            if (RECORDING) info_led_on();
        }
    }

    if (!zebra_should_run()) return;
    if (gui_menu_shown() && !called_from_menu) return;

    get_yuv422_vram();

    static int prev = 0;

    #ifdef FEATURE_CROPMARKS
    /* the red frame removes itself: no full redraw at REC start / stop */
    extern void rec_frame_draw();
    BMP_LOCK( rec_frame_draw(); )
    #endif
    if (rec_notify != RECNOTIFY_CROSSOUT && !RECNOTIFY_HAS_TEXT)
    {
        prev = RECORDING_STATE;
        return;
    }

    if (rec_notify == RECNOTIFY_CROSSOUT)
    {
        if (NOT_RECORDING)
        {
            int xc = os.x0 + os.x_ex/2;
            int yc = os.y0 + os.y_ex/2;
            int rx = os.y_ex * 6/10;
            int ry = rx * 9/16; 
            bmp_printf(
                SHADOW_FONT(FONT(FONT_MED, COLOR_WHITE, COLOR_RED)) | FONT_ALIGN_CENTER | FONT_EXPAND(4), 
                xc, yc - ry - font_med.height,
                "NOT RECORDING"
            );
            bmp_draw_rect(COLOR_RED, xc - rx, yc - ry, rx * 2, ry * 2);
            bmp_draw_rect(COLOR_WHITE, xc - rx + 1, yc - ry + 1, rx * 2 - 2, ry * 2 - 2);
            draw_line(xc + rx, yc - ry, xc - rx, yc + ry, COLOR_RED);
            draw_line(xc + rx, yc - ry + 1, xc - rx, yc + ry + 1, COLOR_WHITE);
        }
    }
    else if (RECNOTIFY_HAS_TEXT)
    {
            int screen_layout_menu_index = *get_screen_layout_ptr();
            int rec_indic_x = os.x_max;
            int rec_indic_y = get_ml_topbar_pos() + 32;
            if (screen_layout_menu_index > 2) rec_indic_y = rec_indic_y - 60; // bottom modes need shifting up
            #ifdef FEATURE_CROPMARKS
            /* inside the red frame, or the two would draw over each other */
            extern void rec_frame_inside(int * right, int * top);
            rec_frame_inside(&rec_indic_x, &rec_indic_y);
            #endif
            #ifdef FEATURE_VERTICAL_INFO
            extern int vertical_info_margin();
            rec_indic_x = MIN(rec_indic_x, os.x_max - vertical_info_margin());
            #endif
            if (RECORDING)
            {
                bmp_printf(
                FONT(FONT_MED_LARGE, COLOR_WHITE, COLOR_RED),
                rec_indic_x - 5 * font_med.width, // substracted some pixels to hide the red dot in top 3:2 and top 16:9
                rec_indic_y,
                "REC"
                );
            }
            else
                bmp_printf(
                FONT_MED_LARGE,
                rec_indic_x - 6 * font_med.width + 5, // align with ML bars
                rec_indic_y,
                "STBY"
                );       
    }
    
    if (prev != RECORDING_STATE) redraw();
    prev = RECORDING_STATE;
}

void rec_notify_trigger(int rec)
{
    if (RECNOTIFY_BEEP)
    {
        if (rec != 2) { unsafe_beep(); }
        if (!rec) { msleep(200); unsafe_beep(); }
    }

    if (RECNOTIFY_LED)
    {
        if (rec != 2) info_led_on();
        if (!rec) info_led_off();
    }

#ifndef CONFIG_50D
    if (rec == 1 && sound_recording_mode == 1 && !fps_should_record_wav())
        NotifyBox(1000, "Sound is disabled.");
#endif
}
#endif


#ifdef FEATURE_TALLY_LIGHT
/* Movie > Tally light: the lamp on the front of the camera, steady while recording
 * and / or blinking as a warning. As Canon does on the cameras that have it (R5 II, R1):
 * slow blink with 6 minutes of recording or less left on the card, fast blink with a low
 * battery or (almost) no space. The lamp keeps the rhythm by itself: one message per change. */
#define TALLY_REC  1        /* bits of the setting: the menu's choices are 0..3 */
#define TALLY_WARN 2
static CONFIG_INT("tally.light", tally_light, 0);
static CONFIG_INT("tally.low", tally_low, 0);     /* the lamp of REC; the warnings are always full */

enum tally_state { TALLY_LAMP_OFF, TALLY_LAMP_ON, TALLY_LAMP_SLOW, TALLY_LAMP_FAST, TALLY_LAMP_LOW };

#define TALLY_CARD_SLOW 360 /* seconds left on the card */
#define TALLY_CARD_FAST 60

extern void front_lamp_set(int on, int on_ms, int off_ms);     /* platform code; 0 ms = steady */

static void tally_lamp_set(enum tally_state state)
{
    /* low: the lamp has one brightness, but 1 ms on (its shortest) and 29 off look like a steady
     * light with 3% of it (tested on camera). With a longer pause it's seen to blink. */
    static const uint16_t on_off_ms[][2] = {
        [TALLY_LAMP_SLOW] = {500, 500}, [TALLY_LAMP_FAST] = {125, 125}, [TALLY_LAMP_LOW] = {1, 29} };
    front_lamp_set(state != TALLY_LAMP_OFF, on_off_ms[state][0], on_off_ms[state][1]);
}

static enum tally_state tally_warning_now()
{
    /* the same levels ML's battery icon shows in red */
    int bat = battery_level_bars;
    #ifdef CONFIG_BATTERY_POWER_CCAPI_LEVELS
    if (bat == 0 || bat == 3) return TALLY_LAMP_FAST;   /* low, none */
    #else
    if (bat == 0) return TALLY_LAMP_FAST;
    #endif

    int left = CARD_REC_TIME_LEFT();        /* -1: no recording possible */
    if (left < TALLY_CARD_FAST) return TALLY_LAMP_FAST;
    if (left <= TALLY_CARD_SLOW) return TALLY_LAMP_SLOW;
    return TALLY_LAMP_OFF;
}

/* checked once a second; it counts once it is the same 3 times in a row, so a value that
 * isn't there yet (power-on, mode change) doesn't blink the lamp */
static enum tally_state tally_warning()
{
    static enum tally_state warning = TALLY_LAMP_OFF, last = TALLY_LAMP_OFF;
    static int same = 0, aux = INT_MIN;
    if (should_run_polling_action(1000, &aux))
    {
        enum tally_state w = tally_warning_now();
        same = (w == last) ? same + 1 : 1;
        last = w;
        if (same >= 3) warning = w;
    }
    return warning;
}

/* from movtweak_step (every 50 ms with the display on or while recording) and at shutdown */
void tally_light_step()
{
    static enum tally_state now = TALLY_LAMP_OFF;
    enum tally_state want = TALLY_LAMP_OFF;

    if (tally_light && lv && is_movie_mode() && !ml_shutdown_requested)
    {
        if (tally_light & TALLY_WARN) want = tally_warning();
        if (want == TALLY_LAMP_OFF && (tally_light & TALLY_REC) && RECORDING)
            want = tally_low ? TALLY_LAMP_LOW : TALLY_LAMP_ON;
    }
    if (want == now) return;
    now = want;
    tally_lamp_set(want);
}
#endif

#ifdef FEATURE_EXPO_OVERRIDE
/**
 * Exposure override mode
 * ======================
 * 
 * This mode bypasses exposure settings (ISO, Tv, Av) and uses some overriden values instead.
 * 
 * It's good for bypassing Canon limits:
 * 
 * - Manual video exposure controls in cameras without it (500D, 50D, 1100D)
 * - 1/25s in movie mode (24p/25p) -> 1/3 stops better in low light
 * - ISO 12800 is allowed in movie mode
 * - No restrictions on certain ISO values and shutter speeds (e.g. on 60D)
 * - Does not have the LiveView underexposure bug with manual lenses
 * - Previews DOF all the time in photo mode
 * 
 * Side effects:
 * 
 * - In photo mode, anything slower than 1/25 seconds will be underexposed in LiveView
 * - No exposure simulation; it's wysiwyg, like in movie mode
 * - You can't use display gain (night vision)
 *  
 * In menu:
 * 
 * - OFF: Canon default mode.
 * - ON: only values from Expo are used; Canon graphics may display other values.
 * 
 */

static struct semaphore * bv_sem = 0;

CONFIG_INT("bv.auto", bv_auto, 0);

static MENU_UPDATE_FUNC(bv_display)
{
    extern int zoom_auto_exposure;

    if (bv_auto == 1 && !CONTROL_BV) 
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING,
            (zoom_auto_exposure && lv_dispsize > 1) ? "Temporarily disabled (auto exposure on zoom)." :
            LVAE_DISP_GAIN ? "Temporarily disabled (display gain active)." :
            "Temporarily disabled."
        );
}

CONFIG_INT("bv.iso", bv_iso, 88);
CONFIG_INT("bv.tv", bv_tv, 111);
CONFIG_INT("bv.av", bv_av, 48);

void bv_enable()
{
    if (CONTROL_BV) return; // already enabled, nothing to do
    
    //~ bmp_printf(FONT_LARGE, 50, 50, "EN     ");
    take_semaphore(bv_sem, 0);

    //~ bmp_printf(FONT_LARGE, 50, 50, "ENable ");
    call("lvae_setcontrolbv", 1);

    int auto_movie = (ae_mode_movie == 0) && is_movie_mode();

    if (auto_movie) // auto movie mode
    {
        bv_apply_tv(bv_tv);
        bv_apply_av(bv_av);
        bv_apply_iso(bv_iso);
    }
    else // manual movie mode or photo mode, try to sync with Canon values
    {
        bv_tv = lens_info.raw_shutter && ABS(lens_info.raw_shutter - bv_tv) > 4 ? lens_info.raw_shutter : bv_tv;
        bv_av = lens_info.raw_aperture ? lens_info.raw_aperture : bv_av;
        bv_iso = lens_info.raw_iso ? lens_info.raw_iso - (get_htp() ? 8 : 0) : bv_iso;
        bv_apply_tv(bv_tv);
        bv_apply_av(bv_av);
        bv_apply_iso(bv_iso);
    }
    
    CONTROL_BV_ZERO = 0;
    bv_update_lensinfo();

    give_semaphore(bv_sem);
}

void bv_disable()
{
    //~ bmp_printf(FONT_LARGE, 50, 50, "DIS    ");
    take_semaphore(bv_sem, 0);

    if (!CONTROL_BV) goto end;
    call("lvae_setcontrolbv", 0);
    CONTROL_BV_TV = CONTROL_BV_AV = CONTROL_BV_ISO = CONTROL_BV_ZERO = 0; // auto
    if (!lv) goto end;
    
    iso_auto_restore_hack();
    set_photo_digital_iso_gain_for_bv(1024);

    //~ bmp_printf(FONT_LARGE, 50, 50, "DISable");

end:
    give_semaphore(bv_sem);
}

void bv_toggle(void* priv, int delta)
{
    menu_numeric_toggle(&bv_auto, delta, 0, 1);
    if (bv_auto) bv_auto_update();
    else bv_disable();
}

PROP_HANDLER(PROP_LIVE_VIEW_VIEWTYPE)
{
    bv_auto_update();
}
#endif

//~ CONFIG_INT("lvae.iso.min", lvae_iso_min, 72);
//~ CONFIG_INT("lvae.iso.max", lvae_iso_max, 104);
//~ CONFIG_INT("lvae.iso.spd", lvae_iso_speed, 10);
//~ CONFIG_INT("lvae.disp.gain", lvae_disp_gain, 0);

CONFIG_INT("iso.smooth", smooth_iso, 0);
static CONFIG_INT("iso.smooth.spd", smooth_iso_speed, 2);

#ifdef FEATURE_GRADUAL_EXPOSURE

#ifndef CONFIG_FRAME_ISO_OVERRIDE
#error This requires CONFIG_FRAME_ISO_OVERRIDE. 
#endif

#ifndef FEATURE_EXPO_ISO_DIGIC
#error This requires FEATURE_EXPO_ISO_DIGIC. 
#endif

void smooth_iso_step()
{
    static int iso_acc = 0;
    if (!smooth_iso) 
    { 
        fps_expo_iso_step();
        iso_acc = 0; return; 
    }
    if (!is_movie_mode()) { iso_acc = 0; return; }
    if (!lv) { iso_acc = 0; return; }
    if (!lens_info.raw_iso) { iso_acc = 0; return; } // no auto iso
    
    static int prev_bv = (int)0xdeadbeef;
    #ifdef FRAME_BV
    int current_bv = FRAME_BV;
    #else
    int current_bv = -(FRAME_ISO & 0xFF);
    #endif
    int current_iso = FRAME_ISO & 0xFF;
    
    //~ static int k = 0; k++;
    
    static int frames_to_skip = 30;
    if (frames_to_skip) { frames_to_skip--; prev_bv = current_bv; return; }
    
    if (prev_bv != current_bv && prev_bv != (int)0xdeadbeef)
    {
        iso_acc -= (prev_bv - current_bv) * (1 << smooth_iso_speed);
        iso_acc = COERCE(iso_acc, -8 * 8 * (1 << smooth_iso_speed), 8 * 8 * (1 << smooth_iso_speed)); // don't correct more than 8 stops (overflow risk)
    }
    if (iso_acc)
    {
        float gf = 1024.0f * powf(2, iso_acc / (8.0f * (1 << smooth_iso_speed)));

        // it's not a good idea to use a digital ISO gain higher than +/- 0.5 EV (noise or pink highlights), 
        // so alter it via FRAME_ISO
        int digic_iso_gain_movie = get_digic_iso_gain_movie();
        #define G_ADJ ((int)roundf(digic_iso_gain_movie ? gf * digic_iso_gain_movie / 1024 : gf))
        int altered_iso = current_iso;
        while (G_ADJ > 861*2 && altered_iso < MAX_ANALOG_ISO) 
        {
            altered_iso += 8;
            gf /= 2;
        }
        while ((G_ADJ < 861 && altered_iso > 80) || (altered_iso > MAX_ANALOG_ISO))
        {
            altered_iso -= 8;
            gf *= 2;
        }
        
        #ifdef CONFIG_FRAME_SHUTTER_OVERRIDE
        // if ISO should go under 100, try a faster shutter speed
                
        int current_shutter = FRAME_SHUTTER_TIMER;
        int altered_shutter = current_shutter;

        while (G_ADJ < 861)
        {
            altered_shutter = MAX(2, altered_shutter / 2);
            gf *= 2;
        }

        if (altered_shutter != current_shutter)
        {
            FRAME_SHUTTER_TIMER = altered_shutter;
        }
        
        // fix imperfect sync
        // only do this when shutter speed is overriden by ML, not by user
        static int prev_shutter = 0;
        static int prev_altered_shutter = 0;
        if (prev_shutter && prev_altered_shutter && 
            prev_altered_shutter != altered_shutter && 
            prev_shutter == current_shutter
            )
        {
            gf = gf * altered_shutter / prev_altered_shutter;
        }
        prev_altered_shutter = altered_shutter;
        prev_shutter = current_shutter;
        
        #endif

        if (altered_iso != current_iso)
        {
            FRAME_ISO = altered_iso | (altered_iso << 8);
        }

        #if defined(CONFIG_5D2) || defined(CONFIG_550D) || defined(CONFIG_50D)
        // FRAME_ISO not synced perfectly, use digital gain to mask the flicker
        static int prev_altered_iso = 0;
        if (prev_altered_iso && prev_altered_iso != altered_iso)
            gf = gf * powf(2, (altered_iso - prev_altered_iso) / 8.0);
        prev_altered_iso = altered_iso;
        
        // also less than perfect sync when shutter speed is changed
        #ifdef FRAME_SHUTTER
        static int prev_tv = 0;
        int tv = FRAME_SHUTTER;
        if (prev_tv && prev_tv != tv)
        {
            gf = gf * powf(2, (prev_tv - tv) / 8.0);
        }
        prev_tv = tv;
        #endif
        #endif


        int g = (int)roundf(COERCE(gf, 1, 1<<20));
        if (g == 1024) g = 1025; // force override 

        set_movie_digital_iso_gain_for_gradual_expo(g);
        if (iso_acc > 0) iso_acc--; else iso_acc++;

    }
    else set_movie_digital_iso_gain_for_gradual_expo(1024);
    
    
    prev_bv = current_bv;
    
    // display a little progress bar

    int x0 = os.x0 + os.x_ex/2;
    int y0 = os.y_max - 2;
    int w = COERCE(iso_acc * 8 / (1 << smooth_iso_speed), -os.x_ex/2, os.x_ex/2);
    static int prev_w = 0;
    if (w || w != prev_w)
    {
        draw_line(x0, y0, x0 + w, y0, iso_acc > 0 ? COLOR_RED : COLOR_LIGHT_BLUE);
        draw_line(x0, y0 + 1, x0 + w, y0 + 1, iso_acc > 0 ? COLOR_RED : COLOR_LIGHT_BLUE);
        if (prev_w != w)
        {
            draw_line(x0 + w, y0, x0 + prev_w, y0, COLOR_BLACK);
            draw_line(x0 + w, y0 + 1, x0 + prev_w, y0 + 1, COLOR_BLACK);
        }
        for (int i = 64; i < ABS(w); i += 64) // mark full stops
        {
            int is = i * SGN(w);
            draw_line(x0 + is, y0, x0 + is, y0 + 1, COLOR_BLACK);
            draw_line(x0 + is + 1, y0, x0 + is + 1, y0 + 1, COLOR_BLACK);
        }
        
        prev_w = w;
    }

}
#endif

#ifdef FEATURE_OVERRIDE_MOVIE_30_MIN_LIMIT
// In seconds. 30 min = Canon's own limit (29:59, 7:29 at high frame rate),
// nothing patched. MOV_TIME_LIMIT_OFF = no limit.
static CONFIG_INT("movie.time_limit", mov_time_limit, 30 * 60);
#define MOV_TIME_LIMIT_OFF 0

// Value patched in for MOV_TIME_LIMIT_OFF. On R6 1.9.0 (not checked on
// other models) Canon stops the clip when the elapsed time in ms, checked
// on whole seconds, equals the limit, and caps the remaining-time display
// at limit / 1000 s. This value is not a multiple of 100 ms, so it never
// matches; it is below 2^31 and reads as 99:59:59 when divided by 1000.
#define MOV_TIME_LIMIT_OFF_MS 359999999

// Canon shows the limit as the remaining time, and on R6 a whole hour
// (60:00) showed as 0:00 (recording itself was fine). Limits in whole half
// hours are one second less, as Canon's own 29:59: 60 min -> 59:59,
// 2 h -> 1:59:59. sec is not MOV_TIME_LIMIT_OFF.
static uint32_t mov_time_limit_ms(int sec)
{
    uint32_t ms = sec * 1000;
    if (sec % (30 * 60) == 0)
        ms -= 1000;
    return ms;
}

#ifdef MVR_WRITER_PATCHES_LIGHT
#ifndef MVR_WRITER_PATCHES
#error "MVR_WRITER_PATCHES_LIGHT is the two-card subset of MVR_WRITER_PATCHES"
#endif
// Two cards recording at once (consts.h): MVR_WRITER_PATCHES_LIGHT and the
// shorter maximums. 1 two cards, 0 one card, -1 not known (yet).
static int mov_rec_two_cards(void)
{
    uint32_t p = MEM(MVR_REC_MEDIA_PTR);
    if (p < 0x1000 || p >= 0x40000000 || (p & 3))
        return -1;
    return (MEM(p + MVR_REC_MEDIA_OFF) & 3) == 3;
}
// the set in place: the light one until the card setting is known
static int mov_two_cards = 1;
#endif

#if defined(MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC) && !defined(MVR_TIME_LIMIT_FUNC)
#error "MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC needs MVR_TIME_LIMIT_FUNC (one limit per frame rate)"
#endif

#ifdef MVR_TIME_LIMIT_FUNC
#ifndef CONFIG_DIGIC_678X
#error "MVR_TIME_LIMIT_FUNC is hooked with function_hook_patch (DIGIC 6/7/8/X)"
#endif
// The limits in ms that mov_time_limit_hook() returns. They are set while
// the hook is out (change_mov_time_limit), and not while recording.
static uint32_t mov_limit_ms;           // up to 30p
static uint32_t mov_limit_high_fps_ms;  // 50p / 59.94p
static uint32_t mov_limit_hfr_ms;       // High Frame Rate

#ifdef MVR_TIME_LIMIT_STOP_CALLER
// 1: the hook ended the clip; 2: the user pressed REC since then, no restart;
// 0 again when the next clip runs, or there is none
static volatile int mov_limit_stop;

// From the GUI task: the REC key. Canon ignores it while it closes the file,
// but the user wants to stop.
void mov_time_limit_rec_key(void)
{
    if (mov_limit_stop && MVR_REC_STATE == 5)
        mov_limit_stop = 2;
}

// a clip has just ended at the limit: Movie Restart may still start the next one
int mov_time_limit_stop_pending(void)
{
    return mov_limit_stop;
}

// From movtweak_step, after a clip that ended at the limit: the next one
// (Movie Restart), or a message, as Canon's own notice does not appear.
// One REC press per call and no waits: other features need this task.
void mov_time_limit_stop_step(void)
{
    static int closed_ms, press_ms, tries;
    int state = MVR_REC_STATE;
    if (!mov_limit_stop)
        return;
    int now = get_ms_clock();
    if (state)
    {
        // 5: Canon is still closing the file (longer clips take longer);
        // else the next clip is running, started here or by the user
        if (state != 5) mov_limit_stop = 0;
        closed_ms = now;
        tries = 0;
        return;
    }
    if (!movie_restart || mov_limit_stop == 2 || !is_movie_mode())
    {
        mov_limit_stop = 0;
        NotifyBox(5000, "Time limit reached: clip saved");
        return;
    }
    if (now - closed_ms > 8000)
    {
        mov_limit_stop = 0;
        NotifyBox(10000, "Movie Restart: recording did not start");
        beep();
        return;
    }
    // Canon takes keys again a moment after the file is closed
    if (!lv || gui_menu_shown() || (icu_uilock & 0xFFFF & ~UILOCK_SHUTTER))
        return;
    // the state changes about 20 ms after the key: a second key later than
    // that can't stop the new clip, this function has already seen it
    if (tries && now - press_ms < 2000)
        return;
    tries++;
    press_ms = now;
    press_rec_button();
}
#endif

// Replaces Canon's MVR_TIME_LIMIT_FUNC (no arguments, returns the limit in
// ms; see consts.h). Canon reads it again each second while recording and
// stops the clip when the elapsed ms equals it, so the value must not change
// during a clip: the frame rate can't change while recording, and neither
// can the menu value. Called from Canon's tasks: no locks, no waits.
static uint32_t mov_time_limit_for_mode(void)
{
    if (MVR_IS_HIGH_FRAME_RATE())
        return mov_limit_hfr_ms;
    // video_mode_fps is rounded (29.97 -> 30, 59.94 -> 60); 0 until the
    // movie setting is known: the shorter limit then
    if (video_mode_fps == 0 || video_mode_fps > 30)
        return mov_limit_high_fps_ms;
    return mov_limit_ms;
}

static uint32_t __attribute__((used, noinline)) mov_time_limit_hook(void)
{
    // the hook is entered with ldr pc from Canon's function entry, so lr is
    // still the return address in Canon's caller
    uint32_t caller = (uint32_t) __builtin_return_address(0);
    uint32_t ms = mov_time_limit_for_mode();
#ifdef MVR_TIME_LIMIT_STOP_CALLER
    // Canon's own stop at the limit ends in a notice that blocks REC: end the
    // clip here, as the REC key does, and never let Canon's check match
    if ((caller & ~1) == MVR_TIME_LIMIT_STOP_CALLER && MVR_REC_TIME_MS >= ms)
    {
        // refused (0): asked again in a second
        if (MVR_REC_STATE == 3 && MVR_END_RECORDING())
            mov_limit_stop = 1;
        return 0;
    }
#endif
#ifdef MVR_TIME_LIMIT_FULL_CALLERS
    // Canon's displays have no hours: the callers known to handle the real
    // limit get it, any other at most MVR_TIME_LIMIT_DISPLAY_MAX_SEC (consts.h)
    static const uint32_t full_callers[] = MVR_TIME_LIMIT_FULL_CALLERS;
    for (int i = 0; i < COUNT(full_callers); i++)
        if ((caller & ~1) == full_callers[i])
            return ms;
    ms = MIN(ms, MVR_TIME_LIMIT_DISPLAY_MAX_SEC * 1000);
#else
    (void) caller;
#endif
    return ms;
}
#endif

static MENU_UPDATE_FUNC(print_mov_time_limit)
{
    // what is in effect: 59:59, 1:29:59, 1:59:59 for whole half hours
    int sec = mov_time_limit_ms(mov_time_limit) / 1000;

    if (mov_time_limit == MOV_TIME_LIMIT_OFF)
    {
        MENU_SET_VALUE("OFF (no limit)");
    }
    else if (mov_time_limit == 30 * 60)
    {
        MENU_SET_VALUE("29:59 (default)");
    }
    else if (sec >= 60 * 60)
    {
        MENU_SET_VALUE("%d:%02d:%02d", sec / 3600, sec / 60 % 60, sec % 60);
    }
    else if (sec >= 60 && sec % 60 == 0)
    {
        MENU_SET_VALUE("%d min", sec / 60);
    }
    else if (sec >= 60)
    {
        MENU_SET_VALUE("%d:%02d", sec / 60, sec % 60);
    }
    else
    {
        MENU_SET_VALUE("%d sec", sec);
    }

    // highlighted when something is patched
    MENU_SET_ENABLED(mov_time_limit != 30 * 60);

    if (RECORDING)
    {
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Can't change the time limit while recording.");
    }
    else
    {
        #ifdef MVR_WRITER_PATCHES
        /* the writer is patched too, up to MVR_TIME_LIMIT_MAX_SEC */
        #ifndef MVR_PLAYBACK_PATCHES
        if (mov_time_limit > 30 * 60)
            MENU_SET_WARNING(MENU_WARN_ADVICE, "Longer clips: the camera may not play them back; use a PC.");
        #endif
        #else
        MENU_SET_WARNING(MENU_WARN_ADVICE, "Too long recording makes empty files on ExFAT, ok on FAT32");
        #endif
        /* above Canon's limit, more frames per second get their own, shorter
         * maximum (only the highest-level warning is shown: one line) */
        #if defined(MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC) && defined(MVR_TIME_LIMIT_HFR_CANON_SEC)
        if (mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit > MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC)
        {
            int hs = mov_time_limit_ms(MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC) / 1000;
            MENU_SET_WARNING(MENU_WARN_INFO, "50/59.94p: up to %d:%02d. High frame rate: up to %d:%02d.",
                             hs / 60, hs % 60,
                             MVR_TIME_LIMIT_MAX_HFR_SEC / 60, MVR_TIME_LIMIT_MAX_HFR_SEC % 60);
        }
        #endif
        #ifdef MVR_TIME_LIMIT_HFR_CANON_SEC
        if (mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit > 30 * 60)
            MENU_SET_WARNING(MENU_WARN_INFO, "High frame rate: up to %d:%02d.",
                             MVR_TIME_LIMIT_MAX_HFR_SEC / 60, MVR_TIME_LIMIT_MAX_HFR_SEC % 60);
        #endif
        #ifdef MVR_WRITER_PATCHES_LIGHT
        /* recording to two cards: less memory for the writers, shorter maximums */
        if (mov_two_cards && (mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit > 30 * 60))
        {
            int ls = mov_time_limit_ms(MVR_TIME_LIMIT_MAX_LIGHT_SEC) / 1000;
            MENU_SET_WARNING(MENU_WARN_ADVICE, "Two cards: up to %d:%02d, 29:59 at 50/59.94p, 7:29 HFR.",
                             ls / 60, ls % 60);
        }
        #endif
    }
}

static void change_mov_time_limit(void* priv, int delta)
{
    // Time is in held in seconds.  Defaults to 30m.
    // Allow upwards changes 15m up to 60m, then 30m at a time up to 180m,
    // then OFF (no limit).
    // Allow downwards changes 5m at a time until 5m, then 1m, then 10s,
    // 10s minimum.

    // Don't remap ROM under a running recording; delta == 0 is the
    // restore at startup.
    if (delta && RECORDING)
        return;

    // Lets be extra sure to avoid negatives since we're MMU patching ROM code
    // with this value.
    if (mov_time_limit < 0)
    {
        mov_time_limit = 10;
        return;
    }

    if (delta < 0)
    {
        if (mov_time_limit == MOV_TIME_LIMIT_OFF)
            mov_time_limit = 180 * 60;
        else if (mov_time_limit <= 10)
            mov_time_limit = 10;
        else if (mov_time_limit <= 60)
            mov_time_limit -= 10;
        else if (mov_time_limit <= 5 * 60)
            mov_time_limit -= 60;
        else if (mov_time_limit <= 30 * 60)
            mov_time_limit -= 5 * 60;
        else if (mov_time_limit <= 60 * 60)
            mov_time_limit -= 15 * 60;
        else if (mov_time_limit <= 180 * 60)
            mov_time_limit -= 30 * 60;
    }
    else if (delta > 0)
    {
        if (mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit >= 180 * 60)
            mov_time_limit = MOV_TIME_LIMIT_OFF;
        else if (mov_time_limit >= 60 * 60)
            mov_time_limit += 30 * 60;
        else if (mov_time_limit >= 30 * 60)
            mov_time_limit += 15 * 60;
        else if (mov_time_limit >= 5 * 60)
            mov_time_limit += 5 * 60;
        else if (mov_time_limit >= 60)
            mov_time_limit += 60;
        else if (mov_time_limit >= 10)
            mov_time_limit += 10;
    }
    // We deliberately fall through if delta == 0,
    // to allow restoring saved settings without adjusting them.

#ifdef MVR_TIME_LIMIT_MAX_SEC
    // The camera's movie writer can't take longer clips (see consts.h):
    // no OFF, nothing above the maximum. Also clamps a saved value.
    if (mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit > MVR_TIME_LIMIT_MAX_SEC)
        mov_time_limit = MVR_TIME_LIMIT_MAX_SEC;
#endif

    // We have our target max time. If user requests 30 min,
    // we revert to stock, which technically is 29m 59s.
    // Otherwise, we patch in the new limit.
    uint32_t limit_ms = mov_time_limit == MOV_TIME_LIMIT_OFF ? MOV_TIME_LIMIT_OFF_MS
                                                             : mov_time_limit_ms(mov_time_limit);
    // only above Canon's limit: shorter limits leave writer and player as they are
    int long_clips = mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit > 30 * 60;
    uint32_t high_fps_limit_ms = limit_ms;
#ifdef MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC
    // 50p / 59.94p: more frames per second, a shorter maximum (consts.h)
    if (mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit > MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC)
        high_fps_limit_ms = mov_time_limit_ms(MVR_TIME_LIMIT_MAX_HIGH_FPS_SEC);
#endif
    uint32_t hfr_limit_ms = limit_ms;
#ifdef MVR_TIME_LIMIT_MAX_HFR_SEC
    // high frame rate has more frames per second: its own maximum with the
    // long-clip patches, else Canon's (consts.h)
    #ifdef MVR_TIME_LIMIT_HFR_CANON_SEC
    int hfr_max_sec = long_clips ? MVR_TIME_LIMIT_MAX_HFR_SEC : MVR_TIME_LIMIT_HFR_CANON_SEC;
    #else
    int hfr_max_sec = MVR_TIME_LIMIT_MAX_HFR_SEC;
    #endif
    if (mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit > hfr_max_sec)
        hfr_limit_ms = hfr_max_sec * 1000;
#endif
#ifdef MVR_WRITER_PATCHES_LIGHT
    // two cards (or not known yet): the light writer set and its maximums;
    // the menu value is kept, mov_time_limit_step() applies it again when
    // the card setting changes
    mov_two_cards = mov_rec_two_cards() != 0;
    if (mov_two_cards && long_clips)
    {
        if (mov_time_limit == MOV_TIME_LIMIT_OFF || mov_time_limit > MVR_TIME_LIMIT_MAX_LIGHT_SEC)
            limit_ms = mov_time_limit_ms(MVR_TIME_LIMIT_MAX_LIGHT_SEC);
        high_fps_limit_ms = MIN(high_fps_limit_ms, mov_time_limit_ms(30 * 60));
        #ifdef MVR_TIME_LIMIT_HFR_CANON_SEC
        hfr_limit_ms = MIN(hfr_limit_ms, MVR_TIME_LIMIT_HFR_CANON_SEC * 1000);
        #endif
    }
#endif
    // Above Canon's limit, the movie writer's own limits (MVR_WRITER_PATCHES),
    // those of Canon's player for longer clips (MVR_PLAYBACK_PATCHES) and
    // Canon's remaining-time display (MVR_DISPLAY_PATCHES) are patched too,
    // if the camera defines them (see consts.h).
    struct long_clip_patch { uint32_t addr, old_value, new_value, is_instruction; const char * what; };
#ifdef MVR_WRITER_PATCHES
    static const struct { uint32_t addr, old_value, new_value, is_instruction; }
        writer_patches[] = MVR_WRITER_PATCHES;
    #define N_WRITER_PATCHES COUNT(writer_patches)
#else
    #define N_WRITER_PATCHES 0
#endif
#ifdef MVR_PLAYBACK_PATCHES
    static const struct { uint32_t addr, old_value, new_value, is_instruction; }
        playback_patches[] = MVR_PLAYBACK_PATCHES;
    #define N_PLAYBACK_PATCHES COUNT(playback_patches)
#else
    #define N_PLAYBACK_PATCHES 0
#endif
#ifdef MVR_DISPLAY_PATCHES
    static const struct { uint32_t addr, old_value, new_value, is_instruction; }
        display_patches[] = MVR_DISPLAY_PATCHES;
    #define N_DISPLAY_PATCHES COUNT(display_patches)
#else
    #define N_DISPLAY_PATCHES 0
#endif
    #define N_LONG_CLIP_PATCHES (N_WRITER_PATCHES + N_PLAYBACK_PATCHES + N_DISPLAY_PATCHES)
    struct long_clip_patch long_clip[N_LONG_CLIP_PATCHES + 1];
    int n_long_clip = 0;
#ifdef MVR_WRITER_PATCHES_LIGHT
    // the light set: a subset of the addresses of the full one, so there is
    // room for it in long_clip[]
    static const struct { uint32_t addr, old_value, new_value, is_instruction; }
        writer_patches_light[] = MVR_WRITER_PATCHES_LIGHT;
    // the set in place may be the other one
    for (int i = 0; i < N_WRITER_PATCHES; i++)
        unpatch_memory(writer_patches[i].addr);
    if (mov_two_cards)
    {
        for (int i = 0; i < COUNT(writer_patches_light); i++)
            long_clip[n_long_clip++] = (struct long_clip_patch) {
                writer_patches_light[i].addr, writer_patches_light[i].old_value,
                writer_patches_light[i].new_value, writer_patches_light[i].is_instruction,
                "MOV time limit: movie writer, two cards" };
    }
    else
#endif
#ifdef MVR_WRITER_PATCHES
    for (int i = 0; i < N_WRITER_PATCHES; i++)
    {
        long_clip[n_long_clip++] = (struct long_clip_patch) {
            writer_patches[i].addr, writer_patches[i].old_value, writer_patches[i].new_value,
            writer_patches[i].is_instruction, "MOV time limit: movie writer" };
    }
#endif
#ifdef MVR_PLAYBACK_PATCHES
    for (int i = 0; i < N_PLAYBACK_PATCHES; i++)
    {
        long_clip[n_long_clip++] = (struct long_clip_patch) {
            playback_patches[i].addr, playback_patches[i].old_value, playback_patches[i].new_value,
            playback_patches[i].is_instruction, "MOV time limit: playback" };
    }
#endif
#ifdef MVR_DISPLAY_PATCHES
    for (int i = 0; i < N_DISPLAY_PATCHES; i++)
    {
        long_clip[n_long_clip++] = (struct long_clip_patch) {
            display_patches[i].addr, display_patches[i].old_value, display_patches[i].new_value,
            display_patches[i].is_instruction, "MOV time limit: display" };
    }
#endif
    struct patch patches[2 + N_LONG_CLIP_PATCHES] = {};
    int n_patches = 0;
#ifdef MVR_TIME_LIMIT_FUNC
    // Canon's limit function is replaced by mov_time_limit_hook(): one
    // limit per frame rate. apply_patches() copies the hook code and checks
    // Canon's code first.
    struct function_hook_patch limit_hook = {
        .patch_addr = MVR_TIME_LIMIT_FUNC,
        .orig_content = MVR_TIME_LIMIT_FUNC_CODE,
        .target_function_addr = (uint32_t) mov_time_limit_hook,
        .description = "MOV time limit",
    };
    uint8_t limit_hook_code[8];
    unpatch_memory(MVR_TIME_LIMIT_FUNC);
    // the hook is out: set what it returns
    mov_limit_ms = limit_ms;
    mov_limit_high_fps_ms = high_fps_limit_ms;
    mov_limit_hfr_ms = hfr_limit_ms;
    convert_f_patch_to_patch(&limit_hook, &patches[n_patches++], limit_hook_code);
#else
    (void) high_fps_limit_ms;
    patches[n_patches++] = (struct patch) {
        .addr = (uint8_t *)MVR_TIME_LIMIT_NORMAL_FPS,
        .old_value = 0x1b7358, // 29m59s
        .new_value = limit_ms,
        .size = 4,
        .description = "MOV time limit"
    };
    patches[n_patches++] = (struct patch) {
        .addr = (uint8_t *)MVR_TIME_LIMIT_HIGH_FPS,
        .old_value = 0x6d9e8, // 7m29s
        .new_value = hfr_limit_ms,
        .size = 4,
        .description = "MOV time limit, high FPS"
    };
    unpatch_memory(MVR_TIME_LIMIT_NORMAL_FPS);
    unpatch_memory(MVR_TIME_LIMIT_HIGH_FPS);
#endif
    int n_limit_patches = n_patches;
    for (int i = 0; i < n_long_clip; i++)
    {
        patches[n_limit_patches + i] = (struct patch) {
            .addr = (uint8_t *)long_clip[i].addr,
            .old_value = long_clip[i].old_value,
            .new_value = long_clip[i].new_value,
            .size = 4,
            .is_instruction = long_clip[i].is_instruction,
            .description = long_clip[i].what,
        };
        unpatch_memory(long_clip[i].addr);
    }
    if (long_clips)
        n_patches += n_long_clip;
    #undef N_WRITER_PATCHES
    #undef N_PLAYBACK_PATCHES
    #undef N_DISPLAY_PATCHES
    #undef N_LONG_CLIP_PATCHES
    if (mov_time_limit == 30 * 60)
    {
        // Canon's limit; with Movie Restart the hook ends the clip there too
        #if defined(FEATURE_MOVIE_RESTART) && defined(MVR_TIME_LIMIT_STOP_CALLER)
        if (!movie_restart)
        #endif
        return;
    }

    // apply_patches() checks the old values, applies all or none,
    // and logs the reason to the console on failure. Fall back to
    // Canon's limit so the menu shows what is really in effect.
    // The writer patches take effect at the next recording start
    // (change_mov_time_limit is not called while recording).
#ifdef CONFIG_MMU_RUNTIME_PAGES_MAX
    // The runtime page pool is shared: a module enabled earlier in this boot
    // may have used its free pages. Grow it by what these patches still need
    // (adds nothing if they fit). Reserving and applying are not atomic: if
    // another task took the free pages in between, reserve again once.
    int err = 0;
    for (int attempt = 0; attempt < 2; attempt++)
    {
        int r = mmu_reserve_pages_for_patches(patches, n_patches);
        if (r)
            printf("MOV time limit: page reserve %d\n", r);
        err = apply_patches(patches, n_patches);
        if (!(err & E_PATCH_BAD_MMU_PAGE))
            break;
    }
#else
    int err = apply_patches(patches, n_patches);
#endif
    if (err)
    {
        mov_time_limit = 30 * 60;
        #if defined(FEATURE_MOVIE_RESTART) && defined(MVR_TIME_LIMIT_STOP_CALLER)
        movie_restart = 0; // it needs the hook
        #endif
        NotifyBox(5000, "Time limit patch failed (0x%x), Canon limit kept", err);
    }
}

#ifdef MVR_WRITER_PATCHES_LIGHT
// From movtweak_step: when the card setting changes (one card / two cards),
// the time limit is applied again with the other writer set. Never while
// recording, nor in the 5 s after a stop (the finalize reads patched code),
// nor with the ML menu open (it applies the limit itself).
void mov_time_limit_step(void)
{
    static int rec_ms;
    if (RECORDING)
    {
        rec_ms = get_ms_clock();
        return;
    }
    if (get_ms_clock() - rec_ms < 5000 || gui_menu_shown())
        return;
    int two = mov_rec_two_cards() != 0;
    if (two == mov_two_cards)
        return;
    if (mov_time_limit != MOV_TIME_LIMIT_OFF && mov_time_limit <= 30 * 60)
    {
        // nothing of the writer is patched: only the menu note follows
        mov_two_cards = two;
        return;
    }
    change_mov_time_limit(NULL, 0);
}
#endif
#endif // FEATURE_OVERRIDE_MOVIE_30_MIN_LIMIT

void movtweak_task_init()
{
#ifdef FEATURE_FORCE_LIVEVIEW
    if (!lv && enable_liveview && is_movie_mode()
        && (GUIMODE_MOVIE_PRESS_LV_TO_RESUME || GUIMODE_MOVIE_ENSURE_A_LENS_IS_ATTACHED))
    {
        force_liveview();
    }
#endif

    extern int ml_started;
    while (!ml_started) msleep(100);

#ifdef FEATURE_OVERRIDE_MOVIE_30_MIN_LIMIT
    // This restores saved time limit from config file
    change_mov_time_limit(NULL, 0);
#endif

#ifdef FEATURE_EXPO_OVERRIDE
    bv_auto_update();
#endif
}

static struct menu_entry mov_menus[] = {
    #ifdef FEATURE_MOVIE_RECORDING_50D
    {
        .name       = "Movie Record",
        .priv       = &lv_movie_select,
        .select     = lv_movie_toggle,
        .select_Q   = lv_movie_size_toggle,
        .update     = lv_movie_print,
        .help       = "Enable movie recording on 50D :) ",
        .depends_on = DEP_LIVEVIEW,
    },
    #endif
    #ifdef CONFIG_MOVIE_RECORDING_50D_SHUTTER_HACK
    {
        .name = "Shutter Button",
        .priv = &shutter_btn_rec,
        .max  = 2,
        .choices = CHOICES("Leave unchanged", "Block during REC", "Hold during REC"),
        .help  = "Block shutter button while recording (avoids ERR99)",
        .help2 = "or hold it pressed halfway (enables image stabilization).",
        .depends_on = DEP_MOVIE_MODE,
    },
    #endif

    #ifdef FEATURE_MOVIE_REC_KEY
    {
        .name = "REC key",
        .priv = &movie_rec_key, 
        .max = 1,
        .icon_type = IT_BOOL,
        .choices = CHOICES("OFF", "HalfShutter"),
        .help = "Start recording by pressing shutter halfway. Wired remote.",
        .submenu_width = 700,
        .depends_on = DEP_MOVIE_MODE,
        .children =  (struct menu_entry[]) {
            {
                .name = "Require long press",
                .priv = &movie_rec_key_long,
                .max = 1,
                .icon_type = IT_BOOL,
                .choices = CHOICES("OFF", "ON (1s)"),
                .help = "If ON, you have to hold half-shutter pressed for 1 second.",
            },
            {
                .name = "Allowed actions",
                .priv = &movie_rec_key_action,
                .max = 2,
                .icon_type = IT_DICE,
                .choices = CHOICES("Start/Stop", "Start only", "Stop only"),
                .help = "Select actions for half-shutter.",
            },
            MENU_EOL,
        },
    },
    #endif
    /* order: what is recorded, exposure, clip length, extras while recording;
     * the placeholders keep the place of the modules' entries */
    MENU_PLACEHOLDER("Open gate 4K"),
    MENU_PLACEHOLDER("4K DCI"),
    MENU_PLACEHOLDER("RAW video (CRM)"),
    MENU_PLACEHOLDER("ALL-I"),
    MENU_PLACEHOLDER("24.00p"),
    #ifdef FEATURE_SHUTTER_ANGLE
    {
        .name = "Shutter",
        .priv = &shutter_mode,
        .max = 2,
        .choices = CHOICES("Default", "Angle", "Fine"),
        .icon_type = IT_DICE_OFF,
        .update = shutter_angle_display,
        .help = "Angle: kept across frame rates. Fine: for LED lights, screens.",
        .help2 = "Movie mode M. Main dial or submenu (Q), also while recording.",
        .depends_on = DEP_MOVIE_MODE,
        .children = (struct menu_entry[]) {
            {
                .name = "Angle",
                .priv = &shutter_angle_idx,
                .min = 1,
                .max = COUNT(shutter_angles_x10) - 1,
                .choices = CHOICES("360" SYM_DEGREE, "270" SYM_DEGREE, "180" SYM_DEGREE, "172.8" SYM_DEGREE,
                                   "144" SYM_DEGREE, "90" SYM_DEGREE, "45" SYM_DEGREE),
                .help = "For Shutter: Angle.",
                .help2 = "180" SYM_DEGREE " is 1/50 at 25p, 1/100 at 50p.",
            },
            {
                .name = "Fine speed",
                .select = shutter_fine_toggle,
                .update = shutter_fine_display,
                .icon_type = IT_DICE,
                .help = "For Shutter: Fine. Here 1/3 stop, the main dial goes finer.",
                .help2 = "It starts from Canon's shutter speed.",
            },
            {
                .name = "Main dial",
                .priv = &shutter_angle_dial,
                .max = 1,
                .choices = CHOICES("Default", "ML shutter"),
                .help = "ML shutter: the main dial steps the angle or the fine speed.",
                .help2 = "Default: the dial keeps its Customize Dials function.",
            },
            MENU_EOL,
        },
    },
    #endif
    #ifdef FEATURE_OVERRIDE_MOVIE_30_MIN_LIMIT
    {
        .name = "MOV/MP4 time limit",
        .priv = &mov_time_limit,
        .update = print_mov_time_limit,
        .select = change_mov_time_limit,
        .min = 1,
        .max = 180,
        .help = "Change or remove the 29:59 limit (7:29 at high frame rate).",
        .help2 = "Canon's overheat stop and the card speed still apply.",
    },
    #endif
    MENU_PLACEHOLDER("Heat timer"),
    MENU_PLACEHOLDER("Reset heat timer"),
    MENU_PLACEHOLDER("Gyro data (Gyroflow)"),
    #ifdef FEATURE_GRADUAL_EXPOSURE
    {
        .name = "Gradual Exposure",
        .priv = &smooth_iso,
        .max = 1,
        .help   = "Use smooth exposure transitions, by compensating with ISO.",
        .help2  = "=> adjust ISO, shutter speed and aperture without large jumps.",
        .submenu_width = 700,
        .depends_on = DEP_MOVIE_MODE | DEP_MANUAL_ISO,
        .children =  (struct menu_entry[]) {
            {
                .name = "Ramping speed",
                .priv       = &smooth_iso_speed,
                .min = 1,
                .max = 7,
                .icon_type = IT_PERCENT,
                .choices = CHOICES("1 EV / 8 frames", "1 EV / 16 frames", "1 EV / 32 frames", "1 EV / 64 frames", "1 EV / 128 frames", "1 EV / 256 frames", "1 EV / 512 frames"),
                .help = "How fast the exposure transitions should be.",
            },
            MENU_EOL
        },
    },
    #endif
};

#if defined(FEATURE_MOVIE_RESTART) && defined(MVR_TIME_LIMIT_STOP_CALLER)
static MENU_SELECT_FUNC(movie_restart_toggle)
{
    if (RECORDING) return;
    movie_restart = !movie_restart;
    // at Canon's limit the hook is there only with this ON
    if (mov_time_limit == 30 * 60)
        change_mov_time_limit(NULL, 0);
}
#endif

// Only create this menu if the cam has any feature that needs it
#if defined(FEATURE_NITRATE) || defined(FEATURE_MOVIE_RESTART) \
    || defined(FEATURE_REC_NOTIFY) || defined(FEATURE_FORCE_LIVEVIEW) \
    || defined(FEATURE_SHUTTER_LOCK) || defined(FEATURE_MOVIE_LOGGING)
static struct menu_entry movie_tweaks_menus[] = {
    {
        .name = "Movie Tweaks",
        .select = menu_open_submenu,
        /* what is set once and kept; the entries say themselves if they need movie mode */
        #ifdef FEATURE_REC_FROM_PHOTO
        .help = "REC in photo mode, Movie Restart, red frame, tally light...",
        #else
        .help = "Movie Restart, Movie Logging, REC/Standby Notify...",
        #endif
        .submenu_width = 710,
        .children =  (struct menu_entry[]) {
                #ifdef FEATURE_REC_FROM_PHOTO
                {
                    .name = "REC in photo mode",
                    .priv = &rec_from_photo,
                    .max = 1,
                    .choices = CHOICES("Default", "Movie settings"),
                    .help = "Movie settings: REC in photo mode records as in movie mode,",
                    .help2 = "with its exposure (also M), then goes back to photo.",
                },
                #endif
                #ifdef FEATURE_HDMI_DUAL_REC
                {
                    .name = "REC with HDMI + screen",
                    .priv = &hdmi_dual_rec,
                    .max = 1,
                    .update = hdmi_dual_rec_display,
                    .help = "Card REC also with Canon's HDMI display: camera + monitor.",
                    .help2 = "HDMI REC command, if on, still starts an external recorder.",
                    .depends_on = DEP_MOVIE_MODE,
                },
                #endif
                #ifdef FEATURE_MOVIE_RESTART
                {
                    .name = "Movie Restart",
                    .priv = &movie_restart,
                    .max        = 1,
                    #ifdef MVR_TIME_LIMIT_STOP_CALLER
                    .select = movie_restart_toggle,
                    .help  = "At the time limit, save the clip and start the next one.",
                    .help2 = "Time limit: Movie > MOV/MP4 time limit.",
                    #else
                    .help = "Auto-restart movie recording, if it happens to stop.",
                    #endif
                    .depends_on = DEP_MOVIE_MODE,
                },
                #endif
                #ifdef FEATURE_REC_NOTIFY
                {
                    .name = "REC/STBY notify", 
                    .priv = &rec_notify, 
                    .max = RECNOTIFY_COUNT - 1,
                    .choices = (const char *[]) {"OFF", "Red Crossout", "REC/STBY",
                            #ifdef CONFIG_BLUE_LED
                            "Blue LED",
                            #endif
                            #ifdef FEATURE_REC_NOTIFY_BEEP
                            "Beep, start/stop",
                            #endif
                            #ifdef FEATURE_CROPMARKS
                            "Red frame", "Frame + REC/STBY",
                            #endif
                        },
                    .icon_type = IT_DICE_OFF,
                    .help = "Custom REC/STANDBY notifications, visual or audible",
                    .depends_on = DEP_MOVIE_MODE,
                },
                #ifdef FEATURE_CROPMARKS
                {
                    .name = "Red frame size",
                    .priv = &rec_frame_size,
                    .min = 1,
                    .max = REC_FRAME_SIZE_MAX,
                    .icon_type = IT_PERCENT,
                    .help = "Thickness of the red frame shown while recording.",
                    #ifdef FEATURE_HDMI_INFO_SCREEN
                    .help2 = "Also for the frame of Display > Info screen with HDMI.",
                    #endif
                    .depends_on = DEP_MOVIE_MODE,
                },
                #ifdef FEATURE_VRAM_RGBA
                {
                    .name = "Red frame opacity",
                    .priv = &rec_frame_opacity,
                    .min = 1,
                    .max = 10,
                    .choices = CHOICES("10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"),
                    .icon_type = IT_PERCENT,
                    .help = "Below 100% the image shows through the red frame.",
                    .depends_on = DEP_MOVIE_MODE,
                },
                #endif
                #endif
                #endif
                #ifdef FEATURE_TALLY_LIGHT
                {
                    .name = "Tally light",
                    .priv = &tally_light,
                    .max = 3,       /* TALLY_REC | TALLY_WARN */
                    .choices = CHOICES("OFF", "REC", "Warnings", "REC + warnings"),
                    .icon_type = IT_DICE_OFF,
                    .help = "The front lamp is on while recording and / or blinks as a warning:",
                    .help2 = "slow: 6 min or less left on the card. Fast: battery low, card full.",
                    .depends_on = DEP_MOVIE_MODE,
                },
                {
                    .name = "Tally REC brightness",
                    .priv = &tally_low,
                    .max = 1,
                    .choices = CHOICES("Full", "Low"),
                    .icon_type = IT_DICE,
                    .help = "Low: a faint light, for dark scenes and close subjects.",
                    .help2 = "The warnings always blink at full brightness.",
                    .depends_on = DEP_MOVIE_MODE,
                },
                #endif
                #ifdef FEATURE_FORCE_LIVEVIEW
                {
                    .name = "Force LiveView",
                    .priv = &enable_liveview,
                    .max = 2,
                    .choices = CHOICES("OFF", "Start & CPUlens", "Always"),
                    .icon_type = IT_DICE_OFF,
                    .help = "Always use LiveView (with manual lens or after lens swap).",
                    .depends_on = DEP_MOVIE_MODE,
                },
                #endif
                #ifdef FEATURE_SHUTTER_LOCK
                {
                    .name = "Shutter Lock",
                    .priv = &shutter_lock,
                    .max = 1,
                    .help   = "Lock shutter value in movie mode (change from Expo only).",
                    .help2  = "Tip: it prevents you from changing it by mistake.",
                    .depends_on = DEP_MOVIE_MODE,
                },
                #endif

                MENU_EOL
        }
    },
};

void movie_tweak_menu_init()
{
    menu_add( "Movie", movie_tweaks_menus, COUNT(movie_tweaks_menus) );
}
#else // end of any defines that want Movie Tweaks menu
// Here we don't want Movie Tweak menu to display,
// but we must do dummy init since this is used extern.
void movie_tweak_menu_init()
{
    ;
}
#endif

#ifdef FEATURE_EXPO_OVERRIDE
struct menu_entry expo_override_menus[] = {
    {
        .name = "Expo. Override",
        .priv = &bv_auto,
        .select     = bv_toggle,
        .update     = bv_display,
        .max = 1,
        .help       = "Low-level manual exposure controls (bypasses Canon limits).",
        .help2      = "Useful for long exposures, manual lenses, manual video ctl.",
        .depends_on = DEP_LIVEVIEW,
    },
};
#endif

static void movtweak_init()
{
    menu_add("Movie", mov_menus, COUNT(mov_menus));
    #ifdef FEATURE_EXPO_OVERRIDE
    bv_sem = create_named_semaphore("bv", SEM_CREATE_UNLOCKED);
    #endif
}

INIT_FUNC(__FILE__, movtweak_init);
