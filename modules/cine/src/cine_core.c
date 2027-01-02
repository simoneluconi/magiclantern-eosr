/* On which of the two cores this runs: 0 or 1. Magic Lantern's get_cpu_id() (arm-mcr.h) cannot tell a module: headers do not say there which processor
 * the camera has, and without that it always answers 0. */
#include "cine_waveform.h"

/* On which core does this run just now? Asks the processor itself. Returns 0 or 1. */
uint32_t cine_core_number(void)
{
    uint32_t mpidr;
    asm volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));    /* MPIDR, the lowest two bits are the core */
    return mpidr & 3u;
}
