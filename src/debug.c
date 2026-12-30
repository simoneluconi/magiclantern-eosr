/** \file
 * Magic Lantern debugging and reverse engineering code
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
#include "version.h"
#include "edmac.h"
#include "asm.h"
#include "beep.h"
#include "screenshot.h"
#include "console.h"
#include "zebra.h"
#include "shoot.h"
#include "cropmarks.h"
#include "fw-signature.h"
#include "lvinfo.h"
#include "raw.h"
#include "rom_values.h"

#ifdef CONFIG_DEBUG_INTERCEPT
#include "dm-spy.h"
#include "tp-spy.h"
#endif

#ifdef CONFIG_MODULES
#include "module.h"
#endif

#if defined(CONFIG_600D) && defined(CONFIG_AUDIO_600D_DEBUG)
void audio_reg_dump_once();
#endif

#if defined(CONFIG_EDMAC_MEMCPY)
#include "edmac-memcpy.h"
#endif

extern int config_autosave;
extern void config_autosave_toggle(void* unused, int delta);

static struct semaphore * beep_sem = 0;

static void debug_init_func()
{
    beep_sem = create_named_semaphore("beep_sem", SEM_CREATE_UNLOCKED);
}
INIT_FUNC("debug", debug_init_func);

void NormalDisplay();
void MirrorDisplay();
static void HijackFormatDialogBox_main();
void debug_menu_init();
void display_on();
void display_off();


void fake_halfshutter_step();

#ifdef CONFIG_DEBUG_INTERCEPT
void j_debug_intercept() { debug_intercept(); }
void j_tp_intercept() { tp_intercept(); }
#endif

#if CONFIG_DEBUGMSG
static int draw_prop = 0;

static int dbg_propn = 0;
static void
draw_prop_reset( void * priv )
{
    dbg_propn = 0;
}
#endif

void _card_led_on()
{
#ifdef CARD_LED_ADDRESS
    *(volatile uint32_t*) (CARD_LED_ADDRESS) = (LEDON);
#endif
}

void _card_led_off()
{
#ifdef CARD_LED_ADDRESS
    *(volatile uint32_t*) (CARD_LED_ADDRESS) = (LEDOFF);
#endif
}

void info_led_on()
{
    #ifdef CONFIG_VXWORKS
    LEDBLUE = LEDON;
    #elif defined(CONFIG_BLUE_LED)
    call("EdLedOn");
    #else
    _card_led_on();
    #endif
}
void info_led_off()
{
    #ifdef CONFIG_VXWORKS
    LEDBLUE = LEDOFF;
    #elif defined(CONFIG_BLUE_LED)
    call("EdLedOff");
    #else
    _card_led_off();
    #endif
}
void info_led_blink(int times, int delay_on, int delay_off)
{
    for (int i = 0; i < times; i++)
    {
        info_led_on();
        msleep(delay_on);
        info_led_off();
        msleep(delay_off);
    }
}

#ifdef CONFIG_DIGIC_8X
// This func is used when backing up ROM from Debug menu.
//
// These cams seem to disallow reads from ROM when using FIO_WriteFile().
// The check is explicit.  See "buf is ROM addr" string.
// Reason is unknown.  Possibly DMA related, these ranges might not be
// accessible to DMA on these cams?  Untested guess.
static void chunk_save(FILE *f, uint32_t src_addr, int chunk_size, int chunk_count, int y)
{
    if (src_addr == 0)
        return;

    char *buf = malloc(chunk_size);
    if (buf == NULL)
    {
        bmp_printf(FONT_LARGE, 0, y, "Couldn't alloc for chunk save");
        return;
    }

    for (int i = 0; i < chunk_count; i++)
    {
        bmp_printf(FONT_LARGE, 0, y, "chunk: %d", i);
        memcpy(buf, (uint32_t *)(src_addr + chunk_size * i), chunk_size);
        sync_caches();
        FIO_WriteFile(f, buf, chunk_size);
    }
    free(buf);
    buf = NULL;
}
#endif

static void dump_rom_task(void* priv, int unused)
{
    msleep(200);
    FILE * f = NULL;

// Digic 6 doesn't have ROM0
#if defined(ROM0_SIZE) && (ROM0_SIZE != 0)
    // this skips D6 by default, which we've never seen with ROM0
    f = FIO_CreateFile("ML/LOGS/ROM0.BIN");
    if (f)
    {
        bmp_printf(FONT_LARGE, 0, 100, "Writing ROM0");

        #ifdef CONFIG_DIGIC_8X // these can't FIO_WriteFile() direct from ROM
        const int chunk_count = 32;
        const int chunk_size = ROM0_SIZE / chunk_count;
        if (chunk_size * chunk_count != ROM0_SIZE) // didn't divide cleanly by chunk_count
        {
            bmp_printf(FONT_LARGE, 0, 130, "Err, unexpected ROM size: %d", ROM0_SIZE);
            return;
        }
        chunk_save(f, ROM0_ADDR, chunk_size, chunk_count, 130);

        #else // pre-D8 cams can write direct from ROM
        FIO_WriteFile(f, (void*)ROM0_ADDR, ROM0_SIZE);
        #endif

        FIO_CloseFile(f);
        bmp_printf(FONT_LARGE, 0, 160, "ROM0 done");
    }
    msleep(200);
#endif

#if defined(ROM1_SIZE) && (ROM1_SIZE != 0)
    f = FIO_CreateFile("ML/LOGS/ROM1.BIN");
    if (f)
    {
        bmp_printf(FONT_LARGE, 0, 190, "Writing ROM1");

        #ifdef CONFIG_DIGIC_8X
        const int chunk_count = 32;
        const int chunk_size = ROM1_SIZE / chunk_count;
        if (chunk_size * chunk_count != ROM1_SIZE) // didn't divide cleanly by chunk_count
        {
            bmp_printf(FONT_LARGE, 0, 220, "Err, unexpected ROM size: %d", ROM1_SIZE);
            return;
        }
        chunk_save(f, ROM1_ADDR, chunk_size, chunk_count, 220);

        #else // pre-D8 cams can write direct from ROM
        FIO_WriteFile(f, (void*)ROM1_ADDR, ROM1_SIZE);
        #endif

        FIO_CloseFile(f);
        bmp_printf(FONT_LARGE, 0, 250, "ROM1 done");
    }
    msleep(200);
#endif

    dump_big_seg(4, "ML/LOGS/RAM4.BIN");
}

static void dump_img_task(void* priv, int unused)
{
    for (int i = 5; i > 0; i--)
    {
        NotifyBox(1000, "Will dump VRAMs in %d s...", i);
        msleep(1000);
    }
    NotifyBox(5000, "Dumping VRAMs...");
    
    FILE * f = NULL;
    char pattern[0x80];
    char filename[0x80];
    
    char* video_mode = get_video_mode_name(0);
    char* display_device = get_display_device_name();
    

    int path_len = snprintf(pattern, sizeof(pattern), "%s/%s/%s/", CAMERA_MODEL, video_mode, display_device);
    
    /* make sure the VRAM parameters are updated */
    get_yuv422_vram();
    get_yuv422_hd_vram();

    snprintf(pattern + path_len, sizeof(pattern) - path_len, "LV-%%03d.422", 0);
    get_numbered_file_name(pattern, 999, filename, sizeof(filename));
    f = FIO_CreateFile(filename);
    if (f)
    {
        FIO_WriteFile(f, vram_lv.vram, vram_lv.height * vram_lv.pitch);
        FIO_CloseFile(f);
    }

    snprintf(pattern + path_len, sizeof(pattern) - path_len, "HD-%%03d.422", 0);
    get_numbered_file_name(pattern, 999, filename, sizeof(filename));
    f = FIO_CreateFile(filename);
    if (f)
    {
        FIO_WriteFile(f, vram_hd.vram, vram_hd.height * vram_hd.pitch);
        FIO_CloseFile(f);
    }

#ifdef CONFIG_RAW_LIVEVIEW
    snprintf(pattern + path_len, sizeof(pattern) - path_len, "RAW-%%03d.DNG", 0);
    get_numbered_file_name(pattern, 999, filename, sizeof(filename));
    
    if (lv) raw_lv_request();
    if (raw_update_params())
    {
        /* first frames right after enabling the raw buffer might be corrupted, figure out why */
        /* todo: fix it in the raw backend */
        wait_lv_frames(3);
        raw_set_dirty();
        raw_update_params();
        
        /* make a copy of the raw buffer, because it's being updated while we are saving it */
        void* buf = malloc(raw_info.frame_size);
        if (buf)
        {
            memcpy(buf, raw_info.buffer, raw_info.frame_size);
            struct raw_info local_raw_info = raw_info;
            local_raw_info.buffer = buf;
            save_dng(filename, &local_raw_info);
            free(buf);
        }
    }
    if (lv) raw_lv_release();
    
    if (!is_file(filename))
    {
        /* if we don't have any raw data, create an empty DNG just to keep file numbering consistent */
        f = FIO_CreateFile(filename);
        FIO_CloseFile(f);
    }
#endif

    /* create a log file with relevant settings */
    snprintf(pattern + path_len, sizeof(pattern) - path_len, "VRAM-%%03d.LOG", 0);
    get_numbered_file_name(pattern, 999, filename, sizeof(filename));
    f = FIO_CreateFile(filename);
    if (f)
    {
        my_fprintf(f, "display=%d (hdmi=%d code=%d rca=%d)\n", EXT_MONITOR_CONNECTED, ext_monitor_hdmi, hdmi_code, _ext_monitor_rca);
        my_fprintf(f, "lv=%d (zoom=%d dispmode=%d rec=%d)\n", lv, lv_dispsize, lv_disp_mode, RECORDING_H264);
        my_fprintf(f, "movie=%d (res=%d crop=%d fps=%d)\n", is_movie_mode(), video_mode_resolution, video_mode_crop, video_mode_fps);
        my_fprintf(f, "play=%d (ph=%d, mv=%d, qr=%d)\n", PLAY_MODE, is_pure_play_photo_mode(), is_pure_play_movie_mode(), QR_MODE);
        
        FIO_CloseFile(f);
    }

    NotifyBox(2000, "Done :)");
    beep();
}

#ifdef FEATURE_GUIMODE_TEST
// beware, might be dangerous, some gui modes will give errors
void guimode_test()
{
    msleep(1000);
    for (int i = 0; i < 99; i++)
    {
        // some GUI modes may lock-up the camera or reboot
        // if this is the case, the troublesome mode will be skipped at next reboot.
        char fn[50];
        snprintf(fn, sizeof(fn), "VRAM%d.BMP", i);

        if (FIO_GetFileSize_direct(fn) != 0xFFFFFFFF) // this gui mode was already tested?
            continue;

        NotifyBox(500, "Trying GUI mode %d...", i);
        save_mem_to_file(fn, 0, fn); // temporary flag to indicate that this GUI mode was tried (and probably found to be troublesome)
        msleep(200);

        SetGUIRequestMode(i);

        msleep(1000);
        FIO_RemoveFile(fn);

        take_screenshot(SCREENSHOT_FILENAME_AUTO, SCREENSHOT_BMP);

        // try to reset to initial gui mode
        SetGUIRequestMode(0);
        SetGUIRequestMode(1);
        SetGUIRequestMode(0);

        msleep(1000);
    }
}
#endif

static void run_test()
{
    DryosDebugMsg(0, 15, "run_test fired");

    // This is useful for devs, via normal users, as it dumps the internal
    // log to disk as log0000.log.  This holds DryosDebugMsg() messages,
    // before sending to uart.  Holds more events than you see on uart,
    // since dm_store is more permissive than dm_print.
    call("dumpf");

#if 0 && defined(CONFIG_200D)
    // Want to run a quick test?  You can hack it in here,
    // after modifying the above guards.  The guards allow
    // you to hack in whatever hard-coded per cam constants
    // you want, if you're doing that kind of thing.
#endif

}

#ifdef FEATURE_BOOTFLAG_MENU
static void bootflag_disable(void* priv, int delta)
{
    console_show();
    printf("Call DisableBootDisk()\n");

    call("DisableBootDisk");

    printf("done.\n");
}

static void bootflag_enable(void* priv, int delta)
{
  console_show();
  printf("Call EnableBootDisk()\n");

  call("EnableBootDisk");

  printf("done.\n");
}
#endif

static void unmount_sd_card()
{
    extern void FSUunMountDevice(int drive);
    
    msleep(1000);
    console_clear();
    console_show();
    
    /* call shutdown hooks that need to save configs */
    config_save_at_shutdown();

#if defined(CONFIG_MODULES)
    extern int module_shutdown();
    module_shutdown();
#endif
    
    /* unmount the SD card */
    FSUunMountDevice(2);
    
    printf("Unmounted SD card.\n");
    printf("You may now copy files remotely on your wifi card.\n");
    printf("Press shutter halfway to reboot.\n");
    
    while (!get_halfshutter_pressed())
    {
        info_led_on();
        msleep(10);
    }

    int reboot = 0;
    prop_request_change(PROP_REBOOT, &reboot, 4);
}

