/* crmraw: lossy Canon RAW (.CRM) video on the EOS R6 1.9.0, with Canon's own CRX encoder.
 *
 * Movie > RAW video (CRM): while it is ON in movie mode, the record button (and a lens or
 * assigned movie button) starts and stops a RAW take instead of Canon's recording. The take
 * goes to the card without AUTOEXEC.BIN; 23.98p, 25p, 50p and 59.94p.
 *
 * Port of the R6 RAW video recorder by Lucian Paraian (GPL): the capture, encoder and CRM
 * writer logic are his; this module repackages the final path of his recorder for this tree.
 * This file: menu, record button, file names, notes. */
#include <module.h>
#include <dryos.h>
#include <menu.h>
#include <config.h>
#include <propvalues.h>
#include <notify_box.h>
#include <bmp.h>
#include <fio-ml.h>
#include <stdarg.h>
#include "crmraw.h"
#include "crm_names.h"

static CONFIG_INT("crmraw.on", crm_on, 0);
static CONFIG_INT("crmraw.format", crm_size, CRM_SIZE_DEFAULT);  /* new name: the list order changed */
static CONFIG_INT("crmraw.sound", crm_sound_cfg, 1);

/* Canon's button events (type 0) */
#define KEY_REC_PRESS       0x2D    /* record button */
#define KEY_REC_RELEASE     0x2E
#define KEY_LENS_REC        0xD9    /* lens or assigned movie button: press only */
#define KEY_MENU            0x0C
#define KEY_MENU_RELEASE    0x0D
#define KEY_PLAY            0x12
#define KEY_PLAY_RELEASE    0x13
#define KEY_Q               0x2B
#define KEY_Q_RELEASE       0x2C
#define KEY_AFON_PRESS      0x46
#define KEY_AFON_RELEASE    0x47
#define Q_GUARD_MS          1500u   /* a start just after Q is refused (Q opened the Quick menu) */
#define TAKE_PRIO_HIGH      0x14    /* the take task above Canon's display tasks */

/* ---- task stacks ----
 * In movie LV DryOS system memory has about 32 KiB free in pieces (largest block 0x4008 on
 * R6 1.9.0), not enough for these three stacks: they are the module's own, and a stack is used
 * again only once the task that ran on it has ended (e.g. a card task still stuck in a write). */
static uint64_t take_stack[0x4000 / 8], writer_stack[0x2000 / 8], card_stack[0x2000 / 8];
static struct { uint64_t *stack; uint32_t size; uint32_t task; } crm_tasks[CRM_TASKS] = {
    [CRM_TASK_TAKE]   = { take_stack,   sizeof(take_stack),   1 },   /* 1: odd, no task yet */
    [CRM_TASK_WRITER] = { writer_stack, sizeof(writer_stack), 1 },
    [CRM_TASK_CARD]   = { card_stack,   sizeof(card_stack),   1 },
};

uint32_t crm_task_start(int which, const char *name, uint32_t prio, void (*entry)(void *))
{
    if ((unsigned)which >= CRM_TASKS || !task_ended(crm_tasks[which].task)) return 1;
    uint32_t t = task_create_with_stack(name, prio, crm_tasks[which].stack, crm_tasks[which].size, (void *)entry, 0);
    crm_tasks[which].task = t;
    return t;
}

int crm_tasks_ended(void)
{
    for (int i = 0; i < CRM_TASKS; i++) if (!task_ended(crm_tasks[i].task)) return 0;
    return 1;
}

