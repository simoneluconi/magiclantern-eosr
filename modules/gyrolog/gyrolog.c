/** \file
 * gyrolog for the R6 1.9.0: the camera's gyro, accelerometer and the lens focal length, saved
 * next to each clip as a Gyroflow log (<clip>.jsonl, Gyroflow Protobuf in JSON lines), for
 * stabilization in post, zoom included.
 *
 * The R6 has a 3-axis gyro and a 3-axis accelerometer in its IS unit; Canon writes neither
 * into its MP4. Canon's IS controller fills N-sample buffers on request (gyrolog_r6_190.h).
 * While Canon records, this module keeps it running at 1 kHz with two buffer sets: when one
 * set is done the other is armed at once, then the done one is converted (deg/s, m/s²) and
 * written out one line per video frame, with the focal length the lens reports at that frame.
 *
 * The file is created at the REC start with the name the clip will get (Canon's current file
 * number, already the new clip's). After the stop the module checks that the clip is there; if Canon used another
 * name the log is copied to it (ML's FIO_RenameFile on the R6 is a copy), else it is kept as
 * GYROxxxx.jsonl.
 *
 * Times: microseconds from the REC start; frame n starts at (n-1) frame periods, each sample
 * at the moment its block was armed plus 1 ms per sample. Gyroflow aligns the log to the
 * video itself (sync); measured on one clip: the gyro about 28 ms early.
 * A block is never stopped half way: the IS side might go on writing into freed memory.
 * A clip started before the last block of the previous one is over (Movie Restart: about
 * 0.4 s after the stop) takes its first samples from that block, so none is missing.
 * Log (Debug > Debug logs, ML/LOGS/DEBUG.LOG): a line at the start and one at the stop of
 * each take.
 */

#include <module.h>
#include <dryos.h>
#include <property.h>
#include <propvalues.h>
#include <menu.h>
#include <config.h>
#include <fileprefix.h>
#include <timer.h>
#include <version.h>
#include <lens.h>

#include "gyrolog_r6_190.h"

/* src/mem.c: Canon's DMA-capable allocator (uncacheable), what Canon's own logger uses */
extern void * __priv_alloc_dma_memory(size_t size);
extern void   __priv_free_dma_memory(void * ptr);
/* Canon: largest free piece of the AllocateMemory pool (0 = ok) */
extern int GetSizeOfMaxRegion(int * largest);

/* the opengate module: recorded size while the open gate is live; 0 when not loaded */
extern WEAK_FUNC(ret_0) int opengate_frame_size(int * w, int * h);
/* the dci4k module: 1 while 4096x2160 is live */
extern WEAK_FUNC(ret_0) int dci4k_active(void);

#define GL_RATE     1000                        /* samples/s */
#define GL_DIV      (GL_BASE_RATE / GL_RATE)
#define GL_N        2048                        /* samples per block: about 2 s */
#define GL_TEXT     (96 * 1024)                 /* text buffer, written out at 2/3 */
#define GL_TEXT_MIN (8 * 1024)                  /* smallest one taken if memory is fragmented */
#define GL_ALLOC_RETRY_MS 5000                  /* ON without buffers: try again this often */
#define GL_FOCALS   512                         /* focal length changes kept per take */
#define GL_T0_US    90000                       /* time zero of the log after Canon's REC start: where it
                                                 * was when the task took it itself (file created) */

#define WR16(o, v)  (*(volatile uint16_t *)(GL_BASE + (o)) = (v))
#define WR32(o, v)  (*(volatile uint32_t *)(GL_BASE + (o)) = (uint32_t)(v))
#define RD16(o)     (*(volatile uint16_t *)(GL_BASE + (o)))

static CONFIG_INT("gyrolog.on", gl_ui, 0);

/* the 9 int32 channels in shared memory order, then the 2 uint16 ones */
static const uint16_t gl_ch_off[9] =
{
    GL_PTR_PITCH, GL_PTR_YAW, GL_PTR_ROLL, GL_PTR_AX, GL_PTR_AY, GL_PTR_AZ,
    GL_PTR_HALL_A1, GL_PTR_HALL_A2, GL_PTR_HALL_B,
};
enum { CH_PITCH, CH_YAW, CH_ROLL, CH_AX, CH_AY, CH_AZ };

struct gl_set
{
    void *      mem;
    int32_t *   ch[9];
    uint16_t *  sh[2];
    uint64_t    t_arm;                          /* get_us_clock() when started */
};