#if CONFIG_DEBUGMSG
static void dbg_draw_props(int changed);
static unsigned dbg_last_changed_propindex = 0;

void
memfilt(void* m, void* M, int value)
{
    int k = 0;
    bmp_printf(FONT_SMALL, 0, 0, "%8x", value);
    for (void* i = m; i < M; i ++)
    {
        if ((*(uint8_t*)i) == value)
        {
            int x =  10 + 4 * 22 * (k % 8);
            int y =  10 + 12 * (k / 8);
            bmp_printf(FONT_SMALL, x, y, "%8x", i);
            k = (k + 1) % 240;
        }
    }
    int x =  10 + 4 * 22 * (k % 8);
    int y =  10 + 12 * (k / 8);
    bmp_printf(FONT_SMALL, x, y, "        ");
}
#endif

static int screenshot_sec = 0;


#ifdef CONFIG_HEXDUMP

CONFIG_INT("hexdump", hexdump_addr, 0x24298);

int hexdump_enabled = 0;

static MENU_UPDATE_FUNC (hexdump_print_value_hex)
{
    MENU_SET_VALUE("0x%x",
        MEMX(hexdump_addr)
    );
}

static MENU_UPDATE_FUNC (hexdump_print_value_int32)
{
    MENU_SET_VALUE(
        "%d",
        MEMX(hexdump_addr)
    );
}

static MENU_UPDATE_FUNC (hexdump_print_value_int16)
{
    int value = MEMX(hexdump_addr);
    MENU_SET_VALUE(
        "%d %d",
        value & 0xFFFF, (value>>16) & 0xFFFF
    );
}

static MENU_UPDATE_FUNC (hexdump_print_value_int8)
{
    int value = MEMX(hexdump_addr);
    MENU_SET_VALUE(
        "%d %d %d %d",
        (int8_t)( value      & 0xFF),
        (int8_t)((value>>8 ) & 0xFF),
        (int8_t)((value>>16) & 0xFF),
        (int8_t)((value>>24) & 0xFF)
    );
}

static MENU_UPDATE_FUNC (hexdump_print_value_str)
{
    if (hexdump_addr & 0xF0000000) return;
    MENU_SET_VALUE(
        "%s",
        (char*)hexdump_addr
    );
}

static void
hexdump_toggle_value_int32(void * priv, int delta)
{
    MEM(hexdump_addr) += delta;
}

static void
hexdump_toggle_value_int16(void * priv, int delta)
{
    (*(int16_t*)(hexdump_addr+2)) += delta;
}

int hexdump_prev = 0;
void hexdump_back(void* priv, int dir)
{
    hexdump_addr = hexdump_prev;
}
void hexdump_deref(void* priv, int dir)
{
    if (dir < 0) hexdump_back(priv, dir);
    hexdump_prev = hexdump_addr;
    hexdump_addr = MEMX(hexdump_addr);
}
#endif

static int crash_log_requested = 0;
void request_crash_log(int type)
{
    crash_log_requested = type;
}

static int core_dump_requested = 0;
static int core_dump_req_from = 0;
static int core_dump_req_size = 0;
void request_core_dump(int from, int size)
{
    core_dump_req_from = from;
    core_dump_req_size = size;
    core_dump_requested = 1;
}

extern int GetFreeMemForAllocateMemory();

#ifdef FEATURE_DEBUG_LOGS
/* ------------------------------------------------------------------------
 * Debug > Debug logs: ML and every module write their event lines to one
 * file, ML/LOGS/DEBUG.LOG ("seconds.ms module: text"), through ML's disk
 * log (src/log.c) in append mode: callable from any task or handler (the
 * line is only copied to memory), on the card within 0.5 s, and what was
 * written stays there if the camera hangs.
 * ------------------------------------------------------------------------ */
#include "log.h"
#include "propvalues.h"
#include "patch.h"

static CONFIG_INT("debug.logs", debug_logs, 0);
#define DEBUG_LOG_FILE  "ML/LOGS/DEBUG.LOG"
#define DEBUG_LOG_BUF   (64 * 1024)
#define DEBUG_LOG_MAX   (4 * 1024 * 1024)       /* larger at the start: a new file */
static int debug_log_state;                     /* 0 not started, 1 running, -1 failed */
static char debug_log_early[4096];              /* lines before the log task runs */
static int debug_log_early_n;

/* before ML's config is read (the modules load first) the entry is not known yet: those
 * lines wait in debug_log_early, kept if the entry turns out ON, dropped if OFF */
int debug_log_enabled(void)
{
    return debug_log_state >= 0 && (debug_logs || !config_loaded());
}

int debug_log_line(const char * who, const char * text)
{
    if (!debug_log_enabled() || !text)
        return 0;
    char line[320];
    int ms = get_ms_clock();
    snprintf(line, sizeof(line), "%d.%03d %s: %s\n", ms / 1000, ms % 1000, who ? who : "ML", text);
    int n = strlen(line);
    if (debug_log_state > 0)
        return send_log_data((uint8_t *) line, n) == 0;

    uint32_t old = cli();
    int ok = debug_log_early_n + n <= (int) sizeof(debug_log_early);
    if (ok)
    {
        memcpy(debug_log_early + debug_log_early_n, line, n);
        debug_log_early_n += n;
    }
    sei(old);
    return ok;
}