/* ---- notes and notices ---- */
void crm_notice(int ms, const char *fmt, ...)
{
    char text[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    NotifyBox(ms, "%s", text);
}

/* the core's Debug > Debug logs (ML/LOGS/DEBUG.LOG, src/debug.c); 0 with an older core */
extern WEAK_FUNC(ret_0) int debug_log_enabled(void);
extern WEAK_FUNC(ret_0) int debug_log_line(const char * who, const char * text);

/* one line in the debug log (each take's own MVI_nnnn.TXT is written anyway) */
void crm_note(const char *fmt, ...)
{
    if (!debug_log_enabled()) return;
    char text[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    debug_log_line("crmraw", text);
}

/* ---- cards and names ---- */
/* the card in the other slot from the one with AUTOEXEC.BIN */
char crm_find_target(char *boot)
{
    char boot_path[] = "A:/AUTOEXEC.BIN", root[] = "A:/";
    uint32_t size;
    *boot = 0;
    for (char d = 'A'; d <= 'B'; d++)
    {
        boot_path[0] = d;
        if (FIO_GetFileSize(boot_path, &size)) continue;
        if (*boot) return 0;        /* both: no way to tell */
        *boot = d;
    }
    if (!*boot) return 0;
    root[0] = *boot == 'A' ? 'B' : 'A';
    return is_dir(root) ? root[0] : 0;
}

static int exists(const char *path, void *ctx)
{
    (void)ctx;
    uint32_t size;
    return !FIO_GetFileSize(path, &size);
}

/* X:/DCIM/100CANON, on a card where Canon has not made it yet (formatted, or emptied on a
 * computer). Harmless if it is there: Canon's CreateDirectory then only returns an error. */
static void dcim_create(char drive)
{
    char dcim[] = "A:/DCIM", dir[] = "A:/" CRM_DCIM_DIR;
    dcim[0] = dir[0] = drive;
    FIO_CreateDirectory(dcim);
    int err = FIO_CreateDirectory(dir);
    crm_note("no files in %s, create: %x", dir, err);
}

/* numbers of the files in X:/DCIM/100CANON. FindFirst fails for a missing folder and may for
 * an empty one: both are "no files" (crm_take_names checks the chosen name anyway). */
static int dcim_scan(char drive, uint8_t used[CRM_USED_BYTES])
{
    char dir[] = "A:/" CRM_DCIM_DIR "/";
    dir[0] = drive;
    memset(used, 0, CRM_USED_BYTES);
    struct fio_file *file = alloc_fio_file();
    if (!file) return 0;
    struct fio_dirent *d = FIO_FindFirstEx(dir, file);
    if (IS_ERROR(d)) { free(file); dcim_create(drive); return 1; }
    do
    {
        struct file_info info = convert_fio_file_info(file);
        if (!(info.mode & ATTR_DIRECTORY)) crm_used_mark(used, crm_dcim_number(info.name));
    } while (FIO_FindNextEx(d, file) == 0);
    FIO_FindClose(d);
    free(file);
    return 1;
}

static uint8_t dcim_used[CRM_USED_BYTES];

/* X:/DCIM/100CANON/MVI_nnnn.CRM next to Canon's movies, its log X:/MVI_nnnn.TXT */
uint32_t crm_take_names(char drive, char data[32], char log[32])
{
    if (!dcim_scan(drive, dcim_used)) return 0;
    uint32_t n = crm_dcim_pick(dcim_used, drive, exists, 0);
    if (!n) return 0;
    crm_dcim_name(data, drive, n);
    crm_dcim_log_name(log, drive, n);
    /* the pick skips numbers in the folder and existing logs; the data name is checked too */
    return exists(data, 0) ? 0 : n;
}

/* ---- record button ---- */
static uint32_t q_ms;

/* 24.00p excludes RAW (its rate fails the RAW rate check); open gate doesn't: RAW reads its
 * taller readout (5.5K 3:2, or the smaller sizes centred in it) */
static int other_modules_on(void) { return crm_rd(CRM_FPS24_WORD) != CRM_FPS24_STOCK; }
static int open_gate_on(void) { return crm_rd(CRM_OPENGATE_WORD) != CRM_OPENGATE_STOCK; }
/* Canon's rate column: 0 59.94p, 1 50p, 3 25p, 4 23.98p */
static int fast_rate(void) { return crm_rd(CRM_RATE_COLUMN) <= 1u; }

/* The sizes as the menu shows them: name, then what it is */
static const char *const size_help[CRM_SIZES] = {
    "5496x3656: whole sensor, 3:2. Needs Open gate 4K. 23.98/25p.",
    "5496x2904: full width, 17:9. 23.98/25p.",
    "5496x1920: full width, 2.86:1.",
    "5120x2144: 1.07x crop, 2.39:1.",
    "4352x2448: 1.26x crop, 16:9.",
    "4096x2304: 1.34x crop, 16:9.",
    "4096x2160: 1.34x crop, DCI 17:9.",
    "3840x2160: 1.43x crop, UHD 16:9.",
};
static uint32_t size_index(void) { return (uint32_t)crm_size < CRM_SIZES ? (uint32_t)crm_size : CRM_SIZE_DEFAULT; }
/* why the chosen size can't record now, or 0; *last (if given) the menu's short form */
static const char *size_refusal(const char **last)
{
    uint32_t i = size_index();
    const char *why = 0, *short_why = 0;
    if (i == CRM_SIZE_OPEN_GATE && !open_gate_on()) { why = "5.5K 3:2 needs Movie > Open gate 4K on"; short_why = "Open gate 4K off"; }
    else if (crm_sizes[i].height >= CRM_RAW_HEIGHT && fast_rate()) { why = "5.5K 3:2 and 17:9 record at 23.98p or 25p"; short_why = "Format needs 23.98/25p"; }
    if (last) *last = short_why;
    return why;
}
static int movie_standby(void) { return lv_movie_select == 2 && shooting_type == 3; }
/* REC is RAW's: RAW ON in movie standby, and neither open gate nor 24.00p in effect. With one of
 * them on, REC (key and remote) is Canon's own recording again, as the menu says ("turn it off
 * for RAW"); before, the press only showed a notice and nothing recorded */
static int raw_owns_rec(void) { return crm_on && movie_standby() && !other_modules_on(); }
/* for the core's info bar (lens.c): REC makes a take of this module, not Canon's clip */
int crm_raw_active(void) { return crm_on && !other_modules_on(); }
/* for the opengate module: the takes fit in Canon's own readout, so it stays off (all formats
 * but 5.5K 3:2, which needs its rows) */
int crmraw_own_frame(void) { return crm_raw_active() && size_index() != CRM_SIZE_OPEN_GATE; }

/* A refusal before the take task, as the task's own: the notice, Last take in the menu and the
 * debug log. Called from the key handler: NotifyBox and crm_note only copy text (no file, no
 * allocation; NotifyBox's lock is held just for the copy). */
#define START_NOTICE_MS 4000
static int start_refused(const char *last, const char *msg, const char *why)
{
    snprintf(crm_last, sizeof(crm_last), "%s", last);
    crm_last_take = 0;      /* no frame count from an earlier take next to it */
    NotifyBox(START_NOTICE_MS, "%s%s", msg, why ? why : "");
    crm_note("refused: %s%s", msg, why ? why : "");
    return 0;
}

/* 1 if the take task was started */
static int start_take(void)
{
    const char *why, *last = 0;
    if (gui_menu_shown()) return start_refused("Menu open", "Close the menu to record RAW", 0);
    if (crm_rd(CRM_GUI_MODE) != 0) return start_refused("Canon menu open", "Close Canon's menu to record RAW", 0);
    if (q_ms && crm_ms() - q_ms < Q_GUARD_MS) return start_refused("Q pressed", "RAW not started (Q pressed)", 0);
    if (other_modules_on()) return start_refused("24.00p ON", "RAW: turn off 24.00p first", 0);
    if (!crm_tasks_ended()) return start_refused("Last take still ending", "RAW: the last take is still ending", 0);
    if ((why = size_refusal(&last))) return start_refused(last, "RAW: ", why);
    crm_take_geom = crm_sizes[size_index()];
    crm_geom = &crm_take_geom;
    crm_sound_on = crm_sound_cfg;
    __atomic_store_n(&crm_stop_request, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&crm_busy, 1, __ATOMIC_RELEASE);
    /* The take task above Canon's display tasks at every rate. At 0x19, 50p takes stopped after
     * 2-14 s with this build's load ("frame overwritten during encode") and half the 23.98p takes
     * started in the first half minute after power-on stopped at a missed frame; at 0x14, 50p and
     * 59.94p ran until the buffer was full and 5 of 5 such 23.98p takes ran (R6, 2026-12-09). */
    int prio = TAKE_PRIO_HIGH;
    if (crm_task_start(CRM_TASK_TAKE, "crmraw", prio, crm_take_task) & 1u)
    {
        __atomic_store_n(&crm_busy, 0, __ATOMIC_RELEASE);
        return start_refused("Task failed", "RAW: task failed", 0);
    }
    return 1;
}

/* other modules (opengate, fps24) look this up weakly and stay off while a take is busy */
int crmraw_busy(void) { return __atomic_load_n(&crm_busy, __ATOMIC_ACQUIRE); }

/* While a take runs every press stops it (or cancels its setup) whatever the screen; with no
 * take, a press in movie standby with RAW ON starts one. The release is kept from Canon too. */
static int rec_event(int release)
{
    int busy = __atomic_load_n(&crm_busy, __ATOMIC_ACQUIRE);
    if (!busy && !raw_owns_rec()) return 1;
    if (release) return 0;
    if (!busy) start_take();
    else __atomic_store_n(&crm_stop_request, 1, __ATOMIC_RELEASE);
    return 0;
}

static unsigned int crm_key(unsigned int ctx)
{
    struct event *e = (struct event *)ctx;
    if (!e || e->type != 0) return 1;
    switch (e->param)
    {
        case KEY_REC_PRESS:  return rec_event(0);
        case KEY_LENS_REC:   return rec_event(0);
        case KEY_REC_RELEASE: return rec_event(1);
        /* Canon's MENU, playback and Quick menu stop LiveView, which broke the take: ignored while
         * it runs, as Canon ignores them during its own recordings. ML's menu still gets them. */
        case KEY_MENU: case KEY_MENU_RELEASE:
        case KEY_PLAY: case KEY_PLAY_RELEASE:
        case KEY_Q: case KEY_Q_RELEASE:
            if (__atomic_load_n(&crm_busy, __ATOMIC_ACQUIRE) && !gui_menu_shown()) return 0;
            if (e->param == KEY_Q) q_ms = crm_ms() | 1u;
            return 1;
        /* Canon's AF-ON switch event was seen arriving unpressed and starting Canon's own movie
         * recording; with RAW ON in movie standby, and during takes, it is kept from Canon */
        case KEY_AFON_PRESS:
        case KEY_AFON_RELEASE:
            return __atomic_load_n(&crm_busy, __ATOMIC_ACQUIRE) || raw_owns_rec() ? 0 : 1;
    }
    return 1;
}

/* Canon's answer to the remote side (1 handled, 0 refused), as Canon's own handlers give it;
 * until it comes the remote sends no further request. Called from the GUI task as Canon does,
 * only while the function's first bytes are the expected ones. */
static void remote_reply(int handled)
{
    const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)crm_sig_rc_reply.at;
    for (int i = 0; i < 8; i++) if (p[i] != crm_sig_rc_reply.b[i]) return;
    ((void (*)(int))(CRM_F_RC_REPLY | 1u))(handled);
}

/* Remote movie request (PTP / Bluetooth remote, gimbal). While a take runs every request stops
 * it, or cancels its setup (a gimbal sends "start" for every press); with RAW ON in movie
 * standby a start request starts a take and a stop request has nothing to do. Otherwise it is
 * Canon's request, untouched. */
static unsigned int crm_other(unsigned int ctx)
{
    struct event *e = (struct event *)ctx;
    if (!e || e->type != CRM_EVENT_REMOTE || e->param != CRM_REMOTE_MOVIE) return 1;
    int busy = __atomic_load_n(&crm_busy, __ATOMIC_ACQUIRE), handled = 1;
    if (!busy && !raw_owns_rec()) return 1;
    if (busy) __atomic_store_n(&crm_stop_request, 1, __ATOMIC_RELEASE);
    else if (e->obj) handled = start_take();
    remote_reply(handled);
    return 0;
}

/* recording indicator */
/* The take's status line, where NotifyBox writes, drawn only when its text changes (once a
 * second). A NotifyBox stays on screen by printing every 50 ms and redraws ML's screen on each
 * new text: during a take that kept ML's display conversion busy at 20 Hz (about 10% of the
 * CPU, R6 2026-12-09), time the 50p / 59.94p frames need. */
#define STATUS_X 50
#define STATUS_Y 50
#define STATUS_H ((int)fontspec_font(FONT_LARGE)->height)
#define STATUS_DOT_W 34     /* the red dot before the text, while recording */
#define STATUS_DOT_Y 13     /* its centre: the middle of FONT_LARGE's capitals (measured) */
static char status_text[64];
static int status_dot;
static void status_clear(void)
{
    if (!status_text[0]) return;
    bmp_fill(COLOR_EMPTY, STATUS_X, STATUS_Y, (status_dot ? STATUS_DOT_W : 0) + bmp_string_width(FONT_LARGE, status_text), STATUS_H);
    status_text[0] = 0;
}
static void status_show(int dot, const char *fmt, ...)
{
    char text[sizeof(status_text)];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    if (dot != status_dot) status_clear();      /* the text moves */
    status_dot = dot;
    if (!strcmp(text, status_text)) return;
    int x = STATUS_X + (dot ? STATUS_DOT_W : 0);
    int old_w = status_text[0] ? bmp_string_width(FONT_LARGE, status_text) : 0, new_w = bmp_string_width(FONT_LARGE, text);
    if (old_w > new_w) bmp_fill(COLOR_EMPTY, x + new_w, STATUS_Y, old_w - new_w, STATUS_H);
    if (dot)
    {
        bmp_fill(COLOR_BLACK, STATUS_X, STATUS_Y, STATUS_DOT_W, STATUS_H);
        fill_circle(STATUS_X + STATUS_DOT_W / 2, STATUS_Y + STATUS_DOT_Y, 10, COLOR_RED);
    }
    bmp_printf(FONT_LARGE, x, STATUS_Y, "%s", text);
    memcpy(status_text, text, sizeof(status_text));
}

/* While recording: a red dot, REC and the take's time (Canon's REC indicator stays off, Canon
 * is not recording). ML's own indicators (red frame, tally light) follow set_recording_custom.
 * The buffer only once it really fills (50p / 59.94p, or a card slower than the take), in % of
 * the store, then for the rest of the take; at 23.98p / 25p on a fast card it stays near 0 */
#define BUFFER_SHOW_MB 64u
static int buffer_shown;
static unsigned int crm_clock(unsigned int unused)
{
    (void)unused;
    if (!__atomic_load_n(&crm_busy, __ATOMIC_ACQUIRE)) { status_clear(); buffer_shown = 0; crm_play_step(); return 0; }
    /* not over ML's menu, which has REC on the RAW entry; drawn again after it */
    if (gui_menu_shown()) { status_text[0] = 0; return 0; }
    uint32_t s, buffered, total;
    int saving;
    crm_take_progress(&s, &buffered, &total, &saving);
    const uint32_t used_mb = buffered >> 20, total_mb = total >> 20;
    if (saving) status_show(0, "Saving RAW: %d MB left", (int)used_mb);
    else if (__atomic_load_n(&crm_recording, __ATOMIC_ACQUIRE))
    {
        if (used_mb >= BUFFER_SHOW_MB) buffer_shown = 1;
        /* "%d%s" with "%": Canon's vsnprintf drops an argument after "%%" */
        if (buffer_shown && total_mb)
            status_show(1, "REC RAW %d:%02d  buffer %d%s", (int)(s / 60u), (int)(s % 60u), (int)(used_mb * 100u / total_mb), "%");
        else
            status_show(1, "REC RAW %d:%02d", (int)(s / 60u), (int)(s % 60u));
    }
    /* the setup (checks, rate probe, leases) before the first frame */
    else if (crm_setup) status_show(0, "RAW: starting...");
    return 0;
}

/* ---- menu ---- */
static MENU_UPDATE_FUNC(crm_update)
{
    if (crm_busy) MENU_SET_RINFO("%s", crm_recording ? "REC" : "busy");
    else if (crm_raw_active())
    {
        const struct crm_geom *g = &crm_sizes[size_index()];
        uint32_t rate = crm_rd(CRM_RATE_COLUMN);
        MENU_SET_RINFO("%dx%d%s", (int)g->width, (int)g->height, !movie_standby() ? "" :
                       rate == 0u ? " 59.94p" : rate == 1u ? " 50p" : rate == 3u ? " 25p" : rate == 4u ? " 23.98p" : "");
    }
    /* the card without AUTOEXEC.BIN (crm_find_target); in the menu, just the slot ML isn't in */
    int ml_slot = get_ml_card()->drive_letter[0] == 'B' ? 2 : 1;
    MENU_SET_HELP("Takes go to the card in slot %d (ML is in slot %d).", 3 - ml_slot, ml_slot);
    const char *why = size_refusal(0);
    if (other_modules_on())
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "24.00p is ON: turn it off for RAW.");
    else if (crm_on && why)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "%s.", why);
    else if (crm_on && !movie_standby())
        MENU_SET_WARNING(MENU_WARN_ADVICE, "Works in movie mode, 23.98p/25p/50p/59.94p.");
}