static struct gl_set gl_sets[2];
static int gl_cur;                              /* the set the IS side fills now */
static int gl_active;                           /* a take is being logged */
static FILE * gl_file;
static char * gl_text;
static int gl_text_size;                        /* GL_TEXT, or less if memory is fragmented */
static int gl_text_len;
static int gl_chunk;                            /* write size: a power of 2, >= 512 */
static uint32_t gl_data;                        /* log bytes written = file position */
static uint32_t gl_reserved;                    /* file size the reserve has reached, 0 none yet */
static int gl_rsv_on;                           /* reserving (off after a failure) */
static int gl_rsv_ms_max;                       /* longest reserve step, ms */
static int gl_nomem_take;                       /* this take had no memory: not tried again */
static uint64_t gl_t0;                          /* REC start, plus gl_t_base */
static int gl_t_base;                           /* 10^9 us (1000 s) steps taken off all times: an int of
                                                 * microseconds ends at 35:47, a clip can last 2 hours */
static volatile uint64_t gl_rec_on_us, gl_rec_off_us;   /* get_us_clock() at Canon's last REC start / stop */
static volatile int gl_rec, gl_recs;            /* recording now; REC starts so far */
static int gl_take;                             /* the one this take belongs to */
static int gl_t_end;                            /* us: no samples after this (REC stop + a frame) */
static char gl_dir[32];                         /* DCIM folder at the REC start */
static char gl_path[64];                        /* the log, named after the expected clip */
static char gl_base[48];                        /* <dir>/<prefix><number> of the expected clip */

/* video frames: exact period as integer us plus a remainder in 1/fps_num */
static int gl_fps_num, gl_fps_den;              /* frame rate = num / den */
static int gl_per_us, gl_per_rem;               /* period = per_us + per_rem / fps_num */
static int gl_frame;                            /* current frame number, from 1 */
static int gl_f_t, gl_f_frac;                   /* its start [us] and remainder */
static int gl_f_samples;                        /* IMU samples written in the current frame */
static int gl_readout_us;                       /* 0 when not known for the mode */

/* focal length history: changes only */
static struct { int t; int mm; } gl_focal[GL_FOCALS];
static int gl_n_focal, gl_focal_lost;

/* per take, for the log */
static int gl_blocks, gl_rows, gl_write_err;
static int gl_gap_max;                          /* us between a block's nominal end and the next arm */

/* the core's Debug > Debug logs (ML/LOGS/DEBUG.LOG, src/debug.c); 0 with an older core */
extern WEAK_FUNC(ret_0) int debug_log_enabled(void);
extern WEAK_FUNC(ret_0) int debug_log_line(const char * who, const char * text);

static void gl_log(const char * fmt, ...)
{
    if (ml_shutdown_requested || !debug_log_enabled()) return;
    char buf[220];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    debug_log_line("gyrolog", buf);
}

/* ------------------------------------------------------------------------
 * IS controller
 * ------------------------------------------------------------------------ */

/* The two sample sets (80 KB each, DMA) are taken while the feature is ON and kept from one
 * take to the next: after many LCD <-> EVF switches Canon's AllocateMemory pool has plenty
 * free but no piece that big (R6, 2026-12-24: largest 33 KB), and a take asking for them then
 * had no log. Taken at boot or when turned ON, given back when turned OFF. Sets already there
 * are kept. */
static int gl_alloc(void)
{
    const int size = 9 * GL_N * 4 + 2 * GL_N * 2;
    for (int s = 0; s < 2; s++)
    {
        if (gl_sets[s].mem) continue;
        /* Canon's allocator does not return NULL when no free piece is big enough: on the
         * R6 the camera rebooted (2026-12-24, largest piece 32 KB; patch_mmu.c saw the same
         * hang). Ask only for what fits, with the margin patch_mmu.c uses; its own 64 bytes
         * and alignment come on top. */
        int largest = 0;
        if (GetSizeOfMaxRegion(&largest) != 0 || largest < size + 64 + 4096) return 0;
        uint8_t * p = __priv_alloc_dma_memory(size);
        if (!p) return 0;
        gl_sets[s].mem = p;
        for (int c = 0; c < 9; c++) { gl_sets[s].ch[c] = (int32_t *) p; p += GL_N * 4; }
        for (int c = 0; c < 2; c++) { gl_sets[s].sh[c] = (uint16_t *) p; p += GL_N * 2; }
    }
    return 1;
}

static void gl_free(void)
{
    for (int s = 0; s < 2; s++)
    {
        if (gl_sets[s].mem) __priv_free_dma_memory(gl_sets[s].mem);
        gl_sets[s].mem = 0;
    }
}

/* between takes (task, IS side idle): sample sets taken while ON, given back when OFF */
static void gl_keep_sets(void)
{
    static int last_try, failed;
    if (!gl_ui)
    {
        if (gl_sets[0].mem || gl_sets[1].mem) gl_free();
        failed = 0;
        return;
    }
    if (gl_sets[0].mem && gl_sets[1].mem) return;
    int now = get_ms_clock();
    if (failed && now - last_try < GL_ALLOC_RETRY_MS) return;
    last_try = now;
    int ok = gl_alloc();
    if (!ok && !failed) gl_log("sample sets: not enough memory yet, trying again");
    if (ok && failed) gl_log("sample sets: taken");
    failed = !ok;
}

