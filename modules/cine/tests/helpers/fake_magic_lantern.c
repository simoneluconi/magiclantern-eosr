/* Magic Lantern's functions and variables that cine_waveform_task.c and cine_log.c use, compiled with its real headers. See fake_magic_lantern.h */
#include <stdarg.h>
#include <stdio.h>
#include "dryos.h"
#include "module.h"
#include "config.h"
#include "property.h"
#include "lens.h"
#include "mem.h"
#include "timer.h"
#include "cine_ml.h"
#include "fake_magic_lantern.h"

struct magic_lantern magic_lantern = { .now = 1000, .movie = 1, .free_memory = 4000 * 1024 };
volatile int pc_gui_mode;
int lv = 1, video_mode_fps = 25, video_mode_fps_x100 = 2500, video_mode_size_code, __recording, __recording_custom, ml_shutdown_requested;

int get_ms_clock(void) { return magic_lantern.now; }
void msleep(int ms) { camera_time_passes(ms); }
bool is_movie_mode(void) { return magic_lantern.movie; }
int gui_menu_shown(void) { return magic_lantern.menu; }
int liveview_display_idle(void) { return lv; }
int GetFreeMemForAllocateMemory(void) { return magic_lantern.free_memory; }
int dci4k_active(void) { return magic_lantern.dci; }
int crmraw_busy(void) { return magic_lantern.raw_take; }
int lv_stop_request(const char *what, int (*done)(void), int most_ms) { return camera_stop_is_asked(done, most_ms); }

struct config_var *module_get_config_var(const char *name)
{
    static struct config_var raw = { .value = &magic_lantern.raw_video }, open_gate = { .value = &magic_lantern.open_gate },
        dci = { .value = &magic_lantern.dci_switch };
    return !strcmp(name, "crmraw.on") ? &raw : !strcmp(name, "opengate.mode") ? &open_gate : !strcmp(name, "dci4k.on") ? &dci : 0;
}

void NotifyBoxHide(void) { camera_shows_text(0); }
void NotifyBox(int ms, char *format, ...)
{
    char text[200];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof(text), format, list);
    va_end(list);
    camera_shows_text(text);
}

int debug_log_enabled(void) { return 1; }
int debug_log_line(const char *who, const char *text)
{
    camera_writes_log(text);
    return 1;
}