static MENU_UPDATE_FUNC(crm_size_update)
{
    const char *why = size_refusal(0);
    MENU_SET_HELP("%s", size_help[size_index()]);
    if (crm_busy) MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Applies to the next take.");
    else if (why) MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "%s.", why);
}

static MENU_UPDATE_FUNC(crm_last_update)
{
    if (crm_last_take) MENU_SET_VALUE("%s, %d fr.", crm_last, (int)crm_last_frames);
    else MENU_SET_VALUE("%s", crm_last);
}

static MENU_UPDATE_FUNC(crm_locked_update)
{
    if (crm_busy) MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Applies to the next take.");
}

static struct menu_entry crm_menu[] =
{
    {
        .name   = "RAW video (CRM)",
        .priv   = &crm_on,
        .max    = 1,
        .update = crm_update,
        .help   = "Canon RAW (.CRM) with Canon's encoder. REC starts it.",
        .children = (struct menu_entry[]) {
            {
                .name    = "Format",
                .priv    = &crm_size,
                .max     = CRM_SIZES - 1,
                .update  = crm_size_update,
                .choices = CHOICES("5.5K 3:2 open gate", "5.5K 17:9", "5.5K 2.86:1", "5K 2.39:1", "4.3K 16:9", "4K 16:9", "4K DCI", "UHD"),
                .help2   = "A new format needs a camera restart.",
            },
            {
                .name    = "Sound",
                .priv    = &crm_sound_cfg,
                .max     = 1,
                .update  = crm_locked_update,
                .help    = "Canon's mic or jack, 48 kHz 16-bit stereo.",
            },
            {
                .name    = "Last take",
                .update  = crm_last_update,
                .icon_type = IT_ALWAYS_ON,
                .help    = "Result of the last take; details in its .TXT log.",
            },
            MENU_EOL,
        },
    },
};