/* the IS side samples at 8 kHz: a quarter of a millisecond is more than one of its ticks */
static void gl_wait_us(int us)
{
    uint64_t t = get_us_clock();
    while ((int)(get_us_clock() - t) < us) { }
}

static void gl_arm(int s)
{
    struct gl_set * g = &gl_sets[s];
    WR16(GL_MODE, 0);
    for (int c = 0; c < 9; c++) WR32(gl_ch_off[c], g->ch[c]);
    WR32(GL_PTR_SH1, g->sh[0]);
    WR32(GL_PTR_SH2, g->sh[1]);
    WR32(GL_COUNT, GL_N);
    WR32(GL_FREQDIV, GL_DIV);
    WR16(GL_DONE, 0);                           /* left at 1 by the IS side */
    gl_wait_us(250);
    WR16(GL_MODE, GL_MODE_ALL);
    g->t_arm = get_us_clock();
    gl_cur = s;
}

/* stop with no block running: mode 0, pointers cleared */
static void gl_idle(void)
{
    WR16(GL_MODE, 0);
    for (int c = 0; c < 9; c++) WR32(gl_ch_off[c], 0);
    WR32(GL_PTR_SH1, 0);
    WR32(GL_PTR_SH2, 0);
}

/* wait for the running block, at most a block and a half */
static int gl_wait_done(void)
{
    int limit = get_ms_clock() + GL_N * 1500 / GL_RATE;
    while (!RD16(GL_DONE))
    {
        if (get_ms_clock() > limit) return 0;
        msleep(5);
    }
    return 1;
}

/* ------------------------------------------------------------------------
 * output: Gyroflow Protobuf, JSON lines (docs.gyroflow.xyz, "Gyroflow Protobuf")
 * ------------------------------------------------------------------------ */

/* Camera 12-24: long 4K 25p IPB takes with the log ON sometimes ended at 3:21 in
 * Canon's assert SystemIF::MapCpuBuffer.c:205, a 0-sector SD write from Canon's file
 * system (caller E01918B2), always when the log reached ~32.6-32.8 MB: just under
 * one 32 MiB allocation unit of 128 KiB clusters, growing cluster by cluster next to
 * the movie file. So the log's clusters are taken ahead of the data: one chunk is written
 * further on (the file system allocates and clears up to there) and the position goes back
 * to the data. At the stop, the file is closed and cut to the data (Canon's ChopT, as
 * the movie writer cuts its .DAT). The log is written in whole chunks (a power of 2,
 * 64 KiB with the full buffer): file offsets stay aligned, no partial sectors.
 * The clearing is card time taken from Canon's movie. v0.5.5 took 32 MiB in one go at the
 * start of every clip, also for a log under 1 MB: 0.5 to 1.8 s on the camera (12-25). Now
 * nothing until the log is GL_RSV_FROM long (about 1:40), then GL_RSV_STEP with each chunk
 * until at least GL_RSV_AHEAD past the data, up to the end of an allocation unit. */
#define GL_RSV_AU       (32u * 1024 * 1024)
#define GL_RSV_FROM     (16u * 1024 * 1024)
#define GL_RSV_AHEAD    (16u * 1024 * 1024)
#define GL_RSV_STEP     (1u * 1024 * 1024)

static void gl_reserve(int n)
{
    uint32_t data = gl_data + n;
    if (!gl_rsv_on || data <= GL_RSV_FROM) return;
    if (gl_reserved < data) gl_reserved = (data + GL_RSV_STEP - 1) & ~(GL_RSV_STEP - 1);
    if (gl_reserved >= ((data + GL_RSV_AHEAD + GL_RSV_AU - 1) & ~(GL_RSV_AU - 1))) return;
    uint32_t end = gl_reserved + GL_RSV_STEP;
    int t = get_ms_clock();
    if (FIO_SeekSkipFile(gl_file, end - gl_chunk, SEEK_SET) < 0
        || FIO_WriteFile(gl_file, gl_text, gl_chunk) != gl_chunk)
    {
        gl_rsv_on = 0;
        gl_log("reserve to %d failed: going on without it", (int) end);
    }
    else gl_reserved = end;
    if (FIO_SeekSkipFile(gl_file, gl_data, SEEK_SET) < 0) gl_write_err++;
    t = get_ms_clock() - t;
    if (t > gl_rsv_ms_max) gl_rsv_ms_max = t;
}

/* whole chunks only, unless all = 1 (end of the take: no reserve, the rest is cut) */
static void gl_flush_part(int all)
{
    int n = all ? gl_text_len : (gl_text_len & ~(gl_chunk - 1));
    if (n && gl_file)
    {
        if (!all) gl_reserve(n);
        if (FIO_WriteFile(gl_file, gl_text, n) != n) gl_write_err++;
        gl_data += n;
    }
    /* the tail (under one chunk, usually a few hundred bytes) to the front; forward copy,
     * the destination is before the source */
    for (int i = n; i < gl_text_len; i++)
        gl_text[i - n] = gl_text[i];
    gl_text_len -= n;
}

