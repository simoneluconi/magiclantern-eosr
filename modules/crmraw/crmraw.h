/* crmraw: lossy Canon RAW (.CRM) video on the EOS R6 1.9.0. Internal interfaces.
 *
 * crm_mem.c      MMU / DRAM checks before Canon memory is read, Canon's heap, task events, DMA
 * crm_source.c   the RAW source lease, Canon's RAW ring, frame edges, the band copy, frame rate
 * crm_encoder.c  Canon's encoder manager: output pool lease, job submit, completion, release
 * crm_take.c     one take: store leases, record building, card writer, sound, IS, CRM header
 * crmraw.c       menu, record button, file names, logs
 *
 * Port of Lucian Paraian's R6 RAW recorder (GPL). */
#ifndef CRMRAW_H
#define CRMRAW_H

#include <stdint.h>
#include "crmraw_r6_190.h"
#include "crm_mmu.h"
#include "crm_job.h"

#define CRM_COUNT(a) (sizeof(a) / sizeof((a)[0]))
/* Canon calls back with blx: every function handed to it must be a Thumb address (bit 0) */
#define CRM_THUMB(f) (((uintptr_t)(f) & 1u) != 0)
#define CRM_WAIT_MS         15000u      /* longest wait for one of Canon's callbacks */

static inline uint32_t crm_rd(uint32_t a) { return *(volatile uint32_t *)(uintptr_t)a; }
static inline uint32_t crm_rd8(uint32_t a) { return *(volatile uint8_t *)(uintptr_t)a; }
/* uncached read of RAM a (Canon's state that other cores and DMA update) */
static inline uint32_t crm_rd_unc(uint32_t a) { return crm_rd(a + CRM_UNCACHED); }
static inline uint32_t crm_byte_unc(uint32_t a) { return (crm_rd_unc(a & ~3u) >> (8u * (a & 3u))) & 255u; }
static inline uint32_t crm_ms(void) { extern int get_ms_clock(void); return (uint32_t)get_ms_clock(); }

/* ---- crm_mem.c ---- */
/* The live MMU tables (TTBR0/1, ML's copy and its L2 tables): 0 if usable, else why not. */
const char *crm_tables(struct crm_mmu *m);
/* [a, a+n) readable Normal memory (a below 2 GiB) */
int crm_range(const struct crm_mmu *m, uint32_t a, uint32_t n);
/* the same, with fresh tables and a range not crossing the uncached alias boundary */
int crm_normal(uint32_t a, uint32_t n);
/* DRAM channels in self-refresh (bit ch - 1), -1 if unreadable */
int crm_psr(const struct crm_mmu *m);
/* fresh tables, then channels 1 and 2 awake */
int crm_cpu_dram_ok(struct crm_mmu *m);
/* memory where Canon's callbacks may update words with exclusive accesses */
int crm_atomic_ok(uint32_t a, uint32_t n);
/* a callback context: low RAM (TTBR0 area) and crm_atomic_ok */
int crm_private_ok(uint32_t a, uint32_t n);
/* a new block for one, from Canon's malloc heap; 0 if none passes crm_private_ok */
void *crm_ctx_alloc(uint32_t n);
void crm_ctx_free(void *c);
int crm_exclusive_probe(uint32_t *p, uint32_t *attempts);
int crm_sig_ok(const struct crm_sig16 *s);
int crm_words_ok(const uint32_t (*w)[2], uint32_t n);
/* all functions and ROM data of the encoder and source paths */
int crm_rom_ok(void);
/* Canon's DMA copy between bus addresses; both banks awake before it. NOT_STARTED: refused
 * before Canon was called (nothing touched); FAILED: Canon's copy returned an error. */
