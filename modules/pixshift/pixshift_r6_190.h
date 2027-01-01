/* pixshift for the R6 1.9.0: the position target of the sensor in the shared memory of Canon's
 * stabilizer controller, tried on the camera on 2027-01-01: moves of 1 and 10 pixels measured in
 * the RAW files as 0.989 and 10.03, the sensor stands still after 15 to 40 ms, and the target
 * stays through a shot. With the stabilizer off the target alone gives the position.
 *
 * Aligned 32-bit accesses only: an unaligned 8-byte read restarted the camera. */

#define PS_SHM          0xD9005000
#define PS_RD(o)        (*(volatile uint32_t *)(PS_SHM + (o)))
#define PS_WR(o, v)     (*(volatile uint32_t *)(PS_SHM + (o)) = (uint32_t)(v))

#define PS_TARGET_Y     0x158           /* u16 x 2: the two vertical coils */
#define PS_TARGET_X     0x15C           /* low u16: the horizontal coil */
#define PS_POS_Y1       0x4BC           /* high u16: where the sensor is, first vertical coil */
#define PS_POS_Y2X      0x4C0           /* low u16: second vertical coil, high u16: horizontal */

#define PS_LOOP_A       0x14C           /* high u16, all of the next word, low u16 of the third: */
#define PS_LOOP_B       0x150           /* 0 = each coil held at its target */
#define PS_LOOP_C       0x154
#define PS_GAIN         0x164           /* low u16: PS_GAIN_ON = the servo drives the coils */
#define PS_GAIN_ON      0x800
#define PS_RAMP_A       0x2B0           /* high u16, low u16 of the next word: steps left of a */
#define PS_RAMP_B       0x2B4           /* move of Canon's own */

/* The press of Canon's USB remote: (1 = pressed, argument). It only notes the press and posts it,
 * as the callbacks of the real button do (SW1() and SW2() in src/lens.c, consts.h) */
#define PS_SW1          ((void (*)(int, int)) (0xE029661A | 1))
#define PS_SW2          ((void (*)(int, int)) (0xE029665C | 1))
#define PS_NO_AF        1               /* SW1: bit 0 = no autofocus */
#define PS_SW2_ARG      3               /* SW2: what Canon's code always gives */

/* The same as in platform/R6.190/consts.h, which modules don't include; explained there */
#define CC_SW_CC_PTR        0x10AB8
#define CC_SW_CC_PTR_POST   0x68C4
#define CC_SELF_RELEASE_CB  0x108A8
#define CC_EVENT_FLAG       0x008
#define CC_SW_EVENTS_PEND   0x018
#define CC_SW_EVENTS_WORK   0x050
#define CC_SW_EVENT_MASK    0x3C00
#define CC_SW1_BYTE         0x0DF
#define CC_SW2_BYTE         0x0E0
#define CC_STATE            0x294
#define CC_RELSEQ_CC        0xB54
#define CC_RELSEQ           0x108AC
#define CC_STATE_SHOOT_START  5
#define CC_STATE_EXPOSURE_END 6

#define PS_CC_RMT_SW1   0x118          /* [cc+]: bytes, the remote's switches */
#define PS_CC_RMT_SW2   0x119
#define PS_CC_SOURCE    0x580           /* [cc+]: who pressed: 0 button or nobody, 1 USB remote */
#define PS_CC_INTERVAL  0x830           /* [cc+]: Canon's interval timer is running */
#define PS_JOB_A       0x9DEC          /* the two words behind PROP_LAST_JOB_STATE */
#define PS_JOB_B        0x9DF0
#define PS_JOB_EXPOSING 2               /* cleared about 10 ms after the last row is read out */

#define PS_PROP_IS_MODE 0x80040049      /* Canon's menu "IS mode": 0 = on, 1 = off */
/* bytes of PROP_LENS_STATIC_DATA and PROP_LENS_DYNAMIC_DATA (platform/R6.190/include/platform/lens.h) */
#define PS_LENS_IS_SWITCH   0xE8
#define PS_LENS_IS_FUNCTION 0xE9
#define PS_LENS_ST3         0x5D        /* & 4: the lens's stabilizer switch is on */

#define PS_CENTRE       0x8000
#define PS_UNITS_100PX  10748           /* units in 100 pixels: 16.384 per um, 6.56 um pixels */
#define PS_MOVE_MAX     170             /* hard limit of a move: 1.6 pixels (Canon's own: 7360) */
#define PS_BASE_MAX     3000            /* Canon's own target farther out than this: not used */
#define PS_AWAY         40              /* units: not standing still (0.4 pixels) */
#define PS_NEAR         18             /* units: at the target (the servo's noise is +- 12) */
