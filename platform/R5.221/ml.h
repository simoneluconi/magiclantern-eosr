#ifndef R5_ML_H
#define R5_ML_H
#include <stdint.h>
/* what start.c, ml.c and usb.c share */

/* ml.c: Magic Lantern itself */
enum { ML_WAITING, ML_RUNNING, ML_SKIPPED, ML_FAILED, ML_STARTING, ML_NO_FILES };
extern volatile uint32_t ml_state;          /* one of the above */
extern volatile uint32_t ml_error;          /* why it failed, 0 = nothing */
/* one round every 500 ms, from the start task */
void ml_step(uint32_t round);

/* start.c: the restart of Canon's CamIF, 0 = ready */
extern int32_t camif_result;
extern uint32_t camif_polls;

/* only in builds with CONFIG_PTP=y */
void usb_step(uint32_t round);                              /* usb.c */
int ml_command(uint32_t what, uint32_t arg, uint32_t *out); /* ml.c; out: 5 numbers. 0 = refused */
#endif