enum crm_dma_result { CRM_DMA_DONE, CRM_DMA_NOT_STARTED, CRM_DMA_FAILED };
enum crm_dma_result crm_dma_run(uint32_t dlo, uint32_t dhi, uint32_t slo, uint32_t shi, uint32_t n);
static inline int crm_dma(uint32_t dlo, uint32_t dhi, uint32_t slo, uint32_t shi, uint32_t n)
{
    return crm_dma_run(dlo, dhi, slo, shi, n) == CRM_DMA_DONE;
}
void crm_lease_get(uint32_t id, void *cbr, void *ctx);
void crm_lease_put(uint32_t row, void *cbr, void *ctx);
/* Canon's resource tables: wait, revoke and conflict lists, checked mapped and idle */
struct crm_res { struct crm_mmu m; uint32_t wait, revoke, conf; };
int crm_res_tables(struct crm_res *t);
uint32_t crm_res_owned(uint32_t block);
int crm_res_idle(const struct crm_res *t, uint32_t block);
int crm_heap_free(int *free_bytes, int *largest);
/* Canon's heap (AllocateMemory pool, 14.5 MB on R6) a take leaves free for Canon: checked before
 * the take and before every frame (the take stops and saves under it). Lucian's recorder kept
 * 4 MB; with ML's buffers and patch pages this build has 3.5-3.7 MB free in movie LV, where Canon
 * records its own 4K. Measured on the R6 (2026-12-09, crm_heap_min in the log): the first take
 * after power-on takes about 0.9 MB once (lowest 2.77 MB free), later takes almost nothing. */
/* With open gate on, its patch pages leave about 2.23 MB free in movie standby, 672 B under
 * 2 MB + the 128 KiB submit margin: 1 MB is kept then (takes of 10 s to 60 s at 5.5K 3:2 left
 * 2.21 MB free, 2026-12-20), 2 MB otherwise. */
uint32_t crm_heap_reserve(void);
#define CRM_HEAP_RESERVE    crm_heap_reserve()
extern int crm_heap_min;            /* lowest Canon heap free seen since the take started */

/* ---- crm_source.c ---- */
struct crm_geom { uint32_t width, height, column, row; };
#define CRM_SIZES 8u
#define CRM_SIZE_DEFAULT 4u                     /* 4352 x 2448: every frame rate */
#define CRM_SIZE_OPEN_GATE 0u                   /* 5496 x 3656: needs open gate's readout */
extern const struct crm_geom crm_sizes[CRM_SIZES];
extern struct crm_geom crm_take_geom;           /* the take's copy of its size */
extern const struct crm_geom *crm_geom;         /* the take's window */
extern uint32_t crm_ring_n, crm_ring_bytes, crm_ring_h;
#define CRM_SRC_LINE        5496u               /* source line, pixels; 12-bit packed */
#define CRM_SRC_STRIDE      (CRM_SRC_LINE * 3u / 2u)
#define CRM_BAND_BYTES      (CRM_SRC_STRIDE * crm_geom->height)
#define CRM_BAND_SKIP       (crm_geom->column * 3u / 2u)

/* the build area: second source component, behind a 4 KiB guard page at each end */
#define CRM_BUILD_LOW       (CRM_SRC_LOW + CRM_SRC_BLOCK)
#define CRM_BUILD_CPU       (CRM_SRC_CPU + CRM_SRC_BLOCK)
#define CRM_BUILD_OFFSET    4096u
#define CRM_BUILD_BYTES     (CRM_SRC_BLOCK - 2u * CRM_BUILD_OFFSET)

extern uint32_t crm_period_us;      /* measured frame period */
extern int crm_direct;              /* 50p / 59.94p: the encoder reads Canon's buffer */
extern uint32_t crm_edge_ms;        /* the captured frame's edge */
extern struct crm_seg_bus { uint32_t lo, hi; } crm_src_bus;  /* the captured frame's band */
extern uint32_t crm_edge_skip2;     /* edges where the reader was found two buffers on */
extern int crm_src_missed;          /* 50p: a frame was missed, the take ends (saved) */
extern int crm_src_quarantine;
extern int crm_src_restart_now;
extern const char *crm_src_refusal;         /* the last source check that refused */

int crm_src_rom_ok(void);
int crm_src_callbacks_ok(void);     /* lease and timer callbacks are Thumb addresses */
int crm_src_reset(int new_take);
const char *crm_src_grant(void);
const char *crm_src_capture(void);
int crm_src_direct_intact(void);
int crm_src_owned(void);            /* lease held, mapping and guards intact */
int crm_src_held(void);             /* the same, perhaps with Canon waiting for the lease */
int crm_src_wanted(void);           /* held, and Canon waits for it */
int crm_build_guards(void);
int crm_src_return(void);
int crm_src_restart_ok(const char *why, int frames_done);
int crm_probe_rate(void);
int crm_at_expected_edge(uint32_t edge, uint32_t first, uint32_t slot);
void crm_pause(void);               /* short poll pause: 1 ms (finer at 50p / 59.94p) */
/* signals left on a counting semaphore by a callback nobody waited for (a timer that fired after
 * its wait timed out, a job that ended before its wait began): taken before the next wait, so
 * that wait really sleeps (crm_source.c nap, crm_encoder.c 50p jobs) */