static void gl_flush(void)
{
    gl_flush_part(1);
}

static void gl_put(const char * fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    gl_text_len += vsnprintf(gl_text + gl_text_len, gl_text_size - gl_text_len, fmt, ap);
    va_end(ap);
    if (gl_text_len > gl_text_size * 2 / 3) gl_flush_part(0);
}

/* a value in thousandths as a JSON number (ML's snprintf has no %f) */
static const char * gl_milli(char * buf, int v)
{
    int a = v < 0 ? -v : v;
    snprintf(buf, 16, "%s%d.%03d", v < 0 ? "-" : "", a / 1000, a % 1000);
    return buf;
}

/* microseconds from the REC start as a number: gl_t_base * 10^9 + us */
#define GL_BASE_US  1000000000
static const char * gl_us(char * buf, int us)
{
    int g = gl_t_base + us / GL_BASE_US;
    if (g) snprintf(buf, 16, "%d%09d", g, us % GL_BASE_US);
    else snprintf(buf, 16, "%d", us);
    return buf;
}

/* raw * 1000 / scale without 64-bit math (raw up to a few million) */
static int gl_mdps(int raw, int scale)
{
    int q = raw / scale, r = raw % scale;
    return q * 1000 + r * 1000 / scale;
}

/* focal length [mm] at time t [us]; 0 if the lens reports none */
static int gl_focal_at(int t)
{
    for (int i = gl_n_focal - 1; i >= 0; i--)
        if (gl_focal[i].t <= t) return gl_focal[i].mm;
    return gl_n_focal ? gl_focal[0].mm : 0;
}

/* the lens can change focal length any time: note each change (task, every few ms) */
static void gl_focal_step(void)
{
    int mm = lens_info.focal_len;
    if (gl_n_focal && gl_focal[gl_n_focal - 1].mm == mm) return;
    if (gl_n_focal == GL_FOCALS)
    {
        /* keep the latest; the oldest are for frames already written */
        for (int i = 0; i < GL_FOCALS / 2; i++) gl_focal[i] = gl_focal[i + GL_FOCALS / 2];
        gl_n_focal = GL_FOCALS / 2;
        gl_focal_lost++;
    }
    gl_focal[gl_n_focal].t = (int)(get_us_clock() - gl_t0);
    gl_focal[gl_n_focal].mm = mm;
    gl_n_focal++;
}

static void gl_frame_open(int first)
{
    int mm = gl_focal_at(gl_f_t);
    char a[16], b[16];
    gl_put("{\"frame\":{\"startTimestampUs\":%s,\"endTimestampUs\":%s,\"frameNumber\":%d,",
           gl_us(a, gl_f_t), gl_us(b, gl_f_t + (gl_readout_us ? gl_readout_us : gl_per_us)), gl_frame);
    if (mm > 0) gl_put("\"lens\":[{\"focalLengthMm\":%d}],", mm);
    gl_put("\"imu\":[");
    gl_f_samples = 0;
}

static void gl_frame_close(void)
{
    gl_put("]}}\n");
}

static void gl_frame_next(void)
{
    gl_frame_close();
    gl_frame++;
    gl_f_t += gl_per_us;
    gl_f_frac += gl_per_rem;
    if (gl_f_frac >= gl_fps_num) { gl_f_frac -= gl_fps_num; gl_f_t++; }
    gl_frame_open(0);
}

/* one block: each sample into the frame it belongs to */
static void gl_emit(int s)
{
    struct gl_set * g = &gl_sets[s];
    /* 1000 s off all times, once the frame in progress is well past them */
    if (gl_f_t > GL_BASE_US + 10000000)
    {
        gl_t0 += GL_BASE_US;
        gl_t_base++;
        gl_f_t -= GL_BASE_US;
        if (gl_t_end) gl_t_end -= GL_BASE_US;
        for (int i = 0; i < gl_n_focal; i++) gl_focal[i].t -= GL_BASE_US;
    }
    int t = (int)(g->t_arm - gl_t0);
    char b[7][16];
    for (int i = 0; i < GL_N; i++, t += 1000000 / GL_RATE)
    {
        if (t < 0) continue;
        if (gl_t_end && t >= gl_t_end) break;
        while (t >= gl_f_t + gl_per_us) gl_frame_next();
        int gx =  gl_mdps(g->ch[CH_PITCH][i] - GL_BIAS_PITCH, GL_SCALE_PITCH);
        int gy = -gl_mdps(g->ch[CH_YAW][i]   - GL_BIAS_YAW,   GL_SCALE_YAW);
        int gz =  gl_mdps(g->ch[CH_ROLL][i]  - GL_BIAS_ROLL,  GL_SCALE_ROLL);
        /* m/s² in thousandths: 16384 per g, 9.80665 m/s² per g */
        int ax = -(g->ch[CH_AX][i] - GL_ACC_CENTRE) * 9807 / 16384;
        int ay = -(g->ch[CH_AY][i] - GL_ACC_CENTRE) * 9807 / 16384;
        int az =  (g->ch[CH_AZ][i] - GL_ACC_CENTRE) * 9807 / 16384;
        gl_put("%s{\"sampleTimestampUs\":%s,\"gyroscopeX\":%s,\"gyroscopeY\":%s,\"gyroscopeZ\":%s,"
               "\"accelerometerX\":%s,\"accelerometerY\":%s,\"accelerometerZ\":%s}",
               gl_f_samples ? "," : "", gl_us(b[6], t), gl_milli(b[0], gx), gl_milli(b[1], gy), gl_milli(b[2], gz),
               gl_milli(b[3], ax), gl_milli(b[4], ay), gl_milli(b[5], az));
        gl_f_samples++;
        gl_rows++;
    }
    gl_blocks++;
}

