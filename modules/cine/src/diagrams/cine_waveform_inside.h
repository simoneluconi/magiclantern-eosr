#ifndef _cine_waveform_inside_h_
#define _cine_waveform_inside_h_

/* What the files of the waveform share and nobody else needs */

#include "cine_waveform.h"

/* The other core sees what was written before this point first */
#define BARRIER() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define LENGTH(a) (sizeof(a) / sizeof((a)[0]))

#define SECOND 50u          /* ticks */

/* The address of a map: its low word, and the high one for memory window 2 */
#define MAP_LOW(n) (CINE_MAPS + (n) * 0x1E000u)
#define MAP_HIGH 2u

/* Canon's record of parameters for a live view */
#define PARAMETERS_BYTES 0x60u
#define ENABLED 0x5Cu           /* offset, 1 while the live view waits for the unit at every picture */

/* Reads a word of Canon's. It goes through the table cine_canon, so the unit tests can put a camera of their own behind it. */
static __attribute__((unused)) uint32_t word(uint32_t address)
{
    return cine_canon.read(address);
}

/* Reads one byte of Canon's, from the word that it is in. */
static __attribute__((unused)) uint32_t byte(uint32_t address)
{
    return word(address & ~3u) >> 8u * (address & 3u) & 0xFFu;
}

uint32_t cine_picture_counted_width(uint32_t width, uint32_t height);    /* the width that the unit counts, 0 for a picture that is not in the list of this camera */
uint32_t cine_has_external_display(void);     /* the picture goes to an HDMI cable */

#endif
