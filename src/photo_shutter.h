#ifndef _photo_shutter_h_
#define _photo_shutter_h_

/* Shoot > Fine shutter (photo_shutter.c) */

struct event;

/* every 50 ms; 1 while it is in use: the LiveView's exposure override is its own */
int photo_shutter_step(void);
/* 100 / the speed of the next photo (10340 = 1/103.4); 0: one of Canon's */
int photo_shutter_x100(void);

/* the main dial is ML's now; its event, 0 = taken */
int photo_shutter_owns_main_dial(void);
int handle_photo_shutter_dial(struct event * event);

/* movtweaks.c: the speed as text, without "1/" */
void shutter_fine_format(char * buf, int len, int x100);

#endif