static int gl_hfr;                              /* High Frame Rate: the file plays 4x slower */

/* the sensor's frame rate as num / den (NTSC rates are x/1001) */
static void gl_set_rate(void)
{
    int x100 = video_mode_fps_x100 > 0 ? video_mode_fps_x100 : 2500;
    gl_hfr = GL_IS_HFR() && video_mode_size_code == 0 && x100 < 3000;
    if (gl_hfr) x100 *= 4;                      /* 25 -> 100, 29.97 -> 119.88 */
    if (x100 % 100)
    {
        gl_fps_num = (x100 + 50) / 100 * 1000;  /* 2398 -> 24000 */
        gl_fps_den = 1001;
    }
    else
    {
        gl_fps_num = x100 / 100;
        gl_fps_den = 1;
    }
    /* period [us] = den * 1000000 / num, kept exact with a remainder */
    int whole = 1000000 / gl_fps_num * gl_fps_den;
    int rem = 1000000 % gl_fps_num * gl_fps_den;
    gl_per_us = whole + rem / gl_fps_num;
    gl_per_rem = rem % gl_fps_num;
}

/* the sensor reads 4 rows per line time (27 MHz ticks): the time from the first row of the
 * picture to the last one, which Gyroflow needs for the rolling shutter */
#define GL_READOUT_US(rows, ticks) ((rows) / 4 * (ticks) / 27)
#define GL_HD_4K30  1140                        /* 4K up to 30p: 30.4 ms */
#define GL_HD_4K60  524                         /* 4K 50p / 59.94p: 15.6 ms */
#define GL_HD_OG    576                         /* open gate: 21.2 ms */
#define GL_AF_ROWS  (4 * 84)                    /* read among the picture's rows in the fast modes */
#define GL_FHD_US   10900                       /* FHD up to 59.94p, from the measure below */
#define GL_HFR_US   6850                        /* FHD 100p / 119.88p: 12 rows in 722 ticks */
/* checked on the camera with the bands of a 1000 Hz LED (4K 25p / 50p, open gate, FHD 25p /
 * 50p / 100p, the 1.6x crop of 4K and FHD at 25p and 50p): within 2.5% */

/* header + frame 1: the recorded size and the sensor area it comes from (R6: 5472x3648,
 * 6.56 um pixels; areas measured on the camera over HDMI). FHD uses the full width, 4K UHD
 * the centre 5130x2886, open gate the full height. */