/* ---- module ---- */
static unsigned int crm_init(void)
{
    if (!is_camera("R6", "1.9.0"))
    {
        printf("crmraw: EOS R6 1.9.0 only\n");
        return CBR_RET_ERROR;
    }
    menu_add("Movie", crm_menu, COUNT(crm_menu));
    return 0;
}

/* ML calls deinit only at shutdown and never frees module code (module.c, _module_unload_all),
 * so the callbacks, contexts, timers and sound block Canon may still hold stay valid. This
 * module must not be unloaded at runtime: a take, a quarantined lease or a context left with
 * Canon would call into freed memory. At shutdown a running take is asked to stop and given a
 * few seconds to close its files: the writer stops draining the store (crm_shutdown) so the
 * header of the frames already on the card is written in time. */
#define DEINIT_WAIT_MS 5000u
static unsigned int crm_deinit(void)
{
    if (__atomic_load_n(&crm_busy, __ATOMIC_ACQUIRE))
    {
        __atomic_store_n(&crm_shutdown, 1, __ATOMIC_RELEASE);
        __atomic_store_n(&crm_stop_request, 1, __ATOMIC_RELEASE);
        for (uint32_t start = crm_ms(); __atomic_load_n(&crm_busy, __ATOMIC_ACQUIRE) && crm_ms() - start < DEINIT_WAIT_MS;) msleep(50);
    }
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(crm_init)
    MODULE_DEINIT(crm_deinit)
MODULE_INFO_END()

MODULE_CBRS_START()
    MODULE_CBR(CBR_KEYPRESS_RAW_FIRST, crm_key, 0)
    MODULE_CBR(CBR_OTHER_EVENT, crm_other, 0)
    MODULE_CBR(CBR_SECONDS_CLOCK, crm_clock, 0)
MODULE_CBRS_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(crm_on)
    MODULE_CONFIG(crm_size)
    MODULE_CONFIG(crm_sound_cfg)
MODULE_CONFIGS_END()