void debug_log(const char * who, const char * fmt, ...)
{
    if (!debug_log_enabled())
        return;
    char text[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    debug_log_line(who, text);
}

/* ------------------------------------------------------------------------
 * What was on: the modules, the camera's state and every ML setting that is
 * not at its default. In the debug log at its start, then a line at each
 * change; in the crash and freeze logs too, so that a report says it by
 * itself. Only reads RAM; no names or serial numbers.
 * ------------------------------------------------------------------------ */
typedef void (*log_out_func)(const char * line);

/* one line with what matters when something goes wrong */
static void log_camera_line(char * line, int size)
{
    int fps = video_mode_fps * 100, low_res = -1, divider = -1, outputs = -1;
#ifdef CONFIG_PROP_MOVIE_CONTROL_PARAM
    fps = video_mode_fps_x100;
#endif
#ifdef LV_LOW_RES_SETTING
    low_res = LV_LOW_RES_SETTING;
#endif
#ifdef LV_FRAME_DIVIDER
    divider = LV_FRAME_DIVIDER;
#endif
#ifdef DISPLAY_DEVICE_PTR
    uint32_t dev = DISPLAY_DEVICE_PTR;
    if (dev >= 0x1000 && dev < 0x40000000 && !(dev & 3)) outputs = *(volatile uint32_t *)(dev + 0x18);
#endif
    snprintf(line, size,
        "camera: %s, mode %s (%x/%x), %d.%02d fps, LV %d, REC %d, card %s:, HDMI %d, outputs %x, "
        "low res %d, LV divider %d, GUI %d/%x, ML menu %d",
        is_movie_mode() ? "movie" : "photo", get_shootmode_name(shooting_mode), shooting_mode,
        shooting_mode_custom, fps / 100, fps % 100, lv, RECORDING,
        get_shooting_card()->drive_letter, ext_monitor_hdmi, outputs, low_res, divider,
        gui_state, CURRENT_GUI_MODE, gui_menu_shown());
}

/* f() for every ML setting: the core's (who = "ML"), then the loaded modules' */
static void log_each_setting(void (*f)(const char * who, const struct config_var * var, void * arg), void * arg)
{
    for (struct config_var * var = get_config_vars_start(); var < get_config_vars_end(); var++)
        f("ML", var, arg);
#ifdef CONFIG_MODULES
    for (int m = module_get_next_loaded(-1); m >= 0; m = module_get_next_loaded(m))
        for (module_config_t * c = module_get_config(m); c && c->name; c++)
            f(module_get_name(m), c->ref, arg);
#endif
}

struct log_settings
{
    log_out_func out;
    const char * who;
    char line[230];
};

static void log_setting(const char * who, const struct config_var * var, void * arg)
{
    struct log_settings * s = arg;
    int n = strlen(s->line);
    if (*var->value == var->default_value)
        return;
    if (n && (who != s->who || n + strlen(var->name) + 16 > sizeof(s->line)))
    {
        s->out(s->line);
        n = 0;
    }
    s->who = who;
    if (!n)
        snprintf(s->line, sizeof(s->line), "%s settings: %s=%d", who, var->name, *var->value);
    else
        snprintf(s->line + n, sizeof(s->line) - n, ", %s=%d", var->name, *var->value);
}

static void log_state(log_out_func out)
{
    char line[256];

#ifdef CONFIG_MODULES
    const char * result = module_get_load_result();
    snprintf(line, sizeof(line), "modules %s:", result ? result : "still loading");
    for (int m = module_get_next_loaded(-1); m >= 0; m = module_get_next_loaded(m))
    {
        int n = strlen(line);
        if (!module_get_load_error(m) && n < (int) sizeof(line) - 20)
            snprintf(line + n, sizeof(line) - n, " %s", module_get_name(m));
    }
    out(line);
    for (int m = 0; m < MODULE_COUNT_MAX; m++)
    {
        const char * why = module_get_load_error(m);
        if (!why) continue;
        snprintf(line, sizeof(line), "module not running: %s: %s", module_get_name(m), why);
        out(line);
    }
#endif

    log_camera_line(line, sizeof(line));
    out(line);

    /* raw units (1/8 EV): 0 = automatic */
    snprintf(line, sizeof(line), "exposure: shutter %d, aperture %d, ISO %d; lens: %s, %d mm",
        lens_info.raw_shutter, lens_info.raw_aperture, lens_info.raw_iso, lens_info.name, lens_info.focal_len);
    out(line);

#ifdef CONFIG_PROP_MOVIE_CONTROL_PARAM
    /* Canon's recording setup: size, rate, codec, bit depth, Canon Log... */
    snprintf(line, sizeof(line), "movie setting:");
    for (int i = 0; i < PROP_MOVIE_CONTROL_PARAM_LEN; i++)
    {
        int n = strlen(line);
        snprintf(line + n, sizeof(line) - n, "%s%02x", i % 4 ? "" : " ", movie_control_param[i]);
    }
    out(line);
#endif

    snprintf(line, sizeof(line), "free memory: malloc %d K, AllocateMemory %d K",
        GetFreeMemForMalloc() / 1024, GetFreeMemForAllocateMemory() / 1024);
    out(line);
#ifdef CONFIG_MMU_RUNTIME_PAGES_MAX
    mmu_state_line(line, sizeof(line));
    out(line);
#endif

    struct log_settings s = { .out = out, .who = 0, .line = "" };
    log_each_setting(log_setting, &s);
    if (s.line[0]) out(s.line);
}

static void log_state_debug(const char * line)
{
    debug_log_line("ML", line);
}

/* the settings' values at the last look, in log_each_setting()'s order */
static int * log_values;
static int log_values_n;

struct log_watch { int i, report; };

static void log_count(const char * who, const struct config_var * var, void * arg)
{
    (*(int *) arg)++;
}

static void log_watch_setting(const char * who, const struct config_var * var, void * arg)
{
    struct log_watch * w = arg;
    int i = w->i++, v = *var->value;
    if (i >= log_values_n) return;
    if (w->report && log_values[i] != v)
        debug_log("ML", "setting: %s %s=%d (was %d)", who, var->name, v, log_values[i]);
    log_values[i] = v;
}

/* debug_loop_task, every 200 ms with the debug log on: what changed since the last look */
static void log_changes_step(void)
{
    static char last[256];      /* empty: the first look, just after the report, only stores */
    char line[256];
    log_camera_line(line, sizeof(line));
    if (!streq(line, last))
    {
        if (last[0]) debug_log_line("ML", line);
        snprintf(last, sizeof(last), "%s", line);
    }

    static int ticks;
    if (ticks++ % 5) return;
#ifdef CONFIG_MMU_RUNTIME_PAGES_MAX
    static char last_mmu[200];
    mmu_state_line(line, sizeof(last_mmu));
    if (!streq(line, last_mmu))
    {
        if (last_mmu[0]) debug_log_line("ML", line);
        snprintf(last_mmu, sizeof(last_mmu), "%s", line);
    }
#endif
    int n = 0;
    log_each_setting(log_count, &n);
    struct log_watch w = { 0, 1 };
    if (n != log_values_n)      /* the first time (or modules loaded since): only store them */
    {
        if (log_values) free(log_values);
        log_values = malloc(n * sizeof(int));
        log_values_n = log_values ? n : 0;
        w.report = 0;
    }
    if (log_values) log_each_setting(log_watch_setting, &w);
}

/* debug_loop_task: the log task starts once the entry is on (file access, so not from
 * debug_log(), which may run in a handler) */
static void debug_log_step(void)
{
    if (debug_log_state > 0 && debug_logs)
    {
        /* the report waits for the modules (they load in their own task), 10 s at most */
        static int reported;
#ifdef CONFIG_MODULES
        if (!reported && !module_get_load_result() && get_ms_clock() < 10000) return;
#endif
        if (!reported) log_state(log_state_debug);
        reported = 1;
        log_changes_step();
    }
    if (!config_loaded() || debug_log_state)
        return;
    if (!debug_logs)
    {
        debug_log_early_n = 0;      /* boot lines of an OFF log: dropped */
        return;
    }

    uint32_t size;
    if (FIO_GetFileSize(DEBUG_LOG_FILE, &size) == 0 && size > DEBUG_LOG_MAX)
        FIO_RemoveFile(DEBUG_LOG_FILE);

    void * buf = malloc(DEBUG_LOG_BUF);
    if (!buf || init_log_append(buf, DEBUG_LOG_BUF, DEBUG_LOG_FILE, 500) < 0)
    {
        if (buf) free(buf);
        debug_log_state = -1;
        return;
    }

    struct tm t;
    LoadCalendarFromRTC(&t);
    char head[200];
    snprintf(head, sizeof(head), "\n=== %04d-%02d-%02d %02d:%02d:%02d, up %d ms, Magic Lantern %s (%s), %s\n",
             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec,
             get_ms_clock(), build_version, build_id, camera_model);
    send_log_data_str(head);
    debug_log_state = 1;
    if (debug_log_early_n)
    {
        send_log_data((uint8_t *) debug_log_early, debug_log_early_n);
        debug_log_early_n = 0;
    }
}
#else
int debug_log_enabled(void) { return 0; }
int debug_log_line(const char * who, const char * text) { return 0; }
void debug_log(const char * who, const char * fmt, ...) { }
#endif /* FEATURE_DEBUG_LOGS */

#ifdef DM_RING_PTR
/* Canon's DryosDebugMsg RAM rings (S = *DM_RING_PTR, "KUWA" handles at S+0x10/0x14/0x18),
 * the lines Canon logged before a crash, to a file in the OGDM format (tools/ring/dmx.py).
 * Read only; addresses checked against RAM. 0 = nothing written, else the blocks written */
#define DMR_S_LEN  0x348
#define DMR_MAGIC  0x4157554B   /* "KUWA" */
#define DMR_SLOT   0x54

static int dm_ram_ok(uint32_t a, uint32_t n)
{
    if (a & 3) return 0;
    if (a >= 0x1000 && a + n < 0x40000000) return 1;
    if (a >= 0x40001000 && a + n < 0x80000000) return 1;
    return 0;
}

static uint32_t dm_rd(uint32_t a)
{
    return dm_ram_ok(a, 4) ? *(volatile uint32_t *) a : 0;
}

static uint32_t dm_ring(uint32_t s, int k, uint32_t * len)
{
    uint32_t h = dm_rd(s + 0x10 + 4 * k);
    if (!dm_ram_ok(h, 0x80) || dm_rd(h) != DMR_MAGIC) return 0;
    uint32_t n = 0;
    for (int sub = 0; sub < 2; sub++)
    {
        uint32_t off = dm_rd(h + 4 * (2 + 15 * sub)), cnt = dm_rd(h + 4 * (4 + 15 * sub));
        if (off < 0x80 || off > 0x100000 || cnt > 0x4000) return 0;
        n = MAX(n, off + cnt * DMR_SLOT);
    }
    if (!dm_ram_ok(h, n)) return 0;
    *len = n;
    return h;
}

int dm_ring_dump(const char * name)
{
    uint32_t s = dm_rd(DM_RING_PTR);
    if (!dm_ram_ok(s, DMR_S_LEN) || !dm_rd(s + 0x0C)) return 0;
    uint32_t h[3], n[3], nb = 1;
    for (int k = 0; k < 3; k++) { h[k] = dm_ring(s, k, &n[k]); if (h[k]) nb++; }
    FILE * f = FIO_CreateFile(name);
    if (!f) return 0;
    uint32_t hdr[4] = { 0x4D44474F, 1, s, nb };    /* "OGDM", version, S, blocks */
    FIO_WriteFile(f, hdr, sizeof(hdr));
    uint32_t b[2] = { s, DMR_S_LEN };
    FIO_WriteFile(f, b, sizeof(b));
    FIO_WriteFile(f, (void *) s, DMR_S_LEN);        /* FIO_WriteFile uses the uncached alias */
    for (int k = 0; k < 3; k++)
    {
        if (!h[k]) continue;
        b[0] = h[k]; b[1] = n[k];
        FIO_WriteFile(f, b, sizeof(b));
        FIO_WriteFile(f, (void *) h[k], n[k]);
    }
    FIO_CloseFile(f);
    return nb;
}
#endif /* DM_RING_PTR */

#ifndef CONFIG_CRASH_LOG_DIR
#define CONFIG_CRASH_LOG_DIR ""     /* card root */
#endif

#ifdef CONFIG_CRASH_LOG
#ifdef FEATURE_DEBUG_LOGS
static FILE * log_file;
static void log_state_file(const char * line)
{
    my_fprintf(log_file, "%s\n", line);
}
#endif

static void save_crash_log()
{
    static char log_filename[100];

    int log_number = 0;
    for (log_number = 0; log_number < 100; log_number++)
    {
        snprintf(log_filename, sizeof(log_filename), crash_log_requested == 1 ? CONFIG_CRASH_LOG_DIR "CRASH%02d.LOG" : CONFIG_CRASH_LOG_DIR "ASSERT%02d.LOG", log_number);
        uint32_t size;
        if( FIO_GetFileSize( log_filename, &size ) != 0 ) break;
        if (size == 0) break;
    }

    FILE* f = FIO_CreateFile(log_filename);
    if (f)
    {
        my_fprintf(f, "%s\n", get_assert_msg());
        my_fprintf(f,
            "Magic Lantern version: %s\n"
            "Git commit: %s\n"
            "Built on %s by %s.\n",
            build_version,
            build_id,
            build_date,
            build_user);

        int M = GetFreeMemForAllocateMemory();
        int m = GetFreeMemForMalloc();
        my_fprintf(f,
            "Free Memory  : %dK + %dK\n",
            m/1024, M/1024
        );
#ifdef FEATURE_DEBUG_LOGS
        my_fprintf(f, "\nWhat was on, %d ms after power-on (read after the crash):\n", get_ms_clock());
        log_file = f;
        log_state(log_state_file);
        log_file = 0;
#endif

        FIO_CloseFile(f);
    }

    /* the same text in the debug log, and what Canon logged before it next to the file */
    debug_log("ML", "%s", get_assert_msg());
#ifdef DM_RING_PTR
    {
        char bin[100];
        snprintf(bin, sizeof(bin), "%s", log_filename);
        int len = strlen(bin);
        if (len > 4) snprintf(bin + len - 4, 5, ".BIN");
        int nb = dm_ring_dump(bin);
        debug_log("ML", "Canon's log before it: %s (%d blocks)", bin, nb);
    }
#endif

    msleep(1000);

    if (crash_log_requested == 1)
    {
        NotifyBox(5000, "Crash detected - log file saved.\n"
                        "Pls send " CONFIG_CRASH_LOG_DIR "CRASH%02d.LOG to ML devs.\n"
                        "\n"
                        "%s", log_number, get_assert_msg());
    }
    else
    {
        printf("%s\n", get_assert_msg());
        console_show();
    }

}

static void crash_log_step()
{
    static int dmlog_saved = 0;
    if (crash_log_requested)
    {
        //~ beep();
        save_crash_log();
        crash_log_requested = 0;
        msleep(2000);
    }

    if (core_dump_requested)
    {
        NotifyBox(100000, "Saving core dump, please wait...\n");
        save_mem_to_file((void*)core_dump_req_from, core_dump_req_from + core_dump_req_size, "COREDUMP.DAT");
        NotifyBox(10000, "Pls send COREDUMP.DAT to ML devs.\n");
        core_dump_requested = 0;
    }

    //~ bmp_printf(FONT_MED, 100, 100, "%x ", get_current_dialog_handler());
#ifndef CONFIG_CRASH_LOG_NO_DUMPF
    extern thunk ErrForCamera_handler;
    if (get_current_dialog_handler() == &ErrForCamera_handler)
    {
        if (!dmlog_saved)
        {
            beep();
            NotifyBox(10000, "Saving debug log...");
            call("dumpf");
        }
        dmlog_saved = 1;
    }
    else dmlog_saved = 0;
#else
    (void) dmlog_saved;
#endif
}
#endif

#ifdef CONFIG_FREEZE_LOG
/* Canon's GUI stuck while LiveView keeps running: buttons do nothing, only a battery
 * pull helps (R6 issue #9), and no crash log is written. Two checks, every 250 ms:
 * - CtrlSrv (Canon's dialogs) runs a timer of ours, posted every second;
 * - GuiMainTask (buttons, gui.c) is not handling the same event for long.
 * After 8 s stuck, once per boot: ML/LOGS/FREEZEnn.LOG with every task's state, wait
 * object, saved registers and stack, and ML's display locks (their DryOS handles, to
 * compare with the wait objects); Canon's log before it in
 * FREEZEnn.BIN (as for crash logs). Read only; nothing is drawn (the stuck task may
 * hold what drawing needs). If the GUI comes back, a line says after how long. */
#define FRZ_MS      8000
#define FRZ_WORDS   128     /* stack words per task */

extern int CtrlSrv_SetTimerAfter(int delay_ms, void (*cbr)(int, void *), void (*overrun_cbr)(int, void *), void *arg);
extern struct semaphore * winsys_sem;
extern unsigned int task_max;
extern int gui_main_struct;     /* struct in gui.c; only its words are logged */

static volatile uint32_t frz_beat;          /* get_ms_clock() when CtrlSrv last ran our timer */
static volatile int frz_pending;            /* our timer is posted, not run yet */
static volatile uint32_t frz_posted;        /* since when */

static void frz_cbr(int unused, void * arg)
{
    frz_beat = get_ms_clock();
    frz_pending = 0;
}

/* for tests (PTP call): CtrlSrv sleeps ms in one of its timers, a stuck GUI */
static void frz_stall_cbr(int unused, void * arg)
{
    msleep((int) arg);
}

int freeze_log_test(int ms)
{
    return CtrlSrv_SetTimerAfter(10, frz_stall_cbr, frz_stall_cbr, (void *) ms);
}

static char frz_buf[8192];
static int frz_len;
static FILE * frz_file;

static void frz_flush(void)
{
    if (frz_len && frz_file) FIO_WriteFile(frz_file, frz_buf, frz_len);
    frz_len = 0;
}

static void frz_printf(const char * fmt, ...)
{
    if (frz_len > (int) sizeof(frz_buf) - 512) frz_flush();
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(frz_buf + frz_len, sizeof(frz_buf) - frz_len, fmt, ap);
    va_end(ap);
    frz_len += strlen(frz_buf + frz_len);
}

static int frz_ram(uint32_t a, uint32_t n)
{
    if (a & 3) return 0;
    if (a >= 0x1000 && a + n < 0x40000000) return 1;
    if (a >= 0x40001000 && a + n < 0x80000000) return 1;
    return 0;
}

static void frz_words(const char * what, uint32_t a, int n)
{
    frz_printf("%s %08x:", what, a);
    if (!frz_ram(a, 4 * n)) { frz_printf(" -\n"); return; }
    for (int i = 0; i < n; i++)
        frz_printf(" %08x", ((volatile uint32_t *) a)[i]);
    frz_printf("\n");
}

static void frz_tasks(void)
{
    frz_printf("\nTasks: id name state wait_id wait_obj prio sleep stack+size used context\n");
    for (int id = 1; id <= (int) task_max; id++)
    {
        struct task_attr_str a;
        if (get_task_info_by_id(1, id, &a) != 0) continue;
        struct task * t = first_task + (id - 1);
        uint32_t ctx = (uint32_t) a.context;
        /* Canon's vsnprintf has no "-" flag */
        frz_printf("%3d %s st %d wait %d obj %08x prio %02x sleep %d %08x+%x used %x ctx %08x\n",
            id, a.name ? (char *) a.name : "?", a.state, a.wait_id, t->waitObjId, a.pri,
            t->sleepReason, a.stack, a.size, a.used, ctx);
        if (ctx < a.stack || ctx + 0x40 > a.stack + a.size) continue;
        frz_words("    regs", ctx, 16);
        uint32_t top = a.stack + a.size;
        uint32_t sp = ctx + 0x40;
        int n = MIN(FRZ_WORDS, (int) (top - sp) / 4);
        for (int i = 0; i < n; i += 8)
        {
            char what[16];
            snprintf(what, sizeof(what), "    +%03x", i * 4);
            frz_words(what, sp + 4 * i, MIN(8, n - i));
        }
    }
}

#ifdef FEATURE_DEBUG_LOGS
static void frz_line(const char * line)
{
    frz_printf("%s\n", line);
}
#endif

/* 0 = not saved, else the log number + 1 */
static int freeze_log_save(int ctrl, int gmt, uint32_t now)
{
    char name[48];
    int k;
    for (k = 0; k < 100; k++)
    {
        snprintf(name, sizeof(name), CONFIG_CRASH_LOG_DIR "FREEZE%02d.LOG", k);
        uint32_t size;
        if (FIO_GetFileSize(name, &size) != 0 || size == 0) break;
    }
    if (k == 100) return 0;
    frz_file = FIO_CreateFile(name);
    if (!frz_file) return 0;
    frz_len = 0;

    frz_printf("GUI stuck:%s%s\n",
        ctrl ? " CtrlSrv runs no timer" : "",
        gmt  ? " GuiMainTask stays on one event" : "");
    frz_printf("Magic Lantern version: %s\nGit commit: %s\nBuilt on %s by %s.\n",
        build_version, build_id, build_date, build_user);
    frz_printf("uptime %d ms; CtrlSrv: timer posted %d ms ago, last run %d ms ago\n",
        now, frz_pending ? (int) (now - frz_posted) : -1, frz_beat ? (int) (now - frz_beat) : -1);
    frz_printf("GuiMainTask: %s, type %d param %x obj %08x arg %x, for %d ms, %d events\n",
        gmt_busy.since ? (gmt_busy.where == 2 ? "in Canon's handler" : "in ML's handlers") : "waiting",
        gmt_busy.type, gmt_busy.param, gmt_busy.obj, gmt_busy.arg,
        gmt_busy.since ? (int) (now - gmt_busy.since) : 0, gmt_busy.count);
    frz_printf("lv %d, gui_state %d, ML menu %d, display on %d, dialog handler %08x, ML refresh %d\n",
        lv, gui_state, gui_menu_shown(), DISPLAY_IS_ON, (uint32_t) get_current_dialog_handler(),
        ml_refresh_display_needed);
    /* DryOS handles, as in the tasks' wait_obj */
    frz_printf("bmp_lock %08x, winsys_sem %08x\n", (uint32_t) bmp_lock, (uint32_t) winsys_sem);
    frz_words("gui_main_struct", (uint32_t) &gui_main_struct, 16);
#ifdef FEATURE_DEBUG_LOGS
    frz_printf("\nWhat was on:\n");
    log_state(frz_line);
#endif
    frz_tasks();
    frz_flush();
    FIO_CloseFile(frz_file);
    frz_file = 0;

#ifdef DM_RING_PTR
    snprintf(name, sizeof(name), CONFIG_CRASH_LOG_DIR "FREEZE%02d.BIN", k);
    dm_ring_dump(name);
#endif
    return k + 1;
}

static void freeze_log_note(int saved, const char * text, int ms)
{
    char name[48];
    snprintf(name, sizeof(name), CONFIG_CRASH_LOG_DIR "FREEZE%02d.LOG", saved - 1);
    FILE * f = FIO_CreateFileOrAppend(name);
    if (!f) return;
    my_fprintf(f, "\n%s after %d ms\n", text, ms);
    FIO_CloseFile(f);
}

static void freeze_log_task(void * unused)
{
    int saved = 0;          /* log number + 1 */
    uint32_t stuck = 0;     /* when it was saved, until the GUI moves again */

    TASK_LOOP
    {
        msleep(250);
        if (ml_shutdown_requested) break;
        uint32_t now = get_ms_clock();

        if (!DISPLAY_IS_ON)
        {
            /* Canon may hold its timers with the display off */
            frz_posted = now;
            continue;
        }

        /* once a second, 10 ms: CtrlSrv's timer pool is small, Canon needs it */
        if (!frz_pending && now - frz_posted >= 1000)
        {
            frz_posted = now;
            frz_pending = 1;
            if (CtrlSrv_SetTimerAfter(10, frz_cbr, frz_cbr, 0) & 1)
                frz_pending = 0;    /* CtrlSrv not up yet, or no free timer */
        }

        int ctrl = frz_beat && frz_pending && now - frz_posted > FRZ_MS;
        uint32_t g = gmt_busy.since;
        /* signed: an event that starts after "now" was read (since is also rounded up, |1) is
         * not 49 days old. Unsigned, it wrote a log with nothing stuck (R6 2026-12-26) */
        int gmt = g && (int) (now - g) > FRZ_MS;

        if ((ctrl || gmt) && !saved)
        {
            saved = freeze_log_save(ctrl, gmt, now);
            if (saved) stuck = now;
        }
        else if (!ctrl && !gmt && stuck)
        {
            freeze_log_note(saved, "GUI moving again", now - stuck);
            stuck = 0;
        }
    }
}

TASK_CREATE("freeze_log_task", freeze_log_task, 0, 0x1f, 0x1000);
#endif

static void
debug_loop_task( void* unused ) // screenshot, draw_prop
{
    TASK_LOOP
    {
#ifdef CONFIG_HEXDUMP
        if (hexdump_enabled)
            bmp_hexdump(FONT_SMALL, 0, 480-120, (void*) hexdump_addr, 32*10);
#endif

        #ifdef FEATURE_SCREENSHOT
        if (screenshot_sec)
        {
            info_led_blink(1, 20, 1000-20-200);
            screenshot_sec--;
            if (!screenshot_sec)
                take_screenshot(SCREENSHOT_FILENAME_AUTO, SCREENSHOT_BMP | SCREENSHOT_YUV);
        }
        #endif

        #ifdef CONFIG_RESTORE_AFTER_FORMAT
        if (MENU_MODE)
        {
            HijackFormatDialogBox_main();
        }
        #endif

        #if CONFIG_DEBUGMSG
        if (draw_prop)
        {
            dbg_draw_props(dbg_last_changed_propindex);
            continue;
        }
        #endif

        #ifdef FEATURE_DEBUG_LOGS
        debug_log_step();
        #endif

        #ifdef CONFIG_CRASH_LOG
        crash_log_step();
        #endif

        msleep(200);
    }
}

static void screenshot_start(void* priv, int delta)
{
    screenshot_sec = 10;
}

#ifdef FEATURE_SHOW_IMAGE_BUFFERS_INFO
static MENU_UPDATE_FUNC(image_buf_display)
{
    MENU_SET_VALUE(
        "%dx%d, %dx%d",
        vram_lv.width, vram_lv.height,
        vram_hd.width, vram_hd.height
    );
}
#endif

static MENU_UPDATE_FUNC(shuttercount_display)
{
#if defined(CONFIG_DIGIC_8X)
    // just shutter count value
    MENU_SET_VALUE("%d", shutter_count);
#else
    MENU_SET_VALUE(
        "%dK = %d+%d",
        (shutter_count_plus_lv_actuations + 500) / 1000,
        shutter_count, shutter_count_plus_lv_actuations - shutter_count
    );
#endif

    if (shutter_count_plus_lv_actuations > CANON_SHUTTER_RATING*2)
    {
        MENU_SET_WARNING(MENU_WARN_ADVICE, "Lets break Guiness World Records (rated lifespan %d).", CANON_SHUTTER_RATING);
    }
    else if (shutter_count_plus_lv_actuations > CANON_SHUTTER_RATING)
    {
        MENU_SET_WARNING(MENU_WARN_INFO, "Lifespans are for wimps (rated lifespan %d).", CANON_SHUTTER_RATING);
    }
    else if (shutter_count_plus_lv_actuations > CANON_SHUTTER_RATING/2)
    {
        MENU_SET_WARNING(MENU_WARN_INFO, "I hope I get to rated lifespan (rated lifespan %d).", CANON_SHUTTER_RATING);
    }
    else
    {
        MENU_SET_WARNING(MENU_WARN_INFO, "You may get around %d.", CANON_SHUTTER_RATING);
    }
}

#if defined(CONFIG_DIGIC_8X)
static MENU_UPDATE_FUNC(totalshutter_display)
{
    MENU_SET_VALUE("%d", shutter_count);
    MENU_SET_WARNING(
        MENU_WARN_ADVICE,
        "May drift a bit - check after restart for accurate values.");
}
static MENU_UPDATE_FUNC(totalmirror_display)
{
    MENU_SET_VALUE("%d", total_mirror_count);
    MENU_SET_WARNING(
        MENU_WARN_ADVICE,
        "May drift a bit - check after restart for accurate values.");
}
static MENU_UPDATE_FUNC(totalshoot_display)
{
    MENU_SET_VALUE("%d", total_shots_count);
    MENU_SET_WARNING(
        MENU_WARN_ADVICE,
        "May drift a bit - check after restart for accurate values.");
}
#endif

/* unit for the temperatures ML shows: 0 = Celsius, 1 = Fahrenheit */
static CONFIG_INT("temp.unit", temp_unit, 0);

int temp_display_value(int celsius)
{
    if (!temp_unit)
        return celsius;
    /* F = C * 1.8 + 32, rounded to the nearest degree */
    int f10 = celsius * 18 + 320;
    return (f10 + (f10 >= 0 ? 5 : -5)) / 10;
}

const char * temp_display_unit(void)
{
    return temp_unit ? SYM_DEGREE"F" : SYM_DEGREE"C";
}

#ifdef FEATURE_SHOW_CMOS_TEMPERATURE
#ifdef EFIC_CELSIUS
#define FAHRENHEIT (EFIC_CELSIUS * 9 / 5 + 32)
static MENU_UPDATE_FUNC(efictemp_display)
{
    MENU_SET_VALUE(
        "%d C, %d F, %d raw",
        EFIC_CELSIUS, FAHRENHEIT, efic_temp
    );
}
#else
static MENU_UPDATE_FUNC(efictemp_display)
{
    MENU_SET_VALUE(
        "%d raw (help needed)",
        efic_temp
    );
}
#endif

#ifdef FEATURE_SHOW_TEMP_SENSORS
/* Canon's own temperature sensors, read-only (see PROP_TEMP_* in property.h).
 * Sensor A is efic_temp (PROP_EFIC_TEMP). */
static volatile uint32_t temp_dram;
static volatile uint32_t temp_mimi_l;
static volatile uint32_t temp_mimi_r;
static volatile uint32_t temp_tft;
static volatile uint32_t temp_sh;
static volatile uint32_t temp_status;

PROP_HANDLER(PROP_TEMP_DRAM)   { temp_dram   = buf[0]; }
PROP_HANDLER(PROP_TEMP_MIMI_L) { temp_mimi_l = buf[0]; }
PROP_HANDLER(PROP_TEMP_MIMI_R) { temp_mimi_r = buf[0]; }
PROP_HANDLER(PROP_TEMP_TFT)    { temp_tft    = buf[0]; }
PROP_HANDLER(PROP_TEMP_SH)     { temp_sh     = buf[0]; }
PROP_HANDLER(PROP_TEMP_STATUS) { temp_status = buf[0]; }

/* entry->priv points to the raw value: rounded deg C + 128 */
static MENU_UPDATE_FUNC(temp_sensor_display)
{
    int raw = *(volatile uint32_t *) entry->priv;

    if (raw == 0)
    {
        /* TempSvc publishes 0 until its first reading */
        MENU_SET_VALUE("n/a");
        return;
    }
    MENU_SET_VALUE("%d%s", temp_display_value(raw - 128), temp_display_unit());
    MENU_SET_RINFO("%d raw", raw);
}

static MENU_UPDATE_FUNC(temp_status_display)
{
    int status = temp_status;

    MENU_SET_VALUE("%d", status);
    if (status == 0)
    {
        MENU_SET_RINFO("none");
    }
    else if (status == 3 || status == 4)
    {
        /* name from Canon's GUI handler for PROP_TEMP_STATUS */
        MENU_SET_RINFO("DISABLE_LV");
    }

    if (status != 0)
    {
        MENU_SET_WARNING(MENU_WARN_ADVICE,
            "Canon reports an overheat level. Let the camera cool down.");
    }
}

/* see PROP_HEAT_REMAIN_DISPLAY in property.h; only word 0 is valid */
static volatile uint32_t heat_remain = 0xFFFF;

PROP_HANDLER(PROP_HEAT_REMAIN_DISPLAY)
{
    if (len >= 4)
    {
        heat_remain = buf[0];
    }
}

int get_heat_remain_seconds(void)
{
    int remain = heat_remain;
    return remain == 0xFFFF ? -1 : remain;
}

static MENU_UPDATE_FUNC(heat_remain_display)
{
    int remain = get_heat_remain_seconds();

    if (remain < 0)
    {
        MENU_SET_VALUE("n/a");
    }
    else if (remain == HEAT_REMAIN_NO_LIMIT)
    {
        MENU_SET_VALUE("no limit");
    }
    else
    {
        MENU_SET_VALUE("%d min", remain / 60);
    }
    MENU_SET_RINFO("%d s", heat_remain);
}

/* see PROP_MOVIE_REMAIN_TIME in property.h; -1 until the first event */
static volatile int heat_budget = -1;
static volatile int heat_mode_row = -1;

PROP_HANDLER(PROP_MOVIE_REMAIN_TIME)
{
    if (len >= 8)
    {
        heat_budget = buf[0];
        heat_mode_row = (int16_t) (buf[1] & 0xFFFF);
    }
}

int get_heat_budget_percent(void)
{
    int budget = heat_budget;
    if (budget < 0 || budget > 0xFFFF)
    {
        return -1;
    }
    return budget * 100 / 0xFFFF;
}

static MENU_UPDATE_FUNC(heat_budget_display)
{
    int budget = heat_budget;
    int percent = get_heat_budget_percent();

    if (percent < 0)
    {
        MENU_SET_VALUE("n/a");
        return;
    }
    // raw value too: the drain is a few units per second, the percent
    // needs minutes to move.
    // No "%%" before another argument: on R6, Canon's vsnprintf printed
    // "95% (2191396)" for "%d%% (%d)", the same number at every budget,
    // as if "%%" used up an argument.
    MENU_SET_VALUE("%d%s (%d)", percent, "%", budget);
    MENU_SET_RINFO("row %d", heat_mode_row);
}
#endif
#endif

#if 0 // CONFIG_5D2
static void ambient_display(
    void *            priv,
    int            x,
    int            y,
    int            selected
)
{
    extern int lightsensor_raw_value;
    int ev = gain_to_ev_scaled(lightsensor_raw_value, 10);
    bmp_printf(
        selected ? MENU_FONT_SEL : MENU_FONT,
        x, y,
        "Ambient light: %d.%d EV",
        ev/10, ev%10
    );
    menu_draw_icon(x, y, MNI_ON, 0);
}
#endif

#ifdef FEATURE_DEBUG_PROP_DISPLAY
static CONFIG_INT("prop.i", prop_i, 0);
static CONFIG_INT("prop.j", prop_j, 0);
static CONFIG_INT("prop.k", prop_k, 0);

static MENU_UPDATE_FUNC (prop_display)
{
    unsigned prop = (prop_i << 24) | (prop_j << 16) | (prop_k);
    int* data = 0;
    size_t len = 0;
    int err = prop_get_value(prop, (void **) &data, &len);
    MENU_SET_VALUE(
    "%8x: %d: %x %x %x %x\n"
        "'%s' ",
        prop,
        len,
        len > 0x00 ? data[0] : 0,
        len > 0x04 ? data[1] : 0,
        len > 0x08 ? data[2] : 0,
        len > 0x0c ? data[3] : 0,
        strlen((const char *) data) < 100 ? (const char *) data : ""
    );
}

void prop_dump()
{
    FILE* f = FIO_CreateFile("ML/LOGS/PROP.LOG");
    if (!f)
    {
        return;
    }

    FILE* g = FIO_CreateFile("ML/LOGS/PROP-STR.LOG");
    if (!g)
    {
        FIO_CloseFile(f);
        return;
    }

    unsigned i, j, k;

    for( i=0 ; i<256 ; i++ )
    {
        if (i > 0x10 && i != 0x80) continue;
        for( j=0 ; j<=0xA ; j++ )
        {
            for( k=0 ; k<0x50 ; k++ )
            {
                unsigned prop = 0
                    | (i << 24)
                    | (j << 16)
                    | (k <<  0);

                bmp_printf(FONT_LARGE, 0, 0, "PROP %x...", prop);
                int* data = 0;
                size_t len = 0;
                int err = prop_get_value(prop, (void **) &data, &len);
                if (!err)
                {
                    my_fprintf(f, "\nPROP %8x: %5d:", prop, len );
                    my_fprintf(g, "\nPROP %8x: %5d:", prop, len );
                    for (unsigned int i = 0; i < (MIN(len,40)+3)/4; i++)
                    {
                        my_fprintf(f, "%8x ", data[i]);
                    }
                    if (strlen((const char *) data) < 100) my_fprintf(g, "'%s'", data);
                }
            }
        }
    }
    FIO_CloseFile(f);
    FIO_CloseFile(g);
    beep();
    redraw();
}

static void prop_toggle_i(void* priv, int unused) {prop_i = prop_i < 5 ? prop_i + 1 : prop_i == 5 ? 0xE : prop_i == 0xE ? 0x80 : 0; }
static void prop_toggle_j(void* priv, int unused) {prop_j = MOD(prop_j + 1, 0x10); }
static void prop_toggle_k(void* priv, int dir) {if (dir < 0) prop_toggle_j(priv, dir); prop_k = MOD(prop_k + 1, 0x51); }
#endif

#ifdef CONFIG_KILL_FLICKER
void menu_kill_flicker()
{
    gui_stop_menu();
    canon_gui_disable_front_buffer();
}
#endif


extern MENU_UPDATE_FUNC(tasks_print);
extern MENU_UPDATE_FUNC(batt_display);
extern MENU_SELECT_FUNC(tasks_toggle_flags);

extern int show_cpu_usage_flag;

static int gui_events_show = 0;
static MENU_SELECT_FUNC(gui_events_toggle);

static struct menu_entry debug_menus[] = {
    MENU_PLACEHOLDER("File Manager"),
#ifdef FEATURE_DEBUG_LOGS
    {
        .name = "Debug logs",
        .priv = &debug_logs,
        .max = 1,
        .help = "ML and every module log to ML/LOGS/DEBUG.LOG.",
        #ifdef CONFIG_CRASH_LOG
        .help2 = "Attach it to a report. Crashes are saved anyway.",
        #else
        .help2 = "Attach it to a report.",
        #endif
    },
#endif
#ifdef CONFIG_HEXDUMP
    {
        .name = "Memory Browser",
        .priv = &hexdump_enabled,
        .max = 1,
        .help = "Display memory contents in real-time (hexdump).",
        .children =  (struct menu_entry[]) {
            {
                .name = "HexDump",
                .priv = &hexdump_addr,
                .max = 0x20000000,
                .unit = UNIT_HEX,
                .icon_type = IT_PERCENT,
                .help = "Address to be analyzed. Press Q to select the digit to edit."
            },
            {
                .name = "Pointer dereference",
                .select = hexdump_deref,
                .help = "Changes address to *(int*)addr [SET] or goes back [PLAY]."
            },
            {
                .name = "Val hex32",
                .update = hexdump_print_value_hex,
                .select = hexdump_toggle_value_int32,
                .help = "Value as hex."
            },
            {
                .name = "Val int32",
                .update = hexdump_print_value_int32,
                .select = hexdump_toggle_value_int32,
                .help = "Value as int32."
            },
            {
                .name = "Val int16",
                .update = hexdump_print_value_int16,
                .select = hexdump_toggle_value_int16,
                .help = "Value as 2 x int16. Toggle: changes second value."
            },
            {
                .name = "Val int8",
                .update = hexdump_print_value_int8,
                .help = "Value as 4 x int8."
            },
            {
                .name = "Val string",
                .update = hexdump_print_value_str,
                .help = "Value as string."
            },
            MENU_EOL
        },
    },
#endif
    /*{
        .name        = "Flashlight",
        .select        = flashlight_lcd,
        .select_reverse = flashlight_frontled,
        .help = "Turn on the front LED [PLAY] or make display bright [SET]."
    },*/
    #ifdef FEATURE_SCREENSHOT
    {
        .name   = "Screenshot - 10s",
        .select = screenshot_start,
        .help   = "Screenshot after 10 seconds => VRAMx.BMP.",
        .help2  = "The screenshot will contain BMP and YUV overlays."
    },
    #endif
/*    {
        .name = "Menu screenshots",
        .select     = (void (*)(void*,int))run_in_separate_task,
        .priv = screenshots_for_menu,
        .help = "Take a screenshot for each ML menu.",
    }, */
#if CONFIG_DEBUGMSG
    #if 0
    {
        .name = "Draw palette",
        .select        = bmp_draw_palette,
        .help = "Display a test pattern to see the color palette."
    },
    #endif
    {
        .name = "Spy properties",
        .priv = &draw_prop,
        .max = 1,
        .help = "Show properties as they change."
    },
/*    {
        .name        = "Dialog test",
        .select        = dlg_test,
        .help = "Dialog templates (up/dn) and color palettes (left/right)"
    },*/
#endif
    {
        .name        = "Dump ROM and RAM",
        .priv        = dump_rom_task,
        .select      = run_in_separate_task,
    #if defined(CONFIG_DIGIC_45)
        .help = "ROM0.BIN:F0000000, ROM1.BIN:F8000000, RAM4.BIN"
    #elif defined(CONFIG_DIGIC_6)
        .help = "ROM0.BIN:      NA, ROM1.BIN:FE000000, RAM4.BIN"
    #elif defined(CONFIG_DIGIC_78X)
        .help = "ROM0.BIN:E0000000, ROM1.BIN:F0000000, RAM4.BIN"
    #endif
    },
    {
        .name        = "Dump image buffers",
        .priv        = dump_img_task,
        .select      = run_in_separate_task,
        .help = "Dump all image buffers (LV, HD, RAW) of this video mode."
    },
#ifdef FEATURE_UNMOUNT_SD_CARD
    {
        .name        = "Unmount SD card",
        .priv        = unmount_sd_card,
        .select      = run_in_separate_task,
        .help        = "Run before uploading files to a Wi-Fi card, to avoid data corruption.",
        .help2       = "No further writes will be performed on your card from the camera.",
    },
#endif
#ifdef FEATURE_DONT_CLICK_ME
    {
        .name        = "Don't click me!",
        .priv =         run_test,
        .select        = run_in_separate_task,
        .help = "The camera may turn into a 1DX or it may explode."
    },
#endif
#ifdef FEATURE_BOOTFLAG_MENU
    {
        .name       = "Bootflag settings",
        .select     = menu_open_submenu,
        .help       = "Change camera bootflag status",
        .children =  (struct menu_entry[]) {
            {
                .name   = "Disable bootflag",
                .select = bootflag_disable,
                .help   = "Calls DisableBootDisk EvProc"
            },
            {
                .name   = "Enable bootflag",
                .select = bootflag_enable,
                .help   = "Calls EnableBootDisk EvProc"
            },
            MENU_EOL,
        },
    },
#endif
#ifdef CONFIG_DEBUG_INTERCEPT
    {
        .name        = "DM Log",
        .priv        = j_debug_intercept,
        .select      = run_in_separate_task,
        .help = "Log DebugMessages"
    },
    {
        .name        = "TryPostEvent Log",
        .priv        = j_tp_intercept,
        .select      = run_in_separate_task,
        .help = "Log TryPostEvents"
    },
#endif
#ifdef FEATURE_SHOW_TASKS
    {
        .name = "Show tasks",
        .select = menu_open_submenu,
        .help = "Displays the tasks started by Canon and Magic Lantern.",
        .children =  (struct menu_entry[]) {
            {
                .name = "Task list",
                .update = tasks_print,
                .select = tasks_toggle_flags,
                #ifdef CONFIG_VXWORKS
                .help = "Task info: name, priority, stack memory usage.",
                #else
                .help = "Task info: ID, name, priority, wait_id, mem, state.",
                #endif
            },
            MENU_EOL
        }
    },
#endif
#ifdef FEATURE_SHOW_CPU_USAGE
#ifdef CONFIG_TSKMON
    {
        .name = "Show CPU usage",
        .priv = &show_cpu_usage_flag,
        .max = 3,
        .choices = (const char *[]) {"OFF", "Percentage", "Busy tasks (ABS)", "Busy tasks (REL)"},
        .help = "Display total CPU usage (percentage).",
    },
#endif
#endif
#ifdef FEATURE_SHOW_GUI_EVENTS
    {
        .name   = "Show GUI events",
        .priv   = &gui_events_show,
        .select = gui_events_toggle,
        .max    = 1,
        .help   = "Display GUI events (button codes).",
    },
#endif
#ifdef FEATURE_GUIMODE_TEST
    {
        .name = "Test GUI modes (DANGEROUS!!!)",
        .select = run_in_separate_task,
        .priv = guimode_test,
        .help = "Cycle through all GUI modes and take screenshots.",
    },
#endif
    MENU_PLACEHOLDER("Free Memory"),
#ifdef FEATURE_SHOW_IMAGE_BUFFERS_INFO
    {
        .name = "Image buffers",
        .update = image_buf_display,
        .icon_type = IT_ALWAYS_ON,
        .help = "Display the image buffer sizes (LiveView and Craw).",
        //.essential = 0,
    },
#endif
#ifdef FEATURE_SHOW_SHUTTER_COUNT
    {
        .name = "Shutter Count",
        .update = shuttercount_display,
        //.essential = FOR_MOVIE | FOR_PHOTO,
        #if defined(CONFIG_DIGIC_8X)
        .help = "Number of shutter actions. Open submenu to learn more.",
        .select = menu_open_submenu,
        .submenu_width = 710,
        .children =  (struct menu_entry[]) {
            {
                .name = "Total Shutter",
                .update = totalshutter_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Number of mechanical shutter actions (incl. sensor cleaning)",
            },
            {
                .name = "Total Mirror",
                .update = totalmirror_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Number of mirror move actions (DSLR, 0 on mirrorless)",
            },
            {
                .name = "Total Shots",
                .update = totalshoot_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Number of photos made. Incl. silent (electronic) shots",
            },
            MENU_EOL,
        },
        #else // no submenu, classic style
        .help = "Number of pics taken + number of LiveView actuations",
        .icon_type = IT_ALWAYS_ON,
        #endif
    },
#endif

#ifdef FEATURE_SHOW_CMOS_TEMPERATURE
    {
        .name = "Internal Temp",
        .update = efictemp_display,
        .icon_type = IT_ALWAYS_ON,
	 #if defined(EFIC_TEMP_HELP)
        .help = EFIC_TEMP_HELP,
	 #elif defined(EFIC_CELSIUS)
        .help = "EFIC chip temperature (somewhere on the mainboard).",
	 #else
	.help = "EFIC chip temperature (raw values).",
	.help2 = "http://www.magiclantern.fm/forum/index.php?topic=9673.0",
	 #endif
        //.essential = FOR_MOVIE | FOR_PHOTO,
        #ifdef FEATURE_SHOW_TEMP_SENSORS
        .help2 = "Open submenu for all Canon temperature sensors.",
        .select = menu_open_submenu,
        .submenu_width = 710,
        .children = (struct menu_entry[]) {
            {
                .name = "DRAM",
                .priv = (void *) &temp_dram,
                .update = temp_sensor_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Sensor named DRAM in Canon's log. Reader not known.",
            },
            {
                .name = "MIMI L",
                .priv = (void *) &temp_mimi_l,
                .update = temp_sensor_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Sensor named MIMIL in Canon's log. Location not known.",
            },
            {
                .name = "MIMI R",
                .priv = (void *) &temp_mimi_r,
                .update = temp_sensor_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Sensor named MIMIR in Canon's log. Location not known.",
            },
            {
                .name = "A",
                .priv = (void *) &efic_temp,
                .update = temp_sensor_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "I2C sensor, location not known. Same as Internal Temp.",
            },
            {
                .name = "TFT",
                .priv = (void *) &temp_tft,
                .update = temp_sensor_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "I2C sensor, probably near the rear LCD (TFT).",
            },
            {
                .name = "SH",
                .priv = (void *) &temp_sh,
                .update = temp_sensor_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Thermistor, probably at the shutter unit.",
            },
            {
                .name = "Temp status",
                .update = temp_status_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Canon's overheat level (PROP_TEMP_STATUS), 0 = none.",
                .help2 = "3 and 4: Canon's GUI handles them as DISABLE_LV.",
            },
            {
                .name = "Movie heat timer",
                .update = heat_remain_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Canon's remaining movie time before overheat stop.",
                .help2 = "Rounded down to 5 min (1 min below 5 min) by Canon.",
            },
            {
                .name = "Movie heat budget",
                .update = heat_budget_display,
                .icon_type = IT_ALWAYS_ON,
                .help = "Budget left in Canon's time-based heat model (0..65535).",
                .help2 = "Row: Canon's table row. Always 1 while this menu is open.",
            },
            {
                .name = "Unit",
                .priv = &temp_unit,
                .max = 1,
                .choices = CHOICES(SYM_DEGREE"C (Celsius)", SYM_DEGREE"F (Fahrenheit)"),
                .help = "Unit for the temperatures in this menu and the LiveView bar.",
            },
            MENU_EOL,
        },
        #endif
    },
#endif
    #if 0 // CONFIG_5D2
    {
        .name = "Ambient light",
        //~.display = ambient_display,
        .help = "Ambient light from the sensor under LCD, in raw units.",
        //.essential = FOR_MOVIE | FOR_PHOTO,
    },
    #endif
#ifdef CONFIG_BATTERY_INFO
    {
        .name = "Battery level",
        .update = batt_display,
        .help = "Battery remaining. Wait for 2% discharge before reading.",
        .icon_type = IT_ALWAYS_ON,
    },
#endif
#ifdef FEATURE_DEBUG_PROP_DISPLAY
    {
        .name = "PROP Display",
        .update = prop_display,
        .select = prop_toggle_k,
        // .select_reverse = prop_toggle_j,
        .select_Q = prop_toggle_i,
        .help = "Raw property display (read-only)",
    },
#endif
};

#if CONFIG_DEBUGMSG

static void * debug_token;

static void
debug_token_handler(
    void *            token,
    void *            arg1,
    void *            arg2,
    void *            arg3
)
{
    debug_token = token;
    DebugMsg( DM_MAGIC, 3, "token %08x arg=%08x %08x %08x",
        (unsigned) token,
        (unsigned) arg1,
        (unsigned) arg2,
        (unsigned) arg3
    );
}

//~ static int dbg_propn = 0;
#define MAXPROP 30
static unsigned dbg_props[MAXPROP] = {0};
static unsigned dbg_props_len[MAXPROP] = {0};
static unsigned dbg_props_a[MAXPROP] = {0};
static unsigned dbg_props_b[MAXPROP] = {0};
static unsigned dbg_props_c[MAXPROP] = {0};
static unsigned dbg_props_d[MAXPROP] = {0};
static unsigned dbg_props_e[MAXPROP] = {0};
static unsigned dbg_props_f[MAXPROP] = {0};
static void dbg_draw_props(int changed)
{
    dbg_last_changed_propindex = changed;
    int i;
    for (i = 0; i < dbg_propn; i++)
    {
    	int x =  80;
        unsigned property = dbg_props[i];
        unsigned len = dbg_props_len[i];
#ifdef CONFIG_VXWORKS
        uint32_t fnt = FONT_MONO_20;
        unsigned y =  15 + i * 20;
#else
        uint32_t fnt = FONT_MONO_12;
        int y =  15 + i * 12;
#endif
        if (i == changed) fnt = FONT(fnt, 5, COLOR_BG);
        char msg[100];
        snprintf(msg, sizeof(msg),
#ifdef CONFIG_VXWORKS
            "%08x %04x: %8lx %8lx %8lx %8lx",
#else
            "%08x %04x: %8lx %8lx %8lx %8lx %8lx %8lx",
#endif
            property,
            len,
            len > 0x00 ? dbg_props_a[i] : 0,
            len > 0x04 ? dbg_props_b[i] : 0,
            len > 0x08 ? dbg_props_c[i] : 0,
            len > 0x0c ? dbg_props_d[i] : 0
            #ifndef CONFIG_VXWORKS
           ,len > 0x10 ? dbg_props_e[i] : 0,
            len > 0x14 ? dbg_props_f[i] : 0
            #endif
        );
        bmp_puts(fnt, &x, &y, msg);
    }
}


static void *
debug_property_handler(
    unsigned        property,
    void *            UNUSED_ATTR( priv ),
    void *            buf,
    unsigned        len
)
{
    const uint32_t * const addr = buf;

    /*printf("Prop %08x: %2x: %08x %08x %08x %08x\n",
        property,
        len,
        len > 0x00 ? addr[0] : 0,
        len > 0x04 ? addr[1] : 0,
        len > 0x08 ? addr[2] : 0,
        len > 0x0c ? addr[3] : 0
    );*/

    if( !draw_prop )
        goto ack;

    // maybe the property is already in the array
    int i;
    for (i = 0; i < dbg_propn; i++)
    {
        if (dbg_props[i] == property)
        {
            dbg_props_len[i] = len;
            dbg_props_a[i] = addr[0];
            dbg_props_b[i] = addr[1];
            dbg_props_c[i] = addr[2];
            dbg_props_d[i] = addr[3];
            dbg_props_e[i] = addr[4];
            dbg_props_f[i] = addr[5];
            dbg_draw_props(i);
            goto ack; // return with cleanup
        }
    }
    // new property
    if (dbg_propn >= MAXPROP) dbg_propn = MAXPROP-1; // too much is bad :)
    dbg_props[dbg_propn] = property;
    dbg_props_len[dbg_propn] = len;
    dbg_props_a[dbg_propn] = addr[0];
    dbg_props_b[dbg_propn] = addr[1];
    dbg_props_c[dbg_propn] = addr[2];
    dbg_props_d[dbg_propn] = addr[3];
    dbg_props_e[dbg_propn] = addr[4];
    dbg_props_f[dbg_propn] = addr[5];
    dbg_propn++;
    dbg_draw_props(dbg_propn);

ack:
    return (void*)_prop_cleanup( debug_token, property );
}

#endif

#if defined(CONFIG_500D)
#define num_properties 2048
#elif defined(CONFIG_5DC)
#define num_properties 202
#else
#define num_properties 8192
#endif

void
debug_init( void )
{
#if CONFIG_DEBUGMSG
    draw_prop = 0;
    static unsigned* property_list = 0;
    if (!property_list) property_list = malloc(num_properties * sizeof(unsigned));
    if (!property_list) return;
    unsigned i, j, k;
    unsigned actual_num_properties = 0;

    unsigned is[] = {0x2, 0x80, 0xe, 0x5, 0x4, 0x1, 0x0};
    for( i=0 ; i<COUNT(is) ; i++ )
    {
        for( j=0 ; j<=0xA ; j++ )
        {
            for( k=0 ; k<0x50 ; k++ )
            {
                unsigned prop = 0
                    | (is[i] << 24)
                    | (j << 16)
                    | (k <<  0);

                property_list[ actual_num_properties++ ] = prop;

                if( actual_num_properties >= num_properties )
                    goto thats_all;
            }
        }
    }

thats_all:
    prop_register_slave(
        property_list,
        actual_num_properties,
        debug_property_handler,
        0,
        0
    );
#endif

}

CONFIG_INT( "debug.timed-dump",        timed_dump, 0 );

//~ CONFIG_INT( "debug.dump_prop", dump_prop, 0 );
//~ CONFIG_INT( "debug.dumpaddr", dump_addr, 0 );
//~ CONFIG_INT( "debug.dumplen", dump_len, 0 );

/*
struct bmp_file_t * logo = (void*) -1;
void load_logo()
{
    if (logo == (void*) -1)
        logo = bmp_load("ML/DOC/logo.bmp",0);
}
void show_logo()
{
    load_logo();
    if ((int)logo > 0)
    {
        kill_flicker(); msleep(100);
        bmp_draw_scaled_ex(logo, 360 - logo->width/2, 240 - logo->height/2, logo->width, logo->height, 0, 0);
    }
}*/

// initialization done AFTER reading the config file,
// but BEFORE starting ML tasks
void
debug_init_stuff( void )
{
    //~ set_pic_quality(PICQ_RAW);

    #ifdef CONFIG_WB_WORKAROUND
    if (is_movie_mode())
    {
        extern void restore_kelvin_wb(); /* movtweaks.c */
        restore_kelvin_wb();
    }
    #endif

    #ifdef CONFIG_5D3
    _card_tweaks();
    #endif
}

TASK_CREATE( "debug_task", debug_loop_task, 0, 0x1e, 0x2000 );


#ifdef CONFIG_INTERMEDIATE_ISO_INTERCEPT_SCROLLWHEEL
    #ifndef FEATURE_EXPO_ISO
    #error This requires FEATURE_EXPO_ISO.
    #endif

int iso_intercept = 1;

void iso_adj(int prev_iso, int sign)
{
    if (sign)
    {
        lens_info.raw_iso = prev_iso;
        iso_intercept = 0;
        iso_toggle(0, sign);
        if (lens_info.iso > 6400) lens_set_rawiso(0);
        iso_intercept = 1;
    }
}

int iso_adj_flag = 0;
int iso_adj_old = 0;
int iso_adj_sign = 0;

void iso_adj_task(void* unused)
{
    TASK_LOOP
    {
        msleep(20);
        if (iso_adj_flag)
        {
            iso_adj_flag = 0;
            iso_adj(iso_adj_old, iso_adj_sign);
            lens_display_set_dirty();
        }
    }
}

TASK_CREATE("iso_adj_task", iso_adj_task, 0, 0x1a, 0);

PROP_HANDLER(PROP_ISO)
{
    static unsigned int prev_iso = 0;
    if (!prev_iso) prev_iso = lens_info.raw_iso;

    if (iso_intercept && ISO_ADJUSTMENT_ACTIVE && lv && lv_disp_mode == 0 && is_movie_mode())
    {
        if ((prev_iso && buf[0] && prev_iso < buf[0]) || // 100 -> 200 => +
            (prev_iso >= 112 && buf[0] == 0)) // 3200+ -> auto => +
        {
            //~ bmp_printf(FONT_LARGE, 50, 50, "[%d] ISO+", k++);
            iso_adj_old = prev_iso;
            iso_adj_sign = 1;
            iso_adj_flag = 1;
        }
        else if ((prev_iso && buf[0] && prev_iso > buf[0]) || // 200 -> 100 => -
            (prev_iso <= 88 && buf[0] == 0)) // 400- -> auto => -
        {
            //~ bmp_printf(FONT_LARGE, 50, 50, "[%d] ISO-", k++);
            iso_adj_old = prev_iso;
            iso_adj_sign = -1;
            iso_adj_flag = 1;
        }
    }
    prev_iso = buf[0];
}

#endif

#ifdef CONFIG_RESTORE_AFTER_FORMAT

static int keep_ml_after_format = 1;

#ifdef CONFIG_DIALOG_TEXT_IN_CTRLSRV
/* Cams where dialog_redraw() doesn't repaint a dialog that is already
 * shown, and where Canon's dialog painting must not run in ML's tasks
 * (internals.h). The text is changed on the format dialog itself
 * (DIALOG_MnCardFormatBegin), then repainted with dialog_refresh(), both
 * in Canon's task CtrlSrv, where Canon changes and closes its dialogs: so
 * the dialog can't be closed half-way. The text is copied; the dialog is
 * looked up again in CtrlSrv, and nothing happens once it is closed. */
extern int CtrlSrv_SetTimerAfter(int delay_ms, void (*cbr)(int, void *), void (*overrun_cbr)(int, void *), void *arg);
extern int dialog_refresh(struct dialog * dialog);

#define FORMAT_DIALOG_ITEMS 16
static char format_dialog_text[FORMAT_DIALOG_ITEMS][64];
static volatile uint32_t format_dialog_dirty = 0;   /* one bit per item */
static volatile int format_dialog_pending = 0;

static void format_dialog_text_cbr(int unused, void *arg)
{
    format_dialog_pending = 0; /* later changes schedule a new call */

    struct dialog * dialog = (struct dialog *) MEM(DIALOG_MnCardFormatBegin);
    if (dialog && !streq(dialog->type, "DIALOG"))
        dialog = NULL;

    char text[64];
    for (int i = 0; i < FORMAT_DIALOG_ITEMS; i++)
    {
        uint32_t old_int = cli();
        int dirty = format_dialog_dirty & (1u << i);
        if (dirty)
        {
            memcpy(text, format_dialog_text[i], sizeof(text));
            format_dialog_dirty &= ~(1u << i);
        }
        sei(old_int);

        if (dirty && dialog)
            dialog_set_property_str(dialog, i, text);
    }

    if (dialog)
        dialog_refresh(dialog);
}

static void format_dialog_set_text(int item, const char * msg)
{
    if (item < 0 || item >= FORMAT_DIALOG_ITEMS)
        return;

    char text[64];
    snprintf(text, sizeof(text), "%s", msg);

    uint32_t old_int = cli();
    memcpy(format_dialog_text[item], text, sizeof(text));
    format_dialog_dirty |= 1u << item;
    int schedule = !format_dialog_pending;
    format_dialog_pending = 1;
    sei(old_int);

    /* one call at a time: CtrlSrv's timer pool is small */
    if (schedule && (CtrlSrv_SetTimerAfter(10, format_dialog_text_cbr, format_dialog_text_cbr, 0) & 1))
        format_dialog_pending = 0;
}
#endif

static void HijackCurrentDialogBox(int string_id, char* msg)
{
#ifdef CONFIG_DIALOG_TEXT_IN_CTRLSRV
    format_dialog_set_text(string_id, msg);
#else
    struct gui_task * current = gui_task_list.current;
    struct dialog * dialog = current->priv;
    if (dialog && !streq(dialog->type, "DIALOG")) return;
    dialog_set_property_str(dialog, string_id, msg);
    dialog_redraw(dialog);
#endif
}

static void HijackFormatDialogBox()
{
    if (MEM(DIALOG_MnCardFormatBegin) == 0) return;

    if (keep_ml_after_format)
        HijackCurrentDialogBox(4, "Format card, keep ML " FORMAT_BTN_NAME);
    else
        HijackCurrentDialogBox(4, "Format card, remove ML " FORMAT_BTN_NAME);
}

/* show keep / remove on the format dialog */
static void format_dialog_update()
{
#ifdef CONFIG_DIALOG_TEXT_IN_CTRLSRV
    HijackFormatDialogBox();    /* asynchronous, in CtrlSrv */
#else
    fake_simple_button(MLEV_HIJACK_FORMAT_DIALOG_BOX);
#endif
}

/* restore progress: on the dialog if the cam has a text item for it,
 * else in a NotifyBox (after the format no format dialog is left) */
static void format_status(char * msg)
{
#ifdef FORMAT_STR_LOC
    HijackCurrentDialogBox(FORMAT_STR_LOC, msg);
#else
    NotifyBox(3000, "%s", msg);
#endif
}

/* set while ML's files are copied to RAM, before the format may start */
static volatile int format_backup_running = 0;

int handle_keep_ml_after_format_toggle(struct event * event)
{
#ifndef CONFIG_PROP_REQUEST_CHANGE
    /* Without property writes gui_uilock() can't lock Canon's UI, so the
     * format dialog's buttons are held back here, before Canon sees them,
     * until the copy is done (ML's own events, < 0, still pass). */
    if (format_backup_running && event->param >= 0 && MENU_MODE && MEM(DIALOG_MnCardFormatBegin))
        return 0;
#endif

    if (event->param == FORMAT_BTN && MENU_MODE && MEM(DIALOG_MnCardFormatBegin))
    {
        keep_ml_after_format = !keep_ml_after_format;
        format_dialog_update();
        return 0;
    }
    
    return 1;
}

/**
 * for testing dialogs and string IDs
 */

static void HijackDialogBox()
{
    struct gui_task * current = gui_task_list.current;
    struct dialog * dialog = current->priv;
    if (dialog && !streq(dialog->type, "DIALOG")) return;
    int i;
    for (i = 0; i<255; i++) {
            char s[30];
            snprintf(s, sizeof(s), "%d", i);
            dialog_set_property_str(dialog, i, s);
    }
    dialog_redraw(dialog);
}

struct tmp_file {
    char name[50];
    void* buf;
    int size;
    int sig;
};

static struct tmp_file * tmp_files = 0;
static int tmp_file_index = 0;
static int tmp_size = 0;        /* bytes kept in RAM */
static int tmp_skipped = 0;     /* files that could not be kept */
#define TMP_MAX_FILES 200

/* Most cams keep up to 15 MB of ML files; a cam whose memory for this is
 * smaller sets CONFIG_RESTORE_AFTER_FORMAT_MAX_SIZE (internals.h). Each
 * file has its own buffer, so no large contiguous block is needed. */
#ifdef CONFIG_RESTORE_AFTER_FORMAT_MAX_SIZE
#define TMP_MAX_BUF_SIZE CONFIG_RESTORE_AFTER_FORMAT_MAX_SIZE
#else
#define TMP_MAX_BUF_SIZE 15000000
#endif

static int TmpMem_Init()
{
    ASSERT(!tmp_files);
    tmp_file_index = 0;
    tmp_size = 0;
    tmp_skipped = 0;
    if (!tmp_files) tmp_files = malloc(TMP_MAX_FILES * sizeof(struct tmp_file));
    if (!tmp_files)
    {
        HijackCurrentDialogBox(4, "Format: malloc error :(");
        beep();
        msleep(2000);
        return 0;
    }
    return 1;
}

static void TmpMem_Done()
{
    if (!tmp_files) return;
    for (int i = 0; i < tmp_file_index; i++)
        fio_free(tmp_files[i].buf);
    tmp_file_index = 0;
    free(tmp_files); tmp_files = 0;
}

static void TmpMem_UpdateSizeDisplay(int counting)
{
    int size_mb = tmp_size * 10 / 1024 / 1024;

    char msg[100];
    if (tmp_skipped && !counting)
        snprintf(msg, sizeof(msg), "ML size: %d.%d MB, %d file%s not kept", size_mb/10, size_mb%10, tmp_skipped, tmp_skipped == 1 ? "" : "s");
    else
        snprintf(msg, sizeof(msg), "Format       (ML size: %s%d.%d MB%s)", counting ? "> " : "", size_mb/10, size_mb%10, counting ? "..." : "");
    HijackCurrentDialogBox(3, msg);
}

static void TmpMem_AddFile(char* filename)
{
    if (!tmp_files) return;

    int filesize = FIO_GetFileSize_direct(filename);
    if (filesize == -1) return;

    /* don't add the same file twice (FAT names: ML/cropmks = ML/CROPMKS) */
    for (int i = 0; i < tmp_file_index; i++)
        if (strcasecmp(tmp_files[i].name, filename) == 0)
            return;

    if (tmp_file_index >= TMP_MAX_FILES || strlen(filename) >= sizeof(tmp_files[0].name)
        || tmp_size + filesize > TMP_MAX_BUF_SIZE)
    {
        tmp_skipped++;
        return;
    }

    void * buf = fio_malloc(MAX(filesize, 4));
    if (!buf)
    {
        tmp_skipped++;
        return;
    }
    if ((int) read_file(filename, buf, filesize) != filesize)
    {
        fio_free(buf);
        tmp_skipped++;
        return;
    }

    snprintf(tmp_files[tmp_file_index].name, sizeof(tmp_files[0].name), "%s", filename);
    tmp_files[tmp_file_index].buf = buf;
    tmp_files[tmp_file_index].size = filesize;
    tmp_files[tmp_file_index].sig = compute_signature(buf, filesize/4);
    tmp_file_index++;
    tmp_size += filesize;

    /* no not update on every file, else it takes too long (90% of time updating display) */
    static int aux = 0;
    if(should_run_polling_action(500, &aux))
    {
        char msg[100];

        snprintf(msg, sizeof(msg), "Reading %s...", filename);
        HijackCurrentDialogBox(4, msg);
        TmpMem_UpdateSizeDisplay(1);
    }
}

static void CopyMLDirectoryToRAM_BeforeFormat(char* dir, int (*is_valid_filename)(char*), int recursive_levels)
{
    struct fio_file file;
    struct fio_dirent * dirent = FIO_FindFirstEx( dir, &file );
    if( IS_ERROR(dirent) )
        return;

    do {
        if (file.name[0] == '.' || file.name[0] == '_') continue;
        if (file.mode & ATTR_DIRECTORY)
        {
            if (recursive_levels > 0)
            {
                char new_dir[0x80];
                snprintf(new_dir, sizeof(new_dir), "%s%s/", dir, file.name);
                CopyMLDirectoryToRAM_BeforeFormat(new_dir, is_valid_filename, recursive_levels-1);
            }
            continue; // is a directory
        }
        
        char fn[0x80];
        snprintf(fn, sizeof(fn), "%s%s", dir, file.name);

        /* the filter gets the whole path */
        if (is_valid_filename && !is_valid_filename(fn))
        {
            continue;
        }

        TmpMem_AddFile(fn);

    } while( FIO_FindNextEx( dirent, &file ) == 0);
    FIO_FindClose(dirent);
}

static int is_valid_fir_filename(char* filename)
{
    int n = strlen(filename);
    if ((n > 4) && (streq(filename + n - 4, ".FIR") || streq(filename + n - 4, ".fir")))
        return 1;
    return 0;
}

static int is_valid_log_filename(char* filename)
{
    int n = strlen(filename);
    if ((n > 4) && (streq(filename + n - 4, ".LOG") || streq(filename + n - 4, ".log")))
        return 1;
    return 0;
}

static int is_not_in_logs_dir(char* path)
{
    /* "ML/LOGS/", any case */
    const char * logs = "ML/LOGS/";
    for (int i = 0; logs[i]; i++)
    {
        char c = path[i];
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (c != logs[i])
            return 1;
    }
    return 0;
}

static void CopyMLFilesToRAM_BeforeFormat()
{
    /* this is the most important file, read it first */
    TmpMem_AddFile("AUTOEXEC.BIN");
    
    /* some important subdirectories from ML/ */
    CopyMLDirectoryToRAM_BeforeFormat("ML/FONTS/", 0, 0);
    CopyMLDirectoryToRAM_BeforeFormat("ML/MODULES/", 0, 0);
    CopyMLDirectoryToRAM_BeforeFormat("ML/SETTINGS/", 0, 1);

    /* FIR files from root dir */
    CopyMLDirectoryToRAM_BeforeFormat("", is_valid_fir_filename, 0);

    /* help pages, cropmarks and scripts before the rest: with a small
     * buffer (CONFIG_RESTORE_AFTER_FORMAT_MAX_SIZE), large logs or dumps
     * in ML/LOGS could use it up first */
    CopyMLDirectoryToRAM_BeforeFormat("ML/DOC/", 0, 0);
    CopyMLDirectoryToRAM_BeforeFormat("ML/CROPMKS/", 0, 0);
    CopyMLDirectoryToRAM_BeforeFormat("ML/SCRIPTS/", 0, 1);

    /* everything else from ML dir, except the logs */
    CopyMLDirectoryToRAM_BeforeFormat("ML/", is_not_in_logs_dir, 2);

    /* and, if we still have free space, also keep the logs */
    CopyMLDirectoryToRAM_BeforeFormat("ML/LOGS/", 0, 0);
    CopyMLDirectoryToRAM_BeforeFormat("", is_valid_log_filename, 0);
    
    /* restore Toshiba FlashAir files, if any */
    /* (normally, formatting this card from camera disables wifi operation) */
    /* (not sure which of those are strictly needed) */
    CopyMLDirectoryToRAM_BeforeFormat("B:/SD_WLAN/", 0, 0);
    CopyMLDirectoryToRAM_BeforeFormat("B:/GUPIXINF/", 0, 1);
    TmpMem_AddFile("B:/DCIM/100__TSB/FA000001.JPG");

    TmpMem_UpdateSizeDisplay(0);
}

// check if autoexec.bin is present on the card
static int check_autoexec()
{
    return is_file("AUTOEXEC.BIN");
}

/* writes a kept file back; 1 if the card holds it with the right size */
static int TmpMem_RestoreFile(struct tmp_file * f)
{
    /* the RAM copy must still be the one that was read */
    if ((int) compute_signature(f->buf, f->size/4) != f->sig)
        return 0;

    save_mem_to_file(f->buf, f->size, f->name);
    return (int) FIO_GetFileSize_direct(f->name) == f->size;
}

static void CopyMLFilesBack_AfterFormat()
{
    int i;
    char msg[100];
    int aux = 0;
    for (i = 0; i < tmp_file_index; i++)
    {
        if(should_run_polling_action(500, &aux))
        {
            snprintf(msg, sizeof(msg), "Restoring %s...", tmp_files[i].name);
            format_status(msg);
        }

        int ok = TmpMem_RestoreFile(&tmp_files[i]);

        /* the card may be mounted again only some time after the format
         * dialog closed: give the first file up to 10 s */
        for (int t = 0; !ok && i == 0 && t < 20; t++)
        {
            msleep(500);
            ok = TmpMem_RestoreFile(&tmp_files[i]);
        }

        if (!ok)
        {
            snprintf(msg, sizeof(msg), "Could not restore %s :(", tmp_files[i].name);
            format_status(msg);
            msleep(2000);
            FIO_RemoveFile(tmp_files[i].name);
            if (i <= 1) return;
            //else: if it copies AUTOEXEC.BIN and fonts, ignore the error, it's safe to run
        }
    }

    /* make sure we don't enable bootflag when there is no autoexec.bin (anymore) */
    if(check_autoexec())
    {
        format_status("Writing bootflags...");

        extern int bootflag_write_bootblock(void);
        if (!bootflag_write_bootblock())
        {
            beep_times(3);
            NotifyBox(5000, "Bootflags not written, use EosCard");
            msleep(5000);
        }
    }

    format_status("Magic Lantern restored :)");
    msleep(2000);
}

static void restart_after_format()
{
    /* restart the camera after formatting */
    format_status("Restarting camera...");
    msleep(1000);
    
    int reboot = 0;
    prop_request_change(PROP_REBOOT, &reboot, 4);
}

static void HijackFormatDialogBox_main()
{
    if (!MENU_MODE) return;
    if (MEM(DIALOG_MnCardFormatBegin) == 0) return;
    // at this point, Format dialog box is active
    
    #if defined(CONFIG_DUAL_SLOT) || defined(FORMATTING_CF_CARD)
    int ml_on_cf = (get_ml_card()->drive_letter[0] == 'A');
    if (ml_on_cf != FORMATTING_CF_CARD)
    {
        /* we are not formatting the ML card, no need to restore anything */
        /* wait for this dialog to close, or we would check it again and again */
        while (MEM(DIALOG_MnCardFormatBegin))
            msleep(200);
        return;
    }
    #endif

    // make sure we have something to restore :)
    if (!check_autoexec()) return;

    format_backup_running = 1;
    gui_uilock(UILOCK_EVERYTHING);

    int ready = 0;
    for (int tries = 0; tries < 3 && !ready; tries++)
        ready = TmpMem_Init();  /* may fail because of not enough memory */

    if (!ready)
    {
        /* give up on this dialog: the format will remove ML */
        gui_uilock(UILOCK_NONE);
        format_backup_running = 0;
        HijackCurrentDialogBox(4, "Format card, ML not kept (no memory)");
        while (MEM(DIALOG_MnCardFormatBegin))
            msleep(200);
        return;
    }

    // before user attempts to do something, copy ML files to RAM
    CopyMLFilesToRAM_BeforeFormat();
    gui_uilock(UILOCK_NONE);
    format_backup_running = 0;

    // all files copied, we can change the message in the format box and let the user know what's going on
    format_dialog_update();

    // waiting to exit the format dialog somehow
    while (MEM(DIALOG_MnCardFormatBegin))
        msleep(200);

    // and maybe to finish formatting the card
    while (MEM(DIALOG_MnCardFormatExecute))
        msleep(50);

    // card was formatted (autoexec no longer there) => restore ML
    if (keep_ml_after_format && !check_autoexec())
    {
        gui_uilock(UILOCK_EVERYTHING);
        CopyMLFilesBack_AfterFormat();
        TmpMem_Done();
        restart_after_format();
        /* needed? */
        gui_uilock(UILOCK_NONE);
    }
    else
    {
        TmpMem_Done();
    }
}
#endif

void debug_menu_init()
{
    #ifdef FEATURE_LV_DISPLAY_PRESETS
    extern struct menu_entry livev_cfg_menus[];
    menu_add( "Prefs", livev_cfg_menus,  1);
    #endif

    crop_factor_menu_init();
    customize_menu_init();
    menu_add( "Debug", debug_menus, COUNT(debug_menus) );
    
    #ifdef FEATURE_SHOW_FREE_MEMORY
    mem_menu_init();
    #endif
    
    movie_tweak_menu_init();
}

static MENU_SELECT_FUNC(gui_events_toggle)
{
    gui_events_show = !gui_events_show;

    if (gui_events_show) {
        console_show();
    } else {
        console_hide();
    }
}

void spy_event(struct event *event)
{
    if (!gui_events_show)
        return;

    if (event == NULL)
    {
        printf("Event NULL\n");
    }
    else
    {
        printf("Event param: %8x arg: %8x ", event->param, event->arg);
        if (event->obj == NULL)
        {
            printf(" obj:     NULL\n");
        }
        else
        {
            if ((int)event->obj & 0xf0000000)
            { // Old code avoids deref of these pointers.
              // There is no comment to explain why.  Possibly because if
              // they're an address, it would be in ROM?
                printf(" obj: %8x\n", event->obj);
            }
            else
            { // normal DryOS event
                // Old cams expect event->obj to be a valid pointer, but
                // it is not always on new cams.  Possibly, it wasn't always
                // on old cams...  but they don't crash on pointer derefs
                // to low memory locations.

                if ((int)event->obj < 0x4000)
                { // unpleasant hack, assume these are not valid pointers
                    printf(" obj: %8x\n", event->obj);
                }
                else
                {
                    // FIXME SJE work out what these fields are,
                    // at least enough to make them part of the event
                    // struct and stop doing dirty offsets reads through
                    // event->obj directly.
                    printf("*obj: %8x, %8x, %8x\n",
                           *(int*)(event->obj),
                           *(int*)(event->obj + 4),
                           *(int*)(event->obj + 8));
                }
            }
        }
    }
}

#ifdef CONFIG_5DC
static int halfshutter_pressed;
bool get_halfshutter_pressed() { return halfshutter_pressed; }
#else
bool get_halfshutter_pressed() { return HALFSHUTTER_PRESSED && !dofpreview; }
#endif

static int zoom_in_pressed = 0;
static int zoom_out_pressed = 0;
int get_zoom_out_pressed() { return zoom_out_pressed; }

int handle_buttons_being_held(struct event * event)
{
    // keep track of buttons being pressed
    #ifdef CONFIG_5DC
    if (event->param == BGMT_PRESS_HALFSHUTTER) halfshutter_pressed = 1;
    if (event->param == BGMT_UNPRESS_HALFSHUTTER) halfshutter_pressed = 0;
    #endif
    #ifdef BGMT_UNPRESS_ZOOM_IN
    if (event->param == BGMT_PRESS_ZOOM_IN) {zoom_in_pressed = 1; zoom_out_pressed = 0; }
    if (event->param == BGMT_UNPRESS_ZOOM_IN) {zoom_in_pressed = 0; zoom_out_pressed = 0; }
    #endif
    #ifdef BGMT_PRESS_ZOOM_OUT
    if (event->param == BGMT_PRESS_ZOOM_OUT) { zoom_out_pressed = 1; zoom_in_pressed = 0; }
    if (event->param == BGMT_UNPRESS_ZOOM_OUT) { zoom_out_pressed = 0; zoom_in_pressed = 0; }
    #endif
    
    (void)zoom_in_pressed; /* silence warning */

    return 1;
}

static void turn_on_display(void)
{
    #if defined(CONFIG_DIGIC_45)
    call("TurnOnDisplay");
    #elif defined(CONFIG_NO_DISPLAY_CALLS)
    extern void _turn_on_display(void);
    _turn_on_display();
    #endif
}

static void turn_off_display(void)
{
    #if defined(CONFIG_DIGIC_45)
    call("TurnOffDisplay");
    #elif defined(CONFIG_NO_DISPLAY_CALLS)
    extern void _turn_off_display(void);
    _turn_off_display();
    #endif
}

// those functions seem not to be thread safe
// calling them from gui_main_task seems to sync them with other Canon calls properly
int handle_tricky_canon_calls(struct event *event)
{
    // fake ML events are always negative numbers
    if (event->param >= 0)
        return 1;

    //~ static int k; k++;
    //~ bmp_printf(FONT_LARGE, 50, 50, "[%d] tricky call: %d ", k, event->param); msleep(1000);

    switch (event->param)
    {
        #ifdef CONFIG_RESTORE_AFTER_FORMAT
        case MLEV_HIJACK_FORMAT_DIALOG_BOX:
            HijackFormatDialogBox();
            break;
        #endif
        case MLEV_TURN_ON_DISPLAY:
            if (!DISPLAY_IS_ON)
            {
                turn_on_display();
            }
            break;
        case MLEV_TURN_OFF_DISPLAY:
            if (DISPLAY_IS_ON)
            {
                turn_off_display();
            }
            break;
        /*case MLEV_ChangeHDMIOutputSizeToVGA:
            ChangeHDMIOutputSizeToVGA();
            break;*/
        case MLEV_LCD_SENSOR_START:
            #ifdef CONFIG_LCD_SENSOR
            DispSensorStart();
            #endif
            break;
        case MLEV_REDRAW:
            _redraw_do();   /* todo: move in gui-common.c */
            break;
    }
    
    return 1;
}

// engio functions may fail and lock the camera
void EngDrvOut(uint32_t reg, uint32_t value)
{
    if (ml_shutdown_requested) return;
#if defined(CONFIG_200D)
    // 200D doesn't seem to do this check.  Compare ConnectWriteEDmac() on 70D,
    // where it calls into ff2bc3cc(), passing some channel info ptr.  That func
    // only returns the val if the LCLK bit is set.
    //
    // On 200D, no check.  And EngDrvOut() is inlined.

    // I've left the default for unknown cams to do the read from 0xc040_0008.
    // The c000_0000 region is still mapped, so it should still be safe.
    // And if they do need the read to have 2 bit set, no write occurs if
    // the device is missing (probably?).

    // Most likely, all D678X cams don't want this read.
#else // Digic 45 (3?)
    if (!(MEM(0xC0400008) & 0x2)) return; // this routine requires LCLK enabled
#endif
    _EngDrvOut(reg, value);
}

void engio_write(uint32_t* reg_list)
{
    if (!(MEM(0xC0400008) & 0x2)) return; // this routine requires LCLK enabled
    _engio_write(reg_list);
}