static void gl_header(void)
{
    int w = 3840, h = 2160, cx = 171, cy = 381, cw = 5130, ch = 2886;
    int ow, oh;
    int fast = video_mode_fps_x100 > 3000;
    gl_readout_us = 0;                          /* not known */
    if (opengate_frame_size(&ow, &oh))
    {
        w = ow; h = oh; cy = 0; ch = 3648;
        cw = w * 3 == h * 4 ? 4864 : 5472;      /* 4:3 from the full height */
        cx = (5472 - cw) / 2;
        gl_readout_us = GL_READOUT_US(ch + GL_AF_ROWS, GL_HD_OG);
    }
    else
    {
        int fhd = video_mode_size_code == 0;
        if (fhd) { w = 1920; h = 1080; }
        if (dci4k_active()) { w = 4096; cx = 0; cw = 5472; }    /* 17:9, full width */
        if (video_mode_crop || video_mode_movie_crop)
        {
            /* 1.6x crop, the same area and line times for 4K and FHD */
            cw = 3408; ch = 1917; cx = (5472 - cw) / 2; cy = (3648 - ch) / 2;
            if (!gl_hfr)
                gl_readout_us = fast ? GL_READOUT_US(ch + GL_AF_ROWS * ch / 2886, GL_HD_4K60)   /* 10.4 ms */
                                     : GL_READOUT_US(ch, GL_HD_4K30);                           /* 20.2 ms */
        }
        else if (fhd)
        {
            cx = 0; cy = 285; cw = 5472; ch = 3078;
            gl_readout_us = gl_hfr ? GL_HFR_US : GL_FHD_US;
        }
        else gl_readout_us = fast ? GL_READOUT_US(ch + GL_AF_ROWS, GL_HD_4K60) : GL_READOUT_US(ch, GL_HD_4K30);
    }
    char fps[16], file_fps[16];
    gl_milli(fps, gl_fps_num * 1000 / gl_fps_den);
    gl_milli(file_fps, gl_fps_num * 1000 / gl_fps_den / (gl_hfr ? 4 : 1));
    gl_put("{\"magicString\":\"GyroflowProtobuf\",\"protocolVersion\":1,\"header\":{"
           "\"camera\":{\"cameraBrand\":\"Canon\",\"cameraModel\":\"EOS R6\",\"lensModel\":\"%s\","
           "\"pixelPitchXNm\":6560,\"pixelPitchYNm\":6560,\"sensorPixelWidth\":5472,\"sensorPixelHeight\":3648,"
           "\"imuOrientation\":\"YxZ\",\"additionalData\":\"{\\\"logger\\\":\\\"Magic Lantern gyrolog\\\",\\\"ml\\\":\\\"%s\\\"}\"},"
           "\"clip\":{\"frameWidth\":%d,\"frameHeight\":%d,\"recordFrameRate\":%s,\"sensorFrameRate\":%s,"
           "\"fileFrameRate\":%s,\"imuSampleRate\":%d,",
           lens_info.name, build_version, w, h, fps, fps, file_fps, GL_RATE);
    if (gl_readout_us) gl_put("\"frameReadoutTimeUs\":%d,", gl_readout_us);
    gl_put("\"frameReadoutDirection\":\"TopToBottom\"}},");
    /* frame 1, its sensor crop (the same for the whole clip, so only here) */
    gl_frame = 1; gl_f_t = 0; gl_f_frac = 0;
    gl_put("\"frame\":{\"startTimestampUs\":0,\"endTimestampUs\":%d,\"frameNumber\":1,"
           "\"cropX\":%d,\"cropY\":%d,\"cropWidth\":%d,\"cropHeight\":%d,",
           gl_readout_us ? gl_readout_us : gl_per_us, cx, cy, cw, ch);
    int mm = gl_focal_at(0);
    if (mm > 0) gl_put("\"lens\":[{\"focalLengthMm\":%d}],", mm);
    gl_put("\"imu\":[");
    gl_f_samples = 0;
}

static int gl_exists(const char * path)
{
    uint32_t sz = 0;
    return FIO_GetFileSize(path, &sz) == 0 && sz;
}

/* ------------------------------------------------------------------------
 * folder and names
 * ------------------------------------------------------------------------ */

/* Canon's current DCIM folder on the shooting card, as it is on the card. ML's get_dcim_dir()
 * builds the name from PROP_DCIM_DIR_SUFFIX, which reads "EOSR6" on the R6 while Canon names
 * its folders 100CANON (camera 2026-12-13: a file created there made a stray 100EOSR6
 * folder, because FIO_CreateFile creates missing folders). Only a folder that exists is
 * used: this module never creates one. */
static int gl_find_dir(void)
{
    struct card_info * card = get_shooting_card();
    char dcim[16], want[8];
    snprintf(dcim, sizeof(dcim), "%s:/DCIM/", card->drive_letter);
    snprintf(want, sizeof(want), "%03d", card->folder_number);
    struct fio_file * file = alloc_fio_file();
    if (!file) return 0;
    int found = 0;
    struct fio_dirent * dirent = FIO_FindFirstEx(dcim, file);
    if (!IS_ERROR(dirent))
    {
        do
        {
            struct file_info fi = convert_fio_file_info(file);
            if ((fi.mode & ATTR_DIRECTORY) && strlen(fi.name) == 8 && !strncmp(fi.name, want, 3))
            {
                snprintf(gl_dir, sizeof(gl_dir), "%s%s", dcim, fi.name);
                found = 1;
                break;
            }
        }
        while (FIO_FindNextEx(dirent, file) == 0);
        FIO_FindClose(dirent);
    }
    free(file);
    if (!found) gl_log("no folder %s* in %s: not logged", want, dcim);
    return found;
}

/* the clip Canon has just closed: <prefix><number>.MP4 in the take's folder */
static int gl_clip_base(char * out, int size)
{
    const char * pre = get_file_prefix();
    char p[64];
    for (int tries = 0; tries < 50; tries++)        /* Canon may still be closing it */
    {
        snprintf(p, sizeof(p), "%s.MP4", gl_base);  /* the name expected at the start */
        if (gl_exists(p)) { snprintf(out, size, "%s", gl_base); return 1; }
        int fn = get_shooting_card()->file_number;
        for (int d = 0; d <= 1; d++)
        {
            int n = (fn + d - 1) % 9999 + 1;
            snprintf(p, sizeof(p), "%s/%s%04d.MP4", gl_dir, pre, n);
            if (gl_exists(p))
            {
                snprintf(out, size, "%s/%s%04d", gl_dir, pre, n);
                return 1;
            }
        }
        msleep(200);
    }
    gl_log("clip not found: expected %s, file number now %d", gl_base, get_shooting_card()->file_number);
    return 0;
}

