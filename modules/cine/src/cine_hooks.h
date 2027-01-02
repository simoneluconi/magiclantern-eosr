#ifndef _cine_hooks_h_
#define _cine_hooks_h_

/* Between the files of Canon's side: cine_canon_api.c has the functions of Canon's that we call, cine_hooks_driver.c the changes in Canon's program,
 * and the task in cine_waveform_task.c says when they are made. */

#include <stdint.h>

/* Asked once, before the first change and the first call of a function of Canon's: afterwards the program has our changes in it */
uint32_t cine_canon_is_known(void);

/* A menu holds the live view off. Canon leaves its menu mode first and opens the live view after that. Playback and the review of a picture
 * do not count */
int cine_hooks_live_view_is_held(void);

/* The last change that Magic Lantern refused, for the log: at which step, where, and the number of the error */
struct cine_refused { uint32_t step, address; int error; };
extern struct cine_refused cine_refused;

/* Only while the live view is held off. The answer is an enum cine_why; CINE_NEXT_LIVE_VIEW: not now, ask again */
uint32_t cine_hooks_waveform_apply(void);
uint32_t cine_hooks_waveform_remove(void);

#endif