void crm_sem_drain(struct semaphore *s);
/* Canon's LV divider above 1 (Standby: Low res., or too dark): the refusal text, *last the
 * menu's short form; 0 when LV runs at the full rate */
const char *crm_lv_slowed(const char **last);
const char *crm_src_environment(uint32_t win[12], uint32_t sizes[5]);
int crm_cpu_bus(uint32_t cpu, uint32_t n, const uint32_t win[12], struct crm_seg_bus *out);
void crm_src_take_start(void);
struct crm_src_stats { uint32_t late_catches, edge_rejects, edge_errors, copy_max_ms, kept, read_retries, restarts, gap_max_ms; };
extern struct crm_src_stats crm_src_stats;

/* ---- crm_encoder.c ---- */
struct crm_ctx                      /* one job's callback context, in Canon's heap */
{
    struct crm_mail mail;
    struct crm_snapshot output;
    uint32_t manager, limits[5], job_cpu, dma_calls, copy_error;
    uint32_t lease_phase, lease_info, pool_phase, pool_node, pool_status[2], trigger_status, pool_gate;
};
struct crm_enc_state;
extern uint32_t crm_enc_jobs;       /* jobs on slot 22 since power-on */
const char *crm_enc_check(const struct crm_geom *g, uint32_t *manager);  /* idle and reusable */
int crm_enc_callbacks_ok(void);     /* lease, hook and job callbacks are Thumb addresses */
struct crm_ctx *crm_ctx_get(void);
/* leases the output pool, posts the job; 0 when submitted, else why not (*clean = 0: Canon may
 * still own the job, restart required) */
const char *crm_enc_submit(struct crm_ctx *c, uint32_t manager, const uint32_t limits[5], uint32_t src_lo, uint32_t src_hi,
                           const struct crm_geom *g, int *clean);
int crm_enc_wait(struct crm_ctx *c, uint32_t state, uint32_t ms);
int crm_enc_release(struct crm_ctx *c);             /* hand the output back, then the pool */
void crm_enc_quarantine(struct crm_ctx *c);
int crm_enc_pool_owned(struct crm_ctx *c);
int crm_enc_heap_ok(uint32_t reserve);
void crm_enc_done_sem(int on);

/* ---- crm_take.c ---- */
void crm_take_task(void *unused);
extern volatile int crm_busy, crm_recording, crm_setup, crm_stop_request;
extern volatile int crm_shutdown;      /* camera power off (crm_deinit): save what is on the card, drop the rest */
extern char crm_last[40];           /* the last take's result, for the menu */
extern uint32_t crm_last_frames, crm_last_take;
extern int crm_sound_on;
void crm_take_progress(uint32_t *seconds, uint32_t *buffered, uint32_t *store_total, int *saving);

/* ---- crmraw.c ---- */
char crm_find_target(char *boot);   /* the other card, without AUTOEXEC.BIN */
/* the take's file names: data and log; 0 if no free number */
uint32_t crm_take_names(char drive, char data[32], char log[32]);
void crm_note(const char *fmt, ...);   /* Debug > Debug logs: ML/LOGS/DEBUG.LOG */
void crm_notice(int ms, const char *fmt, ...);
/* the take's tasks run on stacks of this module (DryOS system memory has no room for them);
 * a start returns what task_create returns (odd: not started) */
enum { CRM_TASK_TAKE, CRM_TASK_WRITER, CRM_TASK_CARD, CRM_TASKS };
uint32_t crm_task_start(int which, const char *name, uint32_t prio, void (*entry)(void *));
int crm_tasks_ended(void);          /* 1 when no task of the last take is left */

/* ---- crm_play.c: Canon's playback lists .CRM ---- */
void crm_play_step(void);           /* installs the hook once, from the seconds clock */
void crm_play_register(char drive, uint32_t number);   /* DCIM/100CANON file number, after a take */
int crm_play_on(void);

#endif
