#ifndef _cine_pointer_h_
#define _cine_pointer_h_
#include <stdint.h>

/* 1: a pointer of Canon's to so many bytes of its memory can be right. The one check for all of them, before anything is read there.
 *
 * The same memory is seen twice: up to 0x3FFFFFFF through the cache, and from 0x40000000 on once more without it. Canon uses both: on an EOS R5 its
 * dialogs and the tables of its histogram lay in the second half. So no place asks for the lower half alone, also not the one word that is written
 * through such a pointer, release_live_view() in cine_waveform_driver.c: it is written in the view that Canon uses itself. The first 4 KB belong to nobody in either
 * of them, and nothing lies across the border. */
static inline __attribute__((always_inline)) uint32_t cine_pointer_is_valid(uint32_t pointer, uint32_t bytes)
{
    const uint32_t place = pointer & 0x3FFFFFFFu;
    return !(pointer & 3u) && pointer < 0x80000000u && place >= 0x1000u && place <= 0x40000000u - bytes;
}

#endif /* _cine_pointer_h_ */
