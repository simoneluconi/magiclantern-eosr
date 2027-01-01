/* gyrolog for the R6 1.9.0: Canon's IS controller shared memory and the sensor calibration.
 *
 * Source: Canon's IS debug logger (ImageStabilize::ISEventProc.c), start routine at E04BBD38
 * behind the event procedure "GyroLogStart [mode] [Dump num] [FreqDiv]": the ARM side gives
 * the IS controller N-sample buffers through the shared memory at 0xD9005000, starts it with
 * the mode halfword and waits for the done halfword. Canon's routine then writes
 * B:/GyroRec_N.csv and asserts when that file fails or the IS side is not done in 60 s; this
 * module never calls it, it drives the same words itself. Camera 2026-12-13 (USB tests,
 * ML-R6\research\gyro): works with the lens IS on and off, rate 8000 / FreqDiv samples/s. */

#define GL_BASE         0xD9005000
#define GL_PTR_PITCH    0x200   /* gyro, int32 x N */
#define GL_PTR_YAW      0x204
#define GL_PTR_ROLL     0x208
#define GL_PTR_AX       0x20C   /* accelerometer, 16-bit unsigned (centre 32768) in int32 x N */
#define GL_PTR_AY       0x210
#define GL_PTR_AZ       0x214
#define GL_PTR_HALL_A1  0x218   /* IBIS Hall sensors (sensor position), int32 x N */
#define GL_PTR_HALL_A2  0x21C
#define GL_PTR_HALL_B   0x220
#define GL_PTR_SH1      0x2A0   /* uint16 x N; always 0 in the tests */
#define GL_PTR_SH2      0x2A4
#define GL_MODE         0x238   /* u16: 1 gyro, 2 accel, 4 Hall, 5 all; written = start */
#define GL_DONE         0x23A   /* u16: 1 when N samples are in; the IS side does not clear it */
#define GL_COUNT        0x23C   /* N */
#define GL_FREQDIV      0x2A8   /* samples/s = 8000 / FreqDiv (Canon's default 2) */

#define GL_MODE_ALL     5
#define GL_BASE_RATE    8000

/* calibration (camera 2026-12-13, lens IS off): raw units per deg/s, from a 360 deg pan
 * checked with LiveView frames (yaw) and from the accelerometer angle (pitch, roll) */
#define GL_SCALE_PITCH  18351
#define GL_SCALE_YAW    18013
#define GL_SCALE_ROLL   72300
/* offsets at rest (raw); they drift a little with temperature */
#define GL_BIAS_PITCH   930
#define GL_BIAS_YAW     (-130)
#define GL_BIAS_ROLL    30030
/* accelerometer: centre 32768, about 16384 per g (16800 measured) */
#define GL_ACC_CENTRE   32768

/* Canon FIO "ChopT" (Storage::Storage.c), Thumb: int (const char * path, uint64_t file_size,
 * uint64_t cut) truncates a CLOSED file to file_size - cut, 0 = ok. MovMp4Writer cuts its
 * .DAT this way at the end of a clip (ChopFileTail E05EC6AC). */
#define GL_FIO_CHOP_TAIL 0xE07B50E3

/* Canon's own test for High Frame Rate (1 = on), Thumb. Canon's frame rate is then the one of
 * the slow-motion file (25 / 29.97), a quarter of the sensor's */
#define GL_IS_HFR() (((int (*)(void)) 0xE07A99EB)() == 1)

/* Axes in the camera frame (x right, y up, z back, right-handed), from the tests:
 * Pitch channel + = lens up (rotation about +x); Yaw channel + = pan right (so -y);
 * Roll channel + = counterclockwise seen from behind (+z). Accelerometer at rest upright:
 * Y raw below centre; lens down: Z raw above centre; Roll channel - (clockwise): X raw up. */