/* ------------------------------------------------------------------------
 * take
 * ------------------------------------------------------------------------ */

/* Canon's REC start / stop, as the core's RECORDING (4 = recording). The task can be busy
 * closing a log when the next clip starts. */
PROP_HANDLER(PROP_SHOOTING_TYPE)
{
    int now = buf[0] == 4;
    if (now == gl_rec) return;
    if (now) { gl_rec_on_us = get_us_clock(); gl_recs++; }
    else gl_rec_off_us = get_us_clock();
    gl_rec = now;                               /* last: the task reads the times after it */
}

/* block: -1, or the set with the last block of the previous take, whose end belongs to this
 * one; the other set is already running */
static void gl_start(int block)
{
    gl_take = gl_recs;
    gl_blocks = gl_rows = gl_write_err = gl_gap_max = 0;
    gl_n_focal = gl_focal_lost = 0;
    gl_t_end = 0;
    gl_t_base = 0;
    gl_text = 0;
    if (block < 0 && RD16(GL_MODE))
    {
        gl_log("IS logger busy (mode %d): not logged", RD16(GL_MODE));
        return;
    }
    if (!gl_find_dir()) goto fail;
    /* the text buffer only costs writes when smaller: halve it until it fits */
    for (gl_text_size = GL_TEXT; !(gl_text = fio_malloc(gl_text_size)) && gl_text_size > GL_TEXT_MIN; )
        gl_text_size /= 2;
    if (!gl_text || !gl_alloc())
    {
        /* once per take: Canon's memory doesn't defragment while it records */
        gl_nomem_take = 1;
        gl_log("no memory (text %d bytes: %s, sample sets: %s)", gl_text_size,
               gl_text ? "ok" : "failed", gl_sets[0].mem && gl_sets[1].mem ? "ok" : "failed");
        NotifyBox(4000, "Gyro data: not enough memory,\nthis clip has none. Restart the camera.");
        goto fail;
    }
    if (gl_text_size < GL_TEXT) gl_log("text buffer %d bytes (memory fragmented)", gl_text_size);
    /* the largest power of 2 that the flush threshold (2/3 of the buffer) reaches */
    for (gl_chunk = 512; gl_chunk * 2 <= gl_text_size * 2 / 3; gl_chunk *= 2) { }
    gl_data = gl_reserved = 0;
    gl_rsv_on = 1;
    gl_rsv_ms_max = 0;
    /* the clip's name: at the REC start Canon's file number is already the new clip's
     * (camera 2026-12-13: 9141 at the start, clip 6L0A9141) */
    int n = get_shooting_card()->file_number;
    snprintf(gl_base, sizeof(gl_base), "%s/%s%04d", gl_dir, get_file_prefix(), n);
    snprintf(gl_path, sizeof(gl_path), "%s.jsonl", gl_base);
    gl_file = FIO_CreateFile(gl_path);
    if (!gl_file)
    {
        gl_log("cannot create %s", gl_path);
        goto fail;
    }
    gl_t0 = gl_rec_on_us + GL_T0_US;
    int late = (int)(get_us_clock() - gl_rec_on_us) / 1000;
    gl_focal_step();
    if (block < 0) gl_arm(0);
    gl_set_rate();
    gl_header();
    gl_active = 1;
    gl_log("start: %s, %d Hz, %d/%d fps, size code %d, focal %d mm, lens %s, %d ms after REC%s",
           gl_path, GL_RATE, gl_fps_num, gl_fps_den, video_mode_size_code, lens_info.focal_len, lens_info.name,
           late, block < 0 ? "" : ", no gap from the last clip");
    if (block >= 0) gl_emit(block);
    return;

fail:
    /* the sample sets stay (kept while ON); only the text buffer goes */
    if (gl_text) fio_free(gl_text);
    gl_text = 0;
    if (block >= 0)
    {
        if (!gl_wait_done()) gl_sets[0].mem = gl_sets[1].mem = 0;   /* as in gl_stop */
        gl_idle();
    }
}

/* a block is done: arm the other set first, then write this one */
static void gl_step(void)
{
    gl_focal_step();
    if (!RD16(GL_DONE)) return;
    int done = gl_cur;
    gl_arm(done ^ 1);
    int gap = (int)(gl_sets[gl_cur].t_arm - gl_sets[done].t_arm) - GL_N * (1000000 / GL_RATE);
    if (gap > gl_gap_max) gl_gap_max = gap;
    gl_emit(done);
}

