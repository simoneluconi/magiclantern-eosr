/* Magic Lantern around cine_waveform_task.c: what its functions say and do is up to the camera of the test (fake_camera.h), which has the functions camera_...() */
#ifndef CINE_FAKE_MAGIC_LANTERN_H
#define CINE_FAKE_MAGIC_LANTERN_H

struct magic_lantern
{
    int now;                            /* its clock, ms */
    int movie, menu, recording;
    int raw_video, open_gate, dci;      /* the switches of crmraw and opengate, and whether dci4k is at work */
    int dci_switch, raw_take;           /* the switch of dci4k, and whether crmraw records */
    int free_memory;
};
extern struct magic_lantern magic_lantern;
extern volatile int pc_gui_mode;        /* CURRENT_GUI_MODE */

void camera_time_passes(int ms);
int camera_stop_is_asked(int (*done)(void), int most_ms);
void camera_shows_text(const char *text);       /* 0: the box goes away */
void camera_writes_log(const char *line);

#endif