static void gl_stop(void)
{
    gl_active = 0;
    gl_t_end = (int)(gl_rec_off_us - gl_t0) + gl_per_us;
    int ok = gl_wait_done();                    /* never cut a block: see the file comment */
    int last = gl_cur;
    /* go on with one more block: the next clip can start while this log is closed */
    int more = ok && gl_ui;
    if (more) gl_arm(last ^ 1);
    if (ok) gl_emit(last);
    if (!more) gl_idle();
    gl_frame_close();
    gl_flush();
    FIO_CloseFile(gl_file);
    gl_file = 0;
    /* the reserve past the data: cut before the rename (a rename may copy on the R6) */
    int chop = 1;
    uint32_t size = 0;
    if (gl_reserved && FIO_GetFileSize(gl_path, &size) == 0 && size > gl_data)
    {
        int (*chop_tail)(const char *, uint64_t, uint64_t) = (void *) GL_FIO_CHOP_TAIL;
        chop = chop_tail(gl_path, size, size - gl_data);
    }
    if (!ok)
    {
        /* the IS side may still write into them: never free or reuse them; the next take
         * takes new ones */
        gl_log("IS side not done after the stop: buffers left allocated");
        gl_sets[0].mem = gl_sets[1].mem = 0;
    }
    fio_free(gl_text);
    gl_text = 0;

    char base[48], dst[64];
    const char * where = gl_path;
    if (gl_clip_base(base, sizeof(base)))
    {
        if (strcmp(base, gl_base))
        {
            snprintf(dst, sizeof(dst), "%s.jsonl", base);
            if (FIO_RenameFile(gl_path, dst) == 0) where = dst;
        }
    }
    else
    {
        snprintf(dst, sizeof(dst), "%s/GYRO%04d.jsonl", gl_dir, get_shooting_card()->file_number % 10000);
        if (FIO_RenameFile(gl_path, dst) == 0) where = dst;
    }
    gl_log("stop: %s, %d frames, %d samples (%d s), %d focal changes%s, gap max %d us, write errors %d, "
           "data %d, reserved %d, reserve max %d ms, cut %d",
           where, gl_frame, gl_rows, gl_rows / GL_RATE, gl_n_focal, gl_focal_lost ? " (some dropped)" : "",
           gl_gap_max, gl_write_err, (int) gl_data, (int) gl_reserved, gl_rsv_ms_max, chop);
    if (!more) return;

    /* until that block is over */
    int limit = get_ms_clock() + GL_N * 1500 / GL_RATE;
    while (1)
    {
        if (gl_rec && gl_recs != gl_take) { gl_start(last); return; }
        if (RD16(GL_DONE)) break;
        if (get_ms_clock() > limit)
        {
            gl_sets[0].mem = gl_sets[1].mem = 0;    /* still in use, as above */
            break;
        }
        msleep(5);
    }
    gl_idle();
}

static void gl_task(void * unused)
{
    TASK_LOOP
    {
        if (ml_shutdown_requested) break;
        if (gl_active)
        {
            msleep(5);
            if (gl_rec && gl_recs == gl_take) gl_step();
            else gl_stop();
        }
        else
        {
            /* 10 ms: the REC start is the log's time zero */
            msleep(gl_ui ? 10 : 100);
            if (!gl_rec) gl_nomem_take = 0;
            if (gl_ui && gl_rec && !gl_nomem_take) gl_start(-1);
            else if (!gl_rec) gl_keep_sets();
        }
    }
}

/* ------------------------------------------------------------------------
 * menu
 * ------------------------------------------------------------------------ */

static MENU_UPDATE_FUNC(gl_update)
{
    if (gl_active) MENU_SET_WARNING(MENU_WARN_INFO, "Logging this take: %d s.", gl_rows / GL_RATE);
}

static struct menu_entry gl_menu[] =
{
    {
        .name   = "Gyro data (Gyroflow)",
        .priv   = &gl_ui,
        .max    = 1,
        .update = gl_update,
        .help   = "Saves gyro, accelerometer and zoom next to each clip (.jsonl)",
        .help2  = "for Gyroflow. Turn lens IS, IBIS and digital IS off.",
    },
};

/* ------------------------------------------------------------------------
 * module
 * ------------------------------------------------------------------------ */

static unsigned int gl_init(void)
{
    if (!is_camera("R6", "*"))
    {
        printf("gyrolog: R6 only\n");
        return CBR_RET_ERROR;
    }
    menu_add("Movie", gl_menu, COUNT(gl_menu));
    task_create("gyrolog_task", 0x1c, 0x1000, gl_task, 0);
    return 0;
}

static unsigned int gl_deinit(void)
{
    /* a running block may still write: leave its buffers, just stop the next one */
    if (gl_active) WR16(GL_MODE, 0);
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(gl_init)
    MODULE_DEINIT(gl_deinit)
MODULE_INFO_END()

MODULE_PROPHANDLERS_START()
    MODULE_PROPHANDLER(PROP_SHOOTING_TYPE)
MODULE_PROPHANDLERS_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(gl_ui)
MODULE_CONFIGS_END()
