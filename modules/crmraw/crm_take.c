/* One take, started by the record button: frame rate, leases, then per frame capture, encode,
 * build the record (timecode, CTMD, CRX, sound) in the build area and move it into the store;
 * the writer task copies records back to the 16 MiB staging ring and the card task writes them.
 * At the end the CRM header region is written at the start of the file.
 * Port of Lucian Paraian's R6 RAW recorder (GPL). */
#include <stdarg.h>
#include <dryos.h>
#include <propvalues.h>
#include <lens.h>
#include <timer.h>
#include "crmraw.h"
#include "crm_util.h"
#include "crm_writer.h"
#include "crm_store.h"

/* ---- layout of the leased source component after the band ---- */
#define SIZES_CPU       (CRM_SRC_CPU + 24u * 1048576u)  /* per-frame CRX bytes */
#define SIZES_MAX       1048576u
#define HDR_CPU         (CRM_SRC_CPU + 28u * 1048576u)  /* copy of a record header (writer) */
#define HDR_BUS         (CRM_SRC_LOW + 28u * 1048576u)
#define SND_CPU         (HDR_CPU + 65536u)               /* per-frame sound samples */
#define SND_MAX         ((2u * 1048576u - 65536u) / 4u)
#define TEST_CPU        (CRM_SRC_CPU + 30u * 1048576u)  /* DMA alignment test */
#define TEST_BUS        (CRM_SRC_LOW + 30u * 1048576u)
#define STAGE_BYTES     16777216u                       /* staging ring at the end of the build area */
#define RECORD_HEADER   4096u                           /* before each record's frame region */
#define PIECES_MAX      448u                            /* encoded pieces in one record */
#define STORE_MIN_SEG   16777216u
#define PIECE_BYTES     1048576u                        /* writer copies from the store */
#define BLOCK_BYTES     8388608u                        /* card write size */
#define SELFTEST_BYTES  262144u
#define BOUNCE_BYTES    262144u
#define SND_FRAME_MAX   98304u                          /* bytes of sound in one record (0.512 s) */
#define NO_PROGRESS_MS  60000u                          /* the card stuck: give up */
#define CRM_FRAMES      ((CRM_REGION - (uint32_t)sizeof(crm_head) - 24u) / (CRM_PER_FRAME + CRM_PER_FRAME_SND))
/* the band (under 24 MiB, checked per window in crm_source.c), then sizes, header copy, sound, test */
_Static_assert(CRM_FRAMES <= SIZES_MAX && CRM_FRAMES <= SND_MAX && 30u * 1048576u + 65536u <= CRM_SRC_BLOCK
               && CRM_REGION == STAGE_BYTES, "source component tail layout");
_Static_assert(STAGE_BYTES + STAGE_BYTES <= CRM_BUILD_BYTES, "record area and staging ring in the build area");

#define BUILD_REC_CPU   (CRM_BUILD_CPU + CRM_BUILD_OFFSET)
#define BUILD_REC_BUS   (CRM_BUILD_LOW + CRM_BUILD_OFFSET)
#define STAGE_CPU       (BUILD_REC_CPU + CRM_BUILD_BYTES - STAGE_BYTES)
#define STAGE_BUS       (BUILD_REC_BUS + CRM_BUILD_BYTES - STAGE_BYTES)

struct record_header            /* first bytes of a record in the store */
{
    uint8_t magic[4];
    uint32_t record_bytes, sample_bytes, frame, sound_samples;
};
#define RECORD_MAGIC "CRM1"

volatile int crm_busy, crm_recording, crm_setup, crm_stop_request;
volatile int crm_shutdown;
char crm_last[40] = "not run";
uint32_t crm_last_frames, crm_last_take;
int crm_sound_on = 1;

static uint32_t power_w, power_h;            /* the encoder keeps the first job's size until restart */
static int selftest = -1;                    /* card write straight from the ring works (once per power-on) */
static uint8_t *bounce;

/* per take */
static char target, data_path[32], log_path[32];
static FILE *data_file, *log_file;
static uint32_t round_n, frames_done, first_edge, take_no;
static int heap_low, file_full, writer_started;
static const char *stop_why, *label;
static uint8_t cfg[CRM_CFG_BYTES];

/* ---- store leases ---- */
#define STORE_MAGIC 0x31534352u
struct store_ctx { uint32_t magic, self, phase, info, attempts, expect; };
enum { PH_IDLE, PH_REQUESTED, PH_GRANTED, PH_RETURNING, PH_RETURNED, PH_REFUSED, PH_IN_CALLBACK };
static struct crm_store store;
static struct store_ctx *store_ctx[CRM_STORE_LEASES], *store_spare[CRM_STORE_LEASES];
static uint8_t seg_lease[CRM_STORE_SEGMENTS];
static int store_quarantine, store_wanted;
static uint32_t store_granted, store_returned;

/* one lease: ROM row as expected; each block free (or ours) with nobody waiting; the DMA client
 * on its bank; every other block in its conflict list free with nobody waiting */
static int lease_ok(const struct crm_res *t, const struct crm_lease_def *d, uint32_t owned)
{
    if (!crm_mmu_page_ok(&t->m, d->row & ~4095u, 1) || !crm_mmu_page_ok(&t->m, (d->row + 143u) & ~4095u, 1)
        || crm_rd(d->row) != d->id || crm_rd(d->row + 4) != d->count) return 0;
    for (uint32_t k = 0; k < d->count; k++)
    {
        uint32_t id = d->block[k];
        if (crm_rd(d->row + 16 + 24 * k) != d->lo[k] || crm_rd(d->row + 20 + 24 * k) != d->hi[k] || crm_rd(d->row + 24 + 24 * k) != d->bytes[k]) return 0;
        if (*(const volatile uint16_t *)(uintptr_t)(d->row + 128 + 2 * k) != id || id >= CRM_RES_BLOCKS) return 0;
        if (d->hi[k] < 3 || d->hi[k] > 5 || crm_byte_unc(CRM_MEMIF + (d->hi[k] - 1) * CRM_MEMIF_BANK + CRM_MEMIF_CLIENT) != 1) return 0;
        if (crm_res_owned(id) != owned || !crm_res_idle(t, id)) return 0;
        uint32_t ptr = crm_rd(t->conf + id * 4);
        if (ptr != d->conf[k]) return 0;
        if (ptr == 1) continue;
        if (!crm_mmu_page_ok(&t->m, ptr & ~4095u, 1)) return 0;
        const volatile uint16_t *list = (const volatile uint16_t *)(uintptr_t)ptr;
        uint32_t n = list[0];
        if (!n || n > CRM_RES_BLOCKS || !crm_mmu_page_ok(&t->m, (ptr + 2u * n) & ~4095u, 1)) return 0;
        for (uint32_t j = 1; j <= n; j++)
        {
            uint32_t x = list[j], mine = 0;
            if (x >= CRM_RES_BLOCKS) return 0;
            for (uint32_t m = 0; m < d->count; m++) mine |= x == d->block[m];
            if (!mine && (crm_res_owned(x) || crm_rd(t->wait + x * 4))) return 0;
        }
    }
    return 1;
}
static int lease_state_ok(const struct crm_lease_def *d, uint32_t owned) { struct crm_res t; return crm_res_tables(&t) && lease_ok(&t, d, owned); }

/* granted, every block still allocated */
static int store_held(uint32_t i)
{
    const struct store_ctx *c = i < CRM_STORE_LEASES ? store_ctx[i] : 0;
    if (!c) return 0;
    const struct crm_lease_def *d = &crm_store_defs[i];
    if (__atomic_load_n(&c->phase, __ATOMIC_ACQUIRE) != PH_GRANTED || __atomic_load_n(&c->info, __ATOMIC_RELAXED) != d->row) return 0;
    if (!crm_normal(CRM_RES_OWNED, 32)) return 0;
    for (uint32_t k = 0; k < d->count; k++) if (!crm_res_owned(d->block[k])) return 0;
    return 1;
}
static int store_owned(uint32_t i) { return store_held(i) && lease_state_ok(&crm_store_defs[i], 1); }

static int store_ctx_ok(struct store_ctx *c)
{
    return crm_private_ok((uint32_t)(uintptr_t)c, sizeof(*c)) && c->magic == STORE_MAGIC && c->self == (uint32_t)(uintptr_t)c;
}
static void store_granted_cb(struct store_ctx *c, uint32_t info)
{
    if (!store_ctx_ok(c)) return;
    uint32_t want = PH_REQUESTED;
    if (!__atomic_compare_exchange_n(&c->phase, &want, PH_IN_CALLBACK, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&c->info, info, __ATOMIC_RELAXED);
    want = PH_IN_CALLBACK;
    (void)__atomic_compare_exchange_n(&c->phase, &want, info == c->expect ? PH_GRANTED : PH_REFUSED, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}
static void store_returned_cb(struct store_ctx *c)
{
    if (!store_ctx_ok(c)) return;
    uint32_t want = PH_RETURNING;
    (void)__atomic_compare_exchange_n(&c->phase, &want, PH_RETURNED, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}
static int store_wait(struct store_ctx *c, uint32_t want)
{
    uint32_t start = crm_ms();
    for (;;)
    {
        uint32_t n = __atomic_load_n(&c->phase, __ATOMIC_ACQUIRE);
        if (n == want) return 1;
        if (n == PH_REFUSED || crm_ms() - start >= CRM_WAIT_MS) return 0;
        msleep(10);
    }
}

/* Leases every store resource free now, largest first; a refused check skips it, an
 * unconfirmed grant stops and keeps everything until power-off. */
static const char *store_lease_all(void)
{
    memset(&store, 0, sizeof(store));
    store_granted = 0;
    for (uint32_t i = 0; i < CRM_STORE_LEASES; i++)
    {
        const struct crm_lease_def *d = &crm_store_defs[i];
        /* 26 segments in the table, CRM_STORE_SEGMENTS in the store: a lease whose segments do
         * not fit is not taken (it was held unused, and Canon wanting it stopped the take) */
        if (store.count + d->count > CRM_STORE_SEGMENTS) continue;
        if (!lease_state_ok(d, 0)) continue;
        struct store_ctx *c = store_spare[i];
        store_spare[i] = 0;
        if (c && !crm_private_ok((uint32_t)(uintptr_t)c, sizeof(*c))) c = 0;
        if (!c)
        {
            c = crm_ctx_alloc(sizeof(*c));
            if (!c) return "store context allocation failed";
        }
        memset(c, 0, sizeof(*c));
        c->magic = STORE_MAGIC; c->self = (uint32_t)(uintptr_t)c; c->expect = d->row;
        if (!crm_exclusive_probe(&c->phase, &c->attempts) || !lease_state_ok(d, 0)) { crm_ctx_free(c); continue; }
        store_ctx[i] = c;
        __atomic_store_n(&c->phase, PH_REQUESTED, __ATOMIC_RELEASE);
        crm_lease_get(d->id, (void *)store_granted_cb, c);
        if (!store_wait(c, PH_GRANTED) || !store_owned(i)) { store_quarantine = 1; return "store grant unverified"; }
        store_granted++;
        for (uint32_t k = 0; k < d->count; k++)
        {
            uint32_t before = store.count;
            if (crm_store_add(&store, d->lo[k], d->hi[k], d->bytes[k], STORE_MIN_SEG)) seg_lease[before] = (uint8_t)i;
        }
    }
    return store.count ? 0 : "no store memory leased";
}

/* newest first, once nothing can use them */
static void store_return_all(void)
{
    for (uint32_t i = CRM_STORE_LEASES; i-- > 0;)
    {
        struct store_ctx *c = store_ctx[i];
        if (!c || __atomic_load_n(&c->phase, __ATOMIC_ACQUIRE) != PH_GRANTED) continue;
        if (!store_held(i)) { store_quarantine = 1; continue; }
        __atomic_store_n(&c->phase, PH_RETURNING, __ATOMIC_RELEASE);
        crm_lease_put(crm_store_defs[i].row, (void *)store_returned_cb, c);
        if (store_wait(c, PH_RETURNED)) store_returned++; else store_quarantine = 1;
    }
}

/* every granted lease held with nobody waiting for its memory */
static int store_all_owned(void)
{
    struct crm_res t;
    if (!crm_res_tables(&t)) return 0;
    for (uint32_t i = 0; i < CRM_STORE_LEASES; i++)
        if (store_ctx[i] && (!store_held(i) || !lease_ok(&t, &crm_store_defs[i], 1))) return 0;
    return 1;
}

/* one DMA moves the record built at the start of the build area to store position pos */
static int store_move(uint32_t pos, uint32_t bytes)
{
    uint32_t i = crm_store_seg_of(&store, pos);
    if (i >= store.count) return 0;
    const struct crm_store_seg *g = &store.seg[i];
    uint32_t off = pos - g->base;
    if (off >= g->bytes || bytes > g->bytes - off || bytes > CRM_BUILD_BYTES - STAGE_BYTES || !crm_build_guards() || !store_owned(seg_lease[i])) return 0;
    int ok = crm_dma(g->lo + off, g->hi, BUILD_REC_BUS, 2, bytes);
    return ok && crm_build_guards() && store_held(seg_lease[i]);
}

/* ---- writer: store -> staging ring -> card ---- */
static volatile uint32_t stop_flag, writer_done, writer_error, card_on, card_done, staged_all, card_flush;
static volatile uint32_t capture_busy;          /* 23.98p / 25p: the writer's DMA waits while a frame is captured */
static volatile uint32_t dma_hold, hold_waiting; /* 50p: ... while the encoded frame is copied out */
static struct semaphore *hold_sem;
static uint32_t rw_head, rw_tail, w_frames, published, w_bytes, w_calls, w_ms, pub_frames, pend, pend_pos, pend_bytes, store_peak;
static uint64_t w_file;                         /* bytes written after the CRM header region */

static void hold(uint32_t on)
{
    if (!crm_direct) return;
    __atomic_store_n(&dma_hold, on, __ATOMIC_SEQ_CST);
    if (!on && hold_sem && __atomic_load_n(&hold_waiting, __ATOMIC_SEQ_CST)) give_semaphore(hold_sem);
}
static void wait_window(void)
{
    if (crm_direct)
    {
        while (__atomic_load_n(&dma_hold, __ATOMIC_SEQ_CST) && !__atomic_load_n(&stop_flag, __ATOMIC_ACQUIRE))
        {
            __atomic_store_n(&hold_waiting, 1, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&dma_hold, __ATOMIC_SEQ_CST)) { if (hold_sem) take_semaphore(hold_sem, 10); else msleep(1); }
            __atomic_store_n(&hold_waiting, 0, __ATOMIC_SEQ_CST);
        }
        return;
    }
    while (__atomic_load_n(&capture_busy, __ATOMIC_ACQUIRE) && !__atomic_load_n(&stop_flag, __ATOMIC_ACQUIRE)) msleep(1);
}
static int writer_dma(uint32_t dlo, uint32_t slo, uint32_t shi, uint32_t n, uint32_t lease)
{
    wait_window();
    if (!crm_build_guards() || !store_held(lease)) return 0;
    return crm_dma(dlo, 2, slo, shi, n) && crm_build_guards();
}

/* n bytes from the build area to the card: straight, or through ML's buffer when the self test
 * did not pass. Only one task writes at a time (writer before the card task starts and after
 * it ends, card task in between). */
static int card_write(const uint8_t *src, uint32_t n)
{
    if (selftest == 1) return FIO_WriteFile(data_file, (void *)src, n) == (int)n;
    for (uint32_t w = 0; w < n;)
    {
        uint32_t m = n - w > BOUNCE_BYTES ? BOUNCE_BYTES : n - w;
        memcpy(bounce, src + w, m);
        if (FIO_WriteFile(data_file, bounce, m) != (int)m) return 0;
        w += m;
    }
    return 1;
}

/* n staged bytes from the ring tail (not across the ring end) to the card */
static int ring_write(uint32_t n)
{
    if (!card_write((const uint8_t *)(STAGE_CPU + rw_tail % STAGE_BYTES), n)) return 0;
    __atomic_store_n(&rw_tail, rw_tail + n, __ATOMIC_RELEASE);
    return 1;
}

/* whole blocks, or everything staged (all) */
static int drain(int all)
{
    for (;;)
    {
        uint32_t n = __atomic_load_n(&rw_head, __ATOMIC_ACQUIRE) - rw_tail;
        if (n < BLOCK_BYTES && !(all && n)) return 1;
        if (n > BLOCK_BYTES) n = BLOCK_BYTES;
        uint32_t room = STAGE_BYTES - rw_tail % STAGE_BYTES;
        if (n > room) n = room;
        uint32_t start = crm_ms();
        if (!ring_write(n)) return 0;
        w_file += n;
        __atomic_store_n(&w_ms, w_ms + (crm_ms() - start), __ATOMIC_RELAXED);
        __atomic_store_n(&w_calls, w_calls + 1, __ATOMIC_RELEASE);
    }
}

/* card task: writes whole blocks in order; a part block at the end, or when the writer needs room */
static void card_task(void *unused)
{
    (void)unused;
    while (!__atomic_load_n(&writer_error, __ATOMIC_ACQUIRE))
    {
        int last = (int)__atomic_load_n(&staged_all, __ATOMIC_ACQUIRE), part = (int)__atomic_load_n(&card_flush, __ATOMIC_ACQUIRE);
        uint32_t before = rw_tail;
        if (!drain(last || part)) { __atomic_store_n(&writer_error, 1, __ATOMIC_RELEASE); break; }
        if (part) __atomic_store_n(&card_flush, 0, __ATOMIC_RELEASE);
        if (last) break;
        if (rw_tail == before) msleep(1);
    }
    __atomic_store_n(&card_done, 1, __ATOMIC_RELEASE);
}

/* one store record: header checked, frame region staged, its sizes noted */
static int write_record(uint32_t pos, uint32_t len)
{
    uint32_t i = crm_store_seg_of(&store, pos);
    if (i >= store.count) return 0;
    const struct crm_store_seg *g = &store.seg[i];
    uint32_t off = pos - g->base, lease = seg_lease[i];
    if (off >= g->bytes || len > g->bytes - off || len < RECORD_HEADER || len > STAGE_BYTES) return 0;
    if (!writer_dma(HDR_BUS, g->lo + off, g->hi, RECORD_HEADER, lease)) return 0;
    const struct record_header *h = (const struct record_header *)HDR_CPU;
    uint32_t sample = h->sample_bytes, snd = h->sound_samples, n = len - RECORD_HEADER;
    if (memcmp(h->magic, RECORD_MAGIC, 4) || h->record_bytes != len || h->frame != w_frames || sample > len) return 0;
    if (w_frames >= SIZES_MAX || snd > SND_FRAME_MAX / 4u || crm_region_bytes(sample, snd) != n) return 0;
    if (!card_on) { while (STAGE_BYTES - (rw_head - rw_tail) < n) if (!drain(1)) return 0; }
    for (uint32_t done = 0; done < n;)
    {
        uint32_t at = rw_head % STAGE_BYTES, m = n - done;
        if (m > PIECE_BYTES) m = PIECE_BYTES;
        if (m > STAGE_BYTES - at) m = STAGE_BYTES - at;
        /* room per piece, so the ring stays nearly full and the card task finds whole blocks */
        for (uint32_t waited = 0, since = crm_ms(), tail = rw_tail; card_on; waited = 1)
        {
            uint32_t staged = rw_head - __atomic_load_n(&rw_tail, __ATOMIC_ACQUIRE);
            if (STAGE_BYTES - staged >= m) { if (waited) __atomic_store_n(&card_flush, 0, __ATOMIC_RELEASE); break; }
            if (__atomic_load_n(&writer_error, __ATOMIC_ACQUIRE) || __atomic_load_n(&card_done, __ATOMIC_ACQUIRE)) return 0;
            if (rw_tail != tail) { tail = rw_tail; since = crm_ms(); }
            else if (crm_ms() - since >= NO_PROGRESS_MS) return 0;
            if (staged < BLOCK_BYTES) __atomic_store_n(&card_flush, 1, __ATOMIC_RELEASE);
            msleep(1);
        }
        if (!writer_dma(STAGE_BUS + at, g->lo + off + RECORD_HEADER + done, g->hi, m, lease)) return 0;
        __atomic_store_n(&rw_head, rw_head + m, __ATOMIC_RELEASE);
        done += m;
    }
    ((volatile uint32_t *)SIZES_CPU)[w_frames] = sample;
    ((volatile uint32_t *)SND_CPU)[w_frames] = snd;
    w_frames++;
    return card_on ? 1 : drain(0);
}

/* the only consumer of the store; the header region is written as zeros first, filled in at
 * the end, so a take starts without waiting for it */
static void writer_task(void *unused)
{
    (void)unused;
    memset((void *)STAGE_CPU, 0, CRM_REGION);
    for (uint32_t at = 0; at < CRM_REGION; at += BLOCK_BYTES)
        if (!card_write((const uint8_t *)(STAGE_CPU + at), BLOCK_BYTES))
        {
            __atomic_store_n(&writer_error, 1, __ATOMIC_RELEASE);
            __atomic_store_n(&writer_done, 1, __ATOMIC_RELEASE);
            return;
        }
    card_on = !(crm_task_start(CRM_TASK_CARD, "crmcard", crm_direct ? 0x1a : 0x1f, card_task) & 1u);
    for (;;)
    {
        if (card_on && __atomic_load_n(&writer_error, __ATOMIC_ACQUIRE)) break;
        /* camera power off: a full store takes 15-20 s to drain and crm_deinit waits a few: what
         * is staged goes to the card, the rest of the store is dropped, and finalize writes the
         * header for the frames on the card (without it the whole take was unreadable) */
        if (__atomic_load_n(&crm_shutdown, __ATOMIC_ACQUIRE))
        {
            if (card_on) __atomic_store_n(&staged_all, 1, __ATOMIC_RELEASE);
            else if (!drain(1)) __atomic_store_n(&writer_error, 1, __ATOMIC_RELEASE);
            break;
        }
        uint32_t pos, len;
        if (!crm_store_next(&store, &pos, &len))
        {
            if (__atomic_load_n(&stop_flag, __ATOMIC_ACQUIRE) && !crm_store_next(&store, &pos, &len))
            {
                if (card_on) __atomic_store_n(&staged_all, 1, __ATOMIC_RELEASE);
                else if (!drain(1)) __atomic_store_n(&writer_error, 1, __ATOMIC_RELEASE);
                break;
            }
            msleep(2);
            continue;
        }
        if (!write_record(pos, len)) { __atomic_store_n(&writer_error, 1, __ATOMIC_RELEASE); break; }
        __atomic_store_n(&w_bytes, w_bytes + len, __ATOMIC_RELEASE);
        crm_store_pop(&store);
    }
    /* the data file stays open until the card task ends; if it stops making progress the
     * take ends without closing it (writer_done stays 0) */
    uint32_t since = crm_ms(), calls = w_calls;
    while (card_on && !__atomic_load_n(&card_done, __ATOMIC_ACQUIRE))
    {
        if (w_calls != calls) { calls = w_calls; since = crm_ms(); }
        else if (crm_ms() - since >= NO_PROGRESS_MS) return;
        msleep(10);
    }
    __atomic_store_n(&writer_done, 1, __ATOMIC_RELEASE);
}

/* ---- record building ---- */
static uint8_t ctmd[CRM_CTMD_BYTES];
static struct crm_shot shot;        /* exposure and lens at the start of the take (shot_read) */
static char shot_lens[32];
static char date19[20];
static uint32_t iso, qt_time, date_ok, year, month, day, sec_of_day;

static int leap(uint32_t y) { return y % 4u == 0u && (y % 100u != 0u || y % 400u == 0u); }
static uint32_t days_1904(uint32_t y, uint32_t m, uint32_t d)     /* QuickTime epoch */
{
    static const uint8_t ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    uint32_t days = 0;
    for (uint32_t yy = 1904u; yy < y; yy++) days += leap(yy) ? 366u : 365u;
    for (uint32_t mm = 1u; mm < m; mm++) days += ml[mm - 1u] + (mm == 2u && leap(y) ? 1u : 0u);
    return days + d - 1u;
}

/* ISO (Canon's setting, or the auto value) and the camera clock, once per take */
static void meta_begin(void)
{
    memcpy(ctmd, crm_ctmd, CRM_CTMD_BYTES);
    int v = lens_info.iso ? (int)lens_info.iso : (int)lens_info.iso_auto;
    iso = v >= 50 && v <= 409600 ? (uint32_t)v : 0u;
    /* bit 31 as in Canon's movie files (Resolve reads the ISO that way); BaseISO in the makernote */
    if (iso) { crm_le32(ctmd + CRM_CTMD_EXPO_AT + 8u, CRM_ISO_FLAG | iso); crm_le16(ctmd + CRM_CTMD_BASEISO_AT, (uint32_t)crm_base_iso(iso)); }
    crm_ctmd_shot(ctmd, CRM_CTMD_BYTES, &shot);
    struct tm t;
    memset(&t, 0, sizeof(t));
    LoadCalendarFromRTC(&t);
    date_ok = t.tm_year >= 120 && t.tm_year <= 139 && t.tm_mon >= 0 && t.tm_mon <= 11 && t.tm_mday >= 1 && t.tm_mday <= 31
           && t.tm_hour >= 0 && t.tm_hour <= 23 && t.tm_min >= 0 && t.tm_min <= 59 && t.tm_sec >= 0 && t.tm_sec <= 59;
    qt_time = 0;
    if (date_ok)
    {
        year = (uint32_t)t.tm_year + 1900u; month = (uint32_t)t.tm_mon + 1u; day = (uint32_t)t.tm_mday;
        sec_of_day = (uint32_t)t.tm_hour * 3600u + (uint32_t)t.tm_min * 60u + (uint32_t)t.tm_sec;
        snprintf(date19, sizeof(date19), "%04d:%02d:%02d %02d:%02d:%02d", (int)year, (int)month, (int)day, t.tm_hour, t.tm_min, t.tm_sec);
        qt_time = days_1904(year, month, day) * 86400u + sec_of_day;
        /* QuickTime's dates are UTC, as in Canon's own movies (Exif keeps the local time and its
         * offset): local minus Canon's zone and daylight saving (shot_read ran first) */
        if (shot.tz_known) qt_time -= (uint32_t)((shot.tz_offset + (shot.tz_dst ? 60 : 0)) * 60);
    }
}

/* the frame's CTMD time: take start (whole seconds) plus the frame's time, in hundredths of a
 * second at +9 (the template's 0xFF there read as .255); the day does not roll over */
static void ctmd_time(uint8_t *r)
{
    if (!date_ok) return;
    const uint64_t us = (uint64_t)round_n * crm_period_us;
    const uint32_t whole = (uint32_t)crm_udiv64(us, 1000000u);
    uint32_t s = sec_of_day + whole, cs = (uint32_t)(us - (uint64_t)whole * 1000000u) / 10000u;
    if (s > 86399u) { s = 86399u; cs = 99u; }
    r[2] = (uint8_t)year; r[3] = (uint8_t)(year >> 8); r[4] = (uint8_t)month; r[5] = (uint8_t)day;
    r[6] = (uint8_t)(s / 3600u); r[7] = (uint8_t)(s / 60u % 60u); r[8] = (uint8_t)(s % 60u); r[9] = (uint8_t)cs;
}

/* record size: header, timecode, CTMD, then the CRX pieces back to back */
static int plan(struct crm_ctx *c, uint32_t *bytes, uint32_t *chunks)
{
    struct crm_snapshot *s = &c->output;
    if (!s->header_bytes || s->header_bytes > 16384u || !crm_normal(s->header_cpu, s->header_bytes)) return 0;
    uint32_t off = RECORD_HEADER + CRM_CRX_AT + s->header_bytes, count = 1, total = s->header_bytes;
    for (uint32_t i = 1; i < s->segment_count; i++)
    {
        struct crm_seg seg = s->segments[i];
        for (uint32_t o = 0; o < seg.bytes;)
        {
            struct crm_plan p;
            if (!crm_plan_segment(seg, s->extents, s->extent_count, o, c->limits, &p) || !p.useful || total > s->sample_bytes
                || p.useful > s->sample_bytes - total || count >= PIECES_MAX) return 0;
            off += p.useful; total += p.useful; o += p.useful; count++;
        }
    }
    if (total != s->sample_bytes) return 0;
    *bytes = (off + 511u) & ~511u;
    *chunks = count;
    return 1;
}

/* The CPU writes timecode, CTMD and CRX header; each encoded piece is one DMA, back to back
 * (8-byte aligned, as the copy engine test showed it handles). */
static int fill(struct crm_ctx *c, uint32_t bytes, uint32_t chunks)
{
    struct crm_snapshot *s = &c->output;
    uint8_t *rec = (uint8_t *)BUILD_REC_CPU;
    if (bytes > CRM_BUILD_BYTES - STAGE_BYTES || s->header_bytes % 8u) return 0;
    uint8_t *f = rec + RECORD_HEADER;
    crm_be32(f, round_n); memset(f + 4, 0, 4);
    memcpy(f + 8, ctmd, CRM_CTMD_BYTES); ctmd_time(f + 8 + CRM_CTMD_TIME_AT);
    memset(f + 8 + CRM_CTMD_BYTES, 0, CRM_CRX_AT - 8u - CRM_CTMD_BYTES);
    uint32_t head = RECORD_HEADER + CRM_CRX_AT;
    for (uint32_t i = 0; i < s->header_bytes; i++) rec[head + i] = ((const volatile uint8_t *)(uintptr_t)s->header_cpu)[i];
    /* 50p / 59.94p: lease, guards and mapping once before and once after the pieces (time) */
    const int each = !crm_direct;
    if (!each && (!crm_src_held() || !crm_build_guards())) return 0;
    uint32_t off = head + s->header_bytes, count = 1, total = s->header_bytes;
    for (uint32_t i = 1; i < s->segment_count; i++)
    {
        struct crm_seg seg = s->segments[i];
        for (uint32_t o = 0; o < seg.bytes;)
        {
            struct crm_plan p;
            if (crm_mail_state(&c->mail) != CRM_COMPLETE || !crm_enc_pool_owned(c) || (each && (!crm_src_held() || !crm_build_guards()))
                || !crm_plan_segment(seg, s->extents, s->extent_count, o, c->limits, &p) || !p.useful || count >= chunks) return 0;
            uint32_t src = p.lo + p.prefix, n = p.useful;
            if (off + n > bytes || ((src | (BUILD_REC_BUS + off) | n) & 7u)) return 0;
            c->dma_calls++;
            if (!crm_dma(BUILD_REC_BUS + off, 2, src, p.hi, n)) return 0;
            if ((each && !crm_build_guards()) || crm_mail_state(&c->mail) != CRM_COMPLETE || !crm_enc_pool_owned(c)) return 0;
            count++; off += n; total += p.useful; o += p.useful;
        }
    }
    if (count != chunks || total != s->sample_bytes) return 0;
    if (!each && (!crm_src_held() || !crm_build_guards())) return 0;
    memset(rec + off, 0, bytes - off);
    return 1;
}

static void record_header(uint32_t bytes, uint32_t sample_bytes, uint32_t sound_samples)
{
    struct record_header h;
    memset(&h, 0, sizeof(h));
    memcpy(h.magic, RECORD_MAGIC, 4);
    h.record_bytes = bytes; h.sample_bytes = sample_bytes; h.frame = round_n; h.sound_samples = sound_samples;
    memset((void *)BUILD_REC_CPU, 0, RECORD_HEADER);
    memcpy((void *)BUILD_REC_CPU, &h, sizeof(h));
    asm volatile("dsb sy" ::: "memory");
}

/* the record built in the previous frame into the store, visible to the writer */
static int flush_pending(void)
{
    if (!pend) return 1;
    pend = 0;
    if (!store_move(pend_pos, pend_bytes)) return 0;
    crm_store_publish(&store, pend_pos, pend_bytes);
    __atomic_add_fetch(&published, pend_bytes, __ATOMIC_RELEASE);
    pub_frames++;
    uint32_t used = published - __atomic_load_n(&w_bytes, __ATOMIC_ACQUIRE);
    if (used > store_peak) store_peak = used;
    return 1;
}

/* ---- sound: Canon's movie sound sequence (internal mic or jack, 48 kHz 16-bit stereo) into
 * Canon's 5 s ring; each record takes what Canon wrote since the last one ---- */
static uint32_t snd_block[0x124 / 4];
static uint32_t snd_started, snd_live, snd_w0, snd_r, snd_lead, snd_hdr, snd_samples;
static const char *snd_why;
static volatile uint32_t snd_cb_count[4];
static void snd_cb0(uint32_t c, uint32_t a) { (void)c; (void)a; snd_cb_count[0]++; }     /* Canon's AudioStart, Rec, Stop, Err */
static void snd_cb1(uint32_t c, uint32_t a) { (void)c; (void)a; snd_cb_count[1]++; }
static void snd_cb2(uint32_t c, uint32_t a) { (void)c; (void)a; snd_cb_count[2]++; }
static void snd_cb3(uint32_t c, uint32_t a) { (void)c; (void)a; snd_cb_count[3]++; }

static int snd_rom_ok(void)
{
    for (uint32_t i = 0; i < CRM_COUNT(crm_sig_sound); i++) if (!crm_sig_ok(&crm_sig_sound[i])) return 0;
    return crm_words_ok(crm_rom_words_sound, CRM_COUNT(crm_rom_words_sound));
}
/* audio control's state: 4 ready, 5 recording; -1 if the object differs */
static int snd_state(void)
{
    if (!crm_normal(CRM_SND_CTRL, 4)) return -1;
    uint32_t o = crm_rd(CRM_SND_CTRL);
    if (!crm_normal(o, 8)) return -1;
    uint32_t m = crm_rd(o + 4u);
    if (!crm_normal(m, 0x20)) return -1;
    if (crm_rd(m + 0x10u) != CRM_SND_CTRL_TABLE || crm_rd(m + 0x14u) != 23u || crm_rd(m + 0x18u) != 6u) return -1;
    uint32_t s = crm_rd(m + 0x1Cu);
    return s < 6u ? (int)s : -1;
}
static int snd_aproc_ok(void)
{
    if (!crm_normal(CRM_SND_APROC + 0x24u, 4)) return 0;
    uint32_t p = crm_rd(CRM_SND_APROC + 0x24u);
    if (!crm_normal(p, 0x34)) return 0;
    return crm_rd(p + 8u) && crm_rd(p + 0xCu) == CRM_SND_RING && crm_rd(p + 0x30u) == CRM_SND_RING_BYTES && crm_normal(CRM_SND_RING, CRM_SND_RING_BYTES);
}
static int snd_pos(uint32_t *w)
{
    uint32_t a = ((uint32_t (*)(void))(CRM_F_SND_POS | 1u))();
    if (a < CRM_SND_RING || a - CRM_SND_RING > CRM_SND_RING_BYTES) return 0;
    *w = ((a - CRM_SND_RING) & ~3u) % CRM_SND_RING_BYTES;
    return 1;
}

static void snd_start(void)
{
    snd_started = snd_live = snd_samples = snd_lead = snd_hdr = 0;
    snd_why = "off in the menu";
    if (!crm_sound_on) return;
    snd_why = "ROM differs";
    if (!snd_rom_ok()) return;
    snd_why = "Canon sound not set up";
    if (crm_rd(CRM_SND_API) != 1u || !crm_rd(CRM_SND_API + 0x10u)) return;
    snd_why = "sound memory differs";
    if (!snd_aproc_ok()) return;
    int s = snd_state();
    snd_why = s < 0 ? "sound control differs" : "sound control not ready";
    if (s != 4) return;
    /* Canon's own parameter block (48000 Hz, 16 bit, 2 channels, big-endian) with our callbacks */
    memset(snd_block, 0, sizeof(snd_block));
    snd_block[0x08 / 4] = 2; snd_block[0x30 / 4] = 3; snd_block[0x98 / 4] = 3; snd_block[0xCC / 4] = 3; snd_block[0x100 / 4] = 3;
    snd_block[0x54 / 4] = 48000; snd_block[0x58 / 4] = 16; snd_block[0x5C / 4] = 2; snd_block[0x60 / 4] = 1;
    snd_block[0x6C / 4] = (uint32_t)(uintptr_t)snd_cb_count;
    snd_block[0x70 / 4] = (uint32_t)(uintptr_t)snd_cb0; snd_block[0x74 / 4] = (uint32_t)(uintptr_t)snd_cb1;
    snd_block[0x78 / 4] = (uint32_t)(uintptr_t)snd_cb2; snd_block[0x7C / 4] = (uint32_t)(uintptr_t)snd_cb3;
    snd_why = "SetAudioInit refused";
    if (((uint32_t (*)(uint32_t, uint32_t, uint32_t, uint32_t))(CRM_F_SND_INIT | 1u))(1, 0, 2, 1)) return;
    /* from here on Canon's audio is set up for a movie: every exit below stops it again */
    snd_started = 1;
    snd_why = "SetRecParam refused";
    if (((uint32_t (*)(void *))(CRM_F_SND_PARAM | 1u))(snd_block)) return;
    snd_why = "sound control changed";
    if (snd_state() != 4) return;
    ((uint32_t (*)(uint32_t))(CRM_F_SND_START | 1u))(2);
    snd_why = "record start not taken";
    if (snd_state() != 5) return;
    ((uint32_t (*)(void))(CRM_F_SND_IN | 1u))();
    snd_why = "sound position refused";
    if (!snd_pos(&snd_w0)) return;
    snd_live = 1;
    snd_why = "recorded";
}

static void snd_stop(void)
{
    snd_live = 0;
    if (!snd_started) return;
    snd_started = 0;
    if (snd_state() == 5) ((uint32_t (*)(uint32_t))(CRM_F_SND_STOP | 1u))(3);
    else if (!strcmp(snd_why, "recorded")) snd_why = "stop skipped: not recording";
}

/* first frame: sound starts where Canon's ring was at the frame's edge (192 bytes a ms);
 * what Canon had not written yet is silence */
static void snd_mark(void)
{
    if (!snd_live) return;
    uint32_t w;
    if (!snd_pos(&w)) { snd_live = 0; snd_why = "sound position refused"; return; }
    uint32_t d = crm_ms() - crm_edge_ms;
    if (d > 100u) d = 100u;
    uint32_t back = d * 192u, have = (w + CRM_SND_RING_BYTES - snd_w0) % CRM_SND_RING_BYTES;
    snd_lead = back > have ? back - have : 0u;
    if (back > have) back = have;
    snd_r = (w + CRM_SND_RING_BYTES - back) % CRM_SND_RING_BYTES;
    snd_samples = 0;
}

/* bytes of sound for this record */
static uint32_t snd_plan(void)
{
    snd_hdr = 0;
    if (!snd_live) return 0;
    uint32_t w;
    if (!snd_pos(&w)) { snd_live = 0; snd_why = "sound position refused"; return 0; }
    uint32_t a = (w + CRM_SND_RING_BYTES - snd_r) % CRM_SND_RING_BYTES;
    /* over 4 s behind: the oldest sound was overwritten; only the newest 0.5 s is kept */
    if (a > CRM_SND_RING_BYTES - 2u * SND_FRAME_MAX) { snd_lead = 0; a = SND_FRAME_MAX; snd_r = (w + CRM_SND_RING_BYTES - a) % CRM_SND_RING_BYTES; }
    uint32_t n = snd_lead + a;
    if (n > SND_FRAME_MAX) n = SND_FRAME_MAX;
    snd_hdr = n / 4u;
    return crm_snd_bytes(snd_hdr);
}

static void snd_copy(uint32_t at)
{
    uint32_t n = snd_hdr * 4u;
    if (!n) return;
    uint8_t *d = (uint8_t *)(BUILD_REC_CPU + at);
    uint32_t z = snd_lead < n ? snd_lead : n;
    memset(d, 0, z);
    snd_lead -= z;
    for (uint32_t o = z; o < n;)
    {
        uint32_t m = n - o, room = CRM_SND_RING_BYTES - snd_r;
        if (m > room) m = room;
        memcpy(d + o, (const void *)(uintptr_t)(CRM_SND_RING + snd_r), m);
        o += m; snd_r = (snd_r + m) % CRM_SND_RING_BYTES;
    }
    memset(d + n, 0, crm_snd_bytes(snd_hdr) - n);
    snd_samples += snd_hdr;
}

/* ---- in-body IS: told "recording" as Canon's own movie start does, "stopped" at the end ---- */
static int is_started;
static const char *is_why;
static void is_rec(int on)
{
    if (on)
    {
        is_started = 0;
        is_why = "ROM differs";
        if (!crm_sig_ok(&crm_sig_is) || !crm_words_ok(crm_rom_words_is, CRM_COUNT(crm_rom_words_is))) return;
        is_why = "Canon IS debug flag set";
        if (crm_rd(CRM_IS_DEBUG)) return;
        uint32_t mode = *(const volatile uint8_t *)CRM_IS_MODE, state = ((const volatile uint8_t *)CRM_IS_BLOCK)[1];
        is_why = "IS values out of range";
        if (mode > 2u || state > 7u) return;
        is_why = "state already recording";
        if (state == 5u) return;
        ((int (*)(int))(CRM_F_IS_REC | 1u))(1);
        is_started = 1; is_why = "started";
        return;
    }
    if (!is_started) return;
    is_started = 0;
    if (*(const volatile uint8_t *)CRM_IS_MODE > 2u) { is_why = "started, stop skipped: IS mode out of range"; return; }
    ((int (*)(int))(CRM_F_IS_REC | 1u))(0);
    is_why = "started and stopped";
}

/* ---- frame timing, in the take's log: where a frame's time goes (50p has 20 ms) ----
 * 0 source checks, 1 encoder checks, 2 capture, 3 submit, 4 store copy (50p), 5 encoder wait,
 * 6 intact check, guards, plan, 7 copy to the store, 8 sound, 9 release, 10 the rest (header, heap) */
#define PHASES 11
static uint32_t ph_max[PHASES], ph_last[PHASES], ph_frames;
static uint64_t ph_sum[PHASES];     /* microseconds: 32 bits wrapped after ~72 minutes of one phase */
static uint64_t ph_t;
static void ph_mark(int i)
{
    uint64_t t = get_us_clock();
    uint32_t d = (uint32_t)(t - ph_t);
    ph_t = t;
    ph_last[i] = d; ph_sum[i] += d;
    if (d > ph_max[i]) ph_max[i] = d;
}
/* the average of each phase per frame */
static void ph_avg(uint32_t avg[PHASES])
{
    for (int i = 0; i < PHASES; i++) avg[i] = (uint32_t)crm_udiv64(ph_sum[i], ph_frames ? ph_frames : 1u);
}
/* appends to b (cap bytes, *n used) and never past its end: a long line is cut */
static void log_add(char *b, int *n, int cap, const char *fmt, ...)
{
    if (*n < 0 || *n >= cap - 1) return;
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(b + *n, cap - *n, fmt, ap);
    va_end(ap);
    if (r > 0) *n = *n + r < cap - 1 ? *n + r : cap - 1;
}
static int ph_list(char *b, int cap, const uint32_t *v, uint32_t div)
{
    int n = 0;
    b[0] = 0;
    for (int i = 0; i < PHASES; i++) log_add(b, &n, cap, "%s%d", i ? " " : "", (int)(v[i] / (div ? div : 1)));
    return n;
}

/* ---- one frame ---- */
static int frame(void)
{
    struct crm_ctx *c = 0;
    uint32_t win[12], sizes[5], manager = 0, bytes = 0, chunks = 0;
    int clean = 1, stored = 0;
    const char *reason = 0, *direct_stop = 0;
    label = "Refused";
    memset(ph_last, 0, sizeof(ph_last));
    ph_t = get_us_clock(); ph_frames++;
    __atomic_store_n(&capture_busy, 1, __ATOMIC_RELEASE);
    /* Canon wanting store memory back ends the take before the next capture */
    if (!store_all_owned()) { store_wanted = 1; reason = "store memory wanted"; label = "Memory wanted, saved"; goto done; }
    /* the same for the source lease: ended cleanly, so the lease goes back (issue #14) */
    if (crm_src_wanted()) { store_wanted = 1; reason = "source memory wanted"; label = "Memory wanted, saved"; goto done; }
    reason = crm_src_environment(win, sizes);
    ph_mark(0);
    if (reason) goto done;
    reason = crm_enc_check(crm_geom, &manager);
    ph_mark(1);
    if (reason) { if (!strcmp(reason, "encoder reuse state refused")) label = "Reuse refused"; goto done; }
    uint32_t skip2 = crm_edge_skip2;
    reason = crm_src_capture();
    ph_mark(2);
    if (!reason && !crm_src_owned())
    {
        if (crm_src_wanted()) { store_wanted = 1; reason = "source memory wanted"; label = "Memory wanted, saved"; goto done; }
        reason = "input ownership or bounds changed"; crm_src_quarantine = 1;
    }
    if (crm_src_quarantine) { clean = 0; label = "Restart required"; }
    else if (reason && crm_src_missed) label = "Cadence stopped, saved";
    else if (reason && crm_src_restart_ok(reason, (int)frames_done)) { reason = 0; label = "restarted"; goto done; }
    else if (reason && frames_done && !strcmp(reason, "fresh RAW edge aged before copy")) label = "Late frame, saved";
    if (reason) goto done;
    __atomic_store_n(&capture_busy, 0, __ATOMIC_RELEASE);

    struct crm_seg_bus input = { CRM_SRC_LOW + 32u + CRM_BAND_SKIP, 2 };
    if (crm_direct)
    {
        input = (struct crm_seg_bus){ crm_src_bus.lo + CRM_BAND_SKIP, crm_src_bus.hi };
        if (input.lo & 31u) { reason = "direct source alignment"; goto done; }
    }
    else if (!flush_pending()) { reason = "store copy failed"; label = "Store copy failed"; goto done; }
    if (!round_n) { first_edge = crm_edge_ms; snd_mark(); }
    else if (!crm_direct && (skip2 != crm_edge_skip2 || !crm_at_expected_edge(crm_edge_ms, first_edge, round_n)))
    { reason = "RAW edge outside the expected frame slot"; label = "Cadence stopped, saved"; goto done; }

    c = crm_ctx_get();
    if (!c) { reason = "permanent context allocation failed"; goto done; }
    reason = crm_enc_submit(c, manager, sizes, input.lo, input.hi, crm_geom, &clean);
    ph_mark(3);
    if (reason) { if (!clean) label = "Restart required"; goto done; }
    /* 50p: the previous record goes to the store while the encoder runs */
    if (crm_direct && !flush_pending()) direct_stop = "store copy failed";
    ph_mark(4);
    if (!crm_enc_wait(c, CRM_COMPLETE, CRM_WAIT_MS)) { reason = "no validated whole-job result"; label = "Restart required"; goto done; }
    ph_mark(5);
    hold(1);
    if (crm_direct && !direct_stop && !crm_src_direct_intact()) direct_stop = "frame overwritten during encode";
    /* held, not owned: a Canon request arriving now ends the take at the next frame, cleanly */
    if (!crm_build_guards() || !crm_src_held() || !plan(c, &bytes, &chunks))
    { crm_enc_quarantine(c); reason = "record plan or input bounds refused"; label = "Restart required"; goto done; }
    ph_mark(6);
    if (c->output.config_bytes != CRM_CFG_BYTES)
    { crm_enc_quarantine(c); reason = "CRX configuration is not 64 bytes"; label = "Restart required"; goto done; }
    /* the CRM header region holds CRM_FRAMES frames (over 3.8 h at 25p) */
    if (pub_frames + (pend ? 1u : 0u) >= CRM_FRAMES) file_full = 1;
    uint32_t frame_bytes = bytes;
    bytes += snd_plan();
    uint32_t got = !direct_stop && !file_full && bytes <= STAGE_BYTES && bytes <= CRM_BUILD_BYTES - STAGE_BYTES
                 ? crm_store_room(&store, bytes) : CRM_STORE_NONE;
    if (got != CRM_STORE_NONE)
    {
        if (!fill(c, frame_bytes, chunks) || !crm_build_guards() || !crm_src_held())
        { crm_enc_quarantine(c); reason = "record DMA or input bounds refused"; label = "Restart required"; goto done; }
        ph_mark(7);
        snd_copy(frame_bytes);
        ph_mark(8);
        stored = 1;
    }
    hold(0);
    if (!crm_enc_release(c)) { reason = "encoder output or pool not returned"; label = "Restart required"; goto done; }
    ph_mark(9);
    clean = 1;
    if (!stored && direct_stop && crm_src_restart_ok(direct_stop, (int)frames_done)) { label = "restarted"; goto done; }
    if (!stored)
    {
        if (direct_stop) { reason = direct_stop; label = strcmp(direct_stop, "store copy failed") ? "Late frame, saved" : "Store copy failed"; }
        else if (__atomic_load_n(&writer_error, __ATOMIC_ACQUIRE)) { reason = "card write failed"; label = "Card write failed"; }
        else label = file_full ? "Header full, saved" : frames_done ? "Buffer full, saved" : "Buffer full, no clip";
        goto done;
    }
    record_header(bytes, c->output.sample_bytes, snd_hdr);
    if (!round_n) memcpy(cfg, c->output.config, CRM_CFG_BYTES);
    pend_pos = got; pend_bytes = bytes; pend = 1;   /* stored after the next frame's capture */
    label = "Recording saved";
    if (!crm_enc_heap_ok(CRM_HEAP_RESERVE)) { heap_low = 1; label = "Heap low, stopped"; }
done:
    ph_mark(10);
    hold(0);
    if (reason && !stop_why) stop_why = reason;
    __atomic_store_n(&capture_busy, 0, __ATOMIC_RELEASE);
    if (!clean) crm_src_quarantine = 1;
    return !reason && clean && stored && c && crm_mail_state(&c->mail) == CRM_SAFE_TO_FREE;
}

/* ---- take setup and end ---- */
/* the copy engine must handle 8-byte aligned addresses and lengths (pieces back to back) */
static int dma8_test(void)
{
    volatile uint8_t *s = (volatile uint8_t *)TEST_CPU, *d = (volatile uint8_t *)(TEST_CPU + 32768u);
    static const uint32_t cases[3][3] = { { 32u, 8u, 1000u }, { 40u, 24u, 2008u }, { 64u, 520u, 1096u } };
    for (uint32_t i = 0; i < 4096u; i++) s[i] = (uint8_t)(i * 37u + 11u);
    for (uint32_t k = 0; k < 3u; k++)
    {
        for (uint32_t i = 0; i < 4096u; i++) d[i] = 0xEE;
        if (!crm_dma(TEST_BUS + 32768u + cases[k][1], 2, TEST_BUS + cases[k][0], 2, cases[k][2])) return 0;
        for (uint32_t i = 0; i < 4096u; i++)
        {
            uint8_t want = i >= cases[k][1] && i < cases[k][1] + cases[k][2] ? s[cases[k][0] + i - cases[k][1]] : 0xEE;
            if (d[i] != want) return 0;
        }
    }
    return 1;
}

/* once per power-on: 256 KiB written straight from the ring must read back exactly */
static int self_test(void)
{
    uint32_t *p = (uint32_t *)BUILD_REC_CPU, size = 0;
    for (uint32_t i = 0; i < SELFTEST_BYTES / 4u; i++) p[i] = 0x5A000000u ^ (i * 2654435761u);
    char path[] = "A:/CRMTEST.TMP";
    path[0] = target;
    if (!FIO_GetFileSize(path, &size)) return 0;    /* not ours: left alone */
    FILE *f = FIO_CreateFile(path);
    if (!f) return 0;
    int ok = FIO_WriteFile(f, p, SELFTEST_BYTES) == (int)SELFTEST_BYTES;
    FIO_CloseFile(f);
    uint32_t *back = fio_malloc(4096);
    if (ok && !FIO_GetFileSize(path, &size) && size == SELFTEST_BYTES && back && (f = FIO_OpenFile(path, O_RDONLY)))
    {
        for (uint32_t at = 0; ok && at < SELFTEST_BYTES; at += 4096u)
        {
            if (FIO_ReadFile(f, back, 4096) != 4096) { ok = 0; break; }
            for (uint32_t i = 0; i < 1024u; i++) if (back[i] != (0x5A000000u ^ ((at / 4u + i) * 2654435761u))) { ok = 0; break; }
        }
        FIO_CloseFile(f);
    }
    else ok = 0;
    if (back) fio_free(back);
    FIO_RemoveFile(path);
    return ok;
}

static uint32_t run_start;

/* exposure and lens at the start of the take, for the header and the CTMD */
static void shot_read(void)
{
    memset(&shot, 0, sizeof(shot));
    const int tv = lens_info.raw_shutter, av = lens_info.raw_aperture;
    /* the time as Canon shows it (ML's table): 1/x from raw 70, else tenths of a second */
    if (tv >= 70 && tv - 15 < SHUTTER_ARRAY_LEN && values_shutter[tv - 15]) { shot.exp_num = 1; shot.exp_den = values_shutter[tv - 15]; }
    else if (tv >= 15 && tv < 70 && values_shutter[tv - 15]) { shot.exp_num = values_shutter[tv - 15]; shot.exp_den = 10; }
    shot.tv8 = tv - 56;
    if (av > 8 && lens_info.aperture) { shot.av8 = av - 8; shot.fnumber10 = lens_info.aperture; }
    const int open = lens_info.raw_aperture_min, close = lens_info.raw_aperture_max;
    if (open > 8 && close >= open)
    {
        shot.av_open8 = (uint32_t)(open - 8); shot.av_close8 = (uint32_t)(close - 8);
        shot.fopen10 = values_aperture[raw2index_aperture(open)];
    }
    shot.focal = lens_info.focal_len;
    shot.focal_min = lens_info.lens_focal_min; shot.focal_max = lens_info.lens_focal_max;
    shot.lens_type = lens_info.lens_id;
    snprintf(shot_lens, sizeof(shot_lens), "%s", lens_info.name);
    shot.lens = shot_lens[0] ? shot_lens : 0;
    struct time_zone tz;
    shot.tz_known = get_time_zone(&tz);
    shot.tz_offset = tz.offset_min; shot.tz_dst = tz.dst; shot.tz_zone = tz.zone;
}

static const char *start(void)
{
    uint32_t win[12], sizes[5];
    struct crm_seg_bus ring;
    shot_read();
    if (store_quarantine) return "store memory of an earlier take not returned";
    if (!crm_src_rom_ok()) return "native ROM entry signatures changed";
    if (!crm_src_reset(1)) return "RAW is stuck, restart the camera";
    crm_src_take_start();
    crm_enc_done_sem(crm_direct);
    if (crm_direct && !hold_sem) { struct semaphore *s = create_named_semaphore("crmhold", 0); if (s && !((uint32_t)(uintptr_t)s & 1u)) hold_sem = s; }
    const char *reason = crm_src_grant();
    if (reason) return reason;
    reason = crm_src_environment(win, sizes);
    if (reason) return reason;
    if (!crm_cpu_bus(BUILD_REC_CPU, CRM_BUILD_BYTES, win, &ring) || ring.lo != BUILD_REC_BUS || ring.hi != 2 || !crm_build_guards())
        return "record ring mapping refused";
    if (!dma8_test()) return "copy engine alignment test failed";
    take_no = crm_take_names(target, data_path, log_path);
    if (!take_no) return "no free take number";
    data_file = FIO_CreateFile(data_path);
    if (!data_file) return "data file create failed";
    log_file = FIO_CreateFile(log_path);
    if (!log_file) return "log file create failed";
    meta_begin();
    crm_note("take %d start: %s %dx%d period %d us", (int)take_no, data_path, (int)crm_geom->width, (int)crm_geom->height, (int)crm_period_us);
    reason = store_lease_all();
    if (reason) return reason;
    if (selftest < 0) selftest = self_test();
    if (selftest != 1 && !bounce)
    {
        int free_bytes, largest;
        if (!crm_heap_free(&free_bytes, &largest) || (uint32_t)free_bytes < CRM_HEAP_RESERVE + BOUNCE_BYTES) return "heap too low for the write buffer";
        bounce = fio_malloc(BOUNCE_BYTES);
        if (!bounce) return "write buffer allocation failed";
    }
    if (crm_task_start(CRM_TASK_WRITER, "crmwrite", crm_direct ? 0x1a : 0x1f, writer_task) & 1u) return "writer task failed";
    writer_started = 1;
    return 0;
}

/* stop: the writer drains the store; no time limit while the card makes progress */
static void end_writer(void)
{
    __atomic_store_n(&stop_flag, 1, __ATOMIC_RELEASE);
    if (!writer_started) return;
    uint32_t since = crm_ms(), calls = w_calls;
    while (!__atomic_load_n(&writer_done, __ATOMIC_ACQUIRE))
    {
        if (w_calls != calls) { calls = w_calls; since = crm_ms(); }
        else if (crm_ms() - since >= NO_PROGRESS_MS) { crm_src_quarantine = 1; store_quarantine = 1; return; }
        msleep(10);
    }
}

/* fill in the header region (needs the source component: before returning it). Also after a
 * quarantine (a capture or encoder error): the frames on the card are good and the guards and
 * ownership checks below still decide whether the size tables and the stage can be used;
 * without the header the whole take was unreadable */
static uint32_t crm_frames_written;
static void finalize(void)
{
    crm_frames_written = 0;
    if (!data_file || !w_frames || !__atomic_load_n(&writer_done, __ATOMIC_ACQUIRE)) return;
    /* held is enough: Canon waiting for the lease (Play pressed during the write) waits until
     * end_leases, after this */
    if (!crm_build_guards() || !crm_src_held()) return;
    /* frames whose whole region reached the card (after a write error the last ones may not) */
    const volatile uint32_t *sz = (const volatile uint32_t *)SIZES_CPU, *snd = (const volatile uint32_t *)SND_CPU;
    uint64_t done = 0;
    uint32_t n = 0;
    while (n < w_frames && done + crm_region_bytes(sz[n], snd[n]) <= w_file) { done += crm_region_bytes(sz[n], snd[n]); n++; }
    if (!n) return;
    struct card_info *card = get_card(target == 'B' ? CARD_B : CARD_A);
    uint32_t cluster = card && card->cluster_size > 0 ? (uint32_t)card->cluster_size : 0u;
    struct crm_movie mv = { crm_geom->width, crm_geom->height, cfg, { 0, 0, 0 }, qt_time, iso, date_ok ? date19 : 0, cluster, &shot };
    if (!crm_rate_for_period(crm_period_us, &mv.rate)) return;
    if (!crm_header((uint8_t *)STAGE_CPU, n, (const uint32_t *)SIZES_CPU, (const uint32_t *)SND_CPU, &mv, (uint64_t)CRM_REGION + w_file)) return;
    if (FIO_SeekSkipFile(data_file, 0, SEEK_SET) != 0) return;
    for (uint32_t at = 0; at < CRM_REGION; at += BLOCK_BYTES)
        if (!card_write((const uint8_t *)(STAGE_CPU + at), BLOCK_BYTES)) return;
    crm_frames_written = n;
}

static void end_leases(void)
{
    if (!writer_started || __atomic_load_n(&writer_done, __ATOMIC_ACQUIRE)) store_return_all();
    if (!crm_src_quarantine && !crm_src_return()) crm_src_quarantine = 1;
}

/* the take log, close, then the sizes on the card */
static int finish(const char *failed)
{
    char text[1536];
    uint32_t size = 0, rec_ms = crm_ms() - run_start;
    uint64_t file_bytes = w_file + CRM_REGION;
    int data_ok = 0, text_ok = 0;
    int n = snprintf(text, sizeof(text),
        "take=%d\nfile=%s\nwidth=%d\nheight=%d\nperiod_us=%d\nframes=%d\nframes_stored=%d\nframes_written=%d\nframes_in_crm=%d\n"
        "file_kib=%d\nrec_ms=%d\nwriter_ms=%d\nwriter_calls=%d\nwriter_error=%d\nstore_mib=%d\nstore_peak_mib=%d\nstore_leases=%d\n"
        "store_wanted=%d\nstore_returned=%d\nstore_quarantine=%d\nsource_quarantine=%d\nlate_catches=%d\nedge_rejects=%d\n"
        "read_retries=%d\nkept_changed=%d\ncopy_max_ms=%d\ngap_max_ms=%d\nrestarts=%d\nencoder_jobs=%d\niso=%d\nclock=%s\nsound=%s\nsound_samples=%d\n"
        "is=%s\nstart_refused=%s\nstop_reason=%s\nsource_refusal=%s\nresult=%s\n",
        (int)take_no, data_path, (int)crm_geom->width, (int)crm_geom->height, (int)crm_period_us, (int)frames_done, (int)pub_frames,
        (int)w_frames, (int)crm_frames_written, (int)(file_bytes >> 10), (int)rec_ms, (int)w_ms, (int)w_calls, (int)writer_error,
        (int)(store.total >> 20), (int)(store_peak >> 20), (int)store_granted, store_wanted, (int)store_returned, store_quarantine,
        crm_src_quarantine, (int)crm_src_stats.late_catches, (int)crm_src_stats.edge_rejects, (int)crm_src_stats.read_retries,
        (int)crm_src_stats.kept, (int)crm_src_stats.copy_max_ms, (int)crm_src_stats.gap_max_ms, (int)crm_src_stats.restarts, (int)crm_enc_jobs, (int)iso,
        date_ok ? date19 : "none", snd_why ? snd_why : "none", (int)snd_samples, is_why ? is_why : "none",
        failed ? failed : "none", stop_why ? stop_why : "none", crm_src_refusal ? crm_src_refusal : "none", label ? label : "none");
    if (n < 0) n = 0;
    if (n >= (int)sizeof(text)) n = (int)sizeof(text) - 1;
    /* frame phases in microseconds: source, encoder checks, capture, submit, store copy, encoder wait, rest */
    char list[3][PHASES * 11 + 1];
    uint32_t avg[PHASES];
    ph_avg(avg);
    ph_list(list[0], sizeof(list[0]), ph_max, 1);
    ph_list(list[1], sizeof(list[1]), avg, 1);
    ph_list(list[2], sizeof(list[2]), ph_last, 1);
    log_add(text, &n, sizeof(text), "phase_max_us=%s\nphase_avg_us=%s\nphase_last_us=%s\ncard_write=%s\n",
            list[0], list[1], list[2], selftest == 1 ? "direct" : "through ML's buffer");
    /* what the header says about the exposure, the lens and the time zone */
    log_add(text, &n, sizeof(text), "shot=%d/%d s f/%d.%d tv8=%d av8=%d av8_range=%d-%d %dmm (%d-%d) lens_id=0x%x lens=%s\n"
            "time_zone=%s offset_min=%d dst=%d zone=%d\n",
            (int)shot.exp_num, (int)shot.exp_den, (int)shot.fnumber10 / 10, (int)shot.fnumber10 % 10, (int)shot.tv8, (int)shot.av8,
            (int)shot.av_open8, (int)shot.av_close8, (int)shot.focal, (int)shot.focal_min, (int)shot.focal_max, (int)shot.lens_type,
            shot.lens ? shot.lens : "none", shot.tz_known ? "canon" : "unknown", shot.tz_offset, shot.tz_dst, shot.tz_zone);
    int text_fits = n > 0;
    if (log_file)
    {
        text_ok = text_fits && FIO_WriteFile(log_file, text, n) == n;
        FIO_CloseFile(log_file);
        log_file = 0;
        text_ok = text_ok && !FIO_GetFileSize(log_path, &size) && size == (uint32_t)n;
    }
    /* the data file is closed only once the writer has stopped */
    if (data_file && (__atomic_load_n(&writer_done, __ATOMIC_ACQUIRE) || !writer_started))
    {
        FIO_CloseFile(data_file);
        data_file = 0;
        /* FIO_GetFileSize gives the low 32 bits */
        data_ok = !FIO_GetFileSize(data_path, &size) && size == (uint32_t)file_bytes && w_frames == pub_frames && crm_frames_written == w_frames;
        /* no frame in it: not a movie; the take log stays */
        if (!w_frames && !FIO_RemoveFile(data_path)) data_ok = 1;
        /* a closed movie in DCIM: Canon's playback lists it (crm_play.c) */
        else if (crm_frames_written) crm_play_register(target, take_no);   /* only with its header written */
    }
    crm_note("take %d end: %s, %d frames, %s; Canon heap free at least %d", (int)take_no, label ? label : "", (int)w_frames,
             stop_why ? stop_why : "stopped", crm_heap_min);
    return data_ok && text_ok;
}

static void take_reset(void)
{
    round_n = frames_done = first_edge = take_no = 0;
    heap_low = file_full = writer_started = 0;
    memset(ph_max, 0, sizeof(ph_max)); memset(ph_sum, 0, sizeof(ph_sum)); memset(ph_last, 0, sizeof(ph_last)); ph_frames = 0;
    stop_why = label = 0;
    stop_flag = writer_done = writer_error = card_on = card_done = staged_all = card_flush = capture_busy = dma_hold = hold_waiting = 0;
    rw_head = rw_tail = w_frames = published = w_bytes = w_calls = w_ms = pub_frames = pend = pend_pos = pend_bytes = store_peak = 0;
    w_file = 0; crm_frames_written = 0;
    store_wanted = 0; store_returned = 0;
    /* contexts of store leases returned normally serve the same resource again */
    for (uint32_t i = 0; i < CRM_STORE_LEASES; i++)
        if (store_ctx[i] && __atomic_load_n(&store_ctx[i]->phase, __ATOMIC_ACQUIRE) == PH_RETURNED) store_spare[i] = store_ctx[i];
    memset(store_ctx, 0, sizeof(store_ctx));
    memset(seg_lease, 0, sizeof(seg_lease));
    /* a data file left open by a card that stopped (writer_done never set): closed now, its
     * handle was lost before. Safe: start_take checked that every task of that take ended */
    if (data_file) FIO_CloseFile(data_file);
    if (log_file) FIO_CloseFile(log_file);
    data_file = log_file = 0;
    snd_why = is_why = 0;
    snd_samples = 0;    /* the log of a take refused before snd_start showed the last take's */
}

static void refuse(const char *last, const char *msg)
{
    snprintf(crm_last, sizeof(crm_last), "%s", last);
    crm_last_take = 0;      /* no frame count from an earlier take next to it */
    crm_notice(5000, "%s", msg);
    crm_note("refused: %s", msg);
}

/* the take, from the record press to the end message */
void crm_take_task(void *unused)
{
    (void)unused;
    take_reset();
    crm_setup = 1;
    int heap_free = 0;
    {
        int heap_largest = 0;
        struct dryos_sysmem_info sys;
        crm_heap_min = 0x7FFFFFFF;
        crm_heap_free(&heap_free, &heap_largest);
        sysmem_get_info(&sys);
        crm_note("memory: Canon heap free %d largest %d, system memory free %d largest %d, tasks %d",
                 heap_free, heap_largest, (int)sys.free, (int)sys.free_block_max, task_count());
    }
    char boot = 0;
    const char *slow_last = 0, *slow;
    target = crm_find_target(&boot);
    if (!target) refuse("No card", "RAW needs a card without AUTOEXEC.BIN\nin the other slot");
    else if (power_w && (power_w != crm_geom->width || power_h != crm_geom->height)) refuse("Restart for new size", "Restart the camera\nto record at this frame size");
    /* the encoder's own check wants the reserve + 128 KiB (crm_encoder.c recheck); the open gate's
     * pages stay reserved until power-off, so after open gate use in the same power-on it can
     * fall short (R6 2026-12-15: 2.13 MB free): say so before the take starts */
    else if (heap_free < (int)(CRM_HEAP_RESERVE + 131072u))
        refuse("Memory low, restart", "RAW: not enough free memory.\nRestart the camera (open gate\nkeeps memory until power-off)");
    else if ((slow = crm_lv_slowed(&slow_last))) refuse(slow_last, slow);
    /* 59.94p leaves no room for Canon's Movie Servo AF (AF and face tasks about a fifth of the
     * CPU): takes stopped after 2-3 s with it, ran until the buffer was full without (R6 2026-12-09) */
    else if (crm_rd(CRM_RATE_COLUMN) == 0u && continuous_af_movie) refuse("Servo AF ON", "59.94p: set Movie Servo AF\nto Disable");
    else if (!crm_rom_ok()) refuse("Firmware differs", "RAW refused: Canon code differs\nfrom R6 1.9.0");
    else if (!crm_src_callbacks_ok() || !crm_enc_callbacks_ok() || !CRM_THUMB(store_granted_cb) || !CRM_THUMB(store_returned_cb)
             || !CRM_THUMB(snd_cb0) || !CRM_THUMB(snd_cb1) || !CRM_THUMB(snd_cb2) || !CRM_THUMB(snd_cb3))
        refuse("Build error", "RAW refused: callbacks\nare not Thumb code");
    else if (!crm_probe_rate())
    {
        /* REC pressed again during the probe ends it: a cancel, not a rate problem */
        if (__atomic_load_n(&crm_stop_request, __ATOMIC_ACQUIRE)) refuse("RAW cancelled", "RAW cancelled");
        else if (shooting_type == 4) refuse("Canon recording on", "RAW refused: Canon started its own recording");
        /* the light changed during the probe */
        else if ((slow = crm_lv_slowed(&slow_last))) refuse(slow_last, slow);
        else refuse("Frame rate", "RAW: use 23.98p, 25p, 50p or 59.94p");
    }
    else if (__atomic_load_n(&crm_stop_request, __ATOMIC_ACQUIRE)) refuse("RAW cancelled", "RAW cancelled");
    else
    {
        is_rec(1);
        run_start = crm_ms();
        const char *failed = start();
        int cancelled = 0;
        if (failed) is_rec(0);
        else
        {
            snd_start();
            cancelled = __atomic_load_n(&crm_stop_request, __ATOMIC_ACQUIRE);
            __atomic_store_n(&crm_recording, 1, __ATOMIC_RELEASE);
            /* ML's RECORDING, as in mlv_lite: red frame, tally light, REC label */
            set_recording_custom(CUSTOM_RECORDING_RAW);
            crm_setup = 0;
            for (round_n = 0; !__atomic_load_n(&crm_stop_request, __ATOMIC_ACQUIRE); round_n++)
            {
                if (!frame())
                {
                    if (crm_src_restart_now) { crm_src_restart_now = 0; round_n--; continue; }
                    break;
                }
                frames_done++;
                if (__atomic_load_n(&writer_error, __ATOMIC_ACQUIRE) || heap_low || file_full) break;
            }
            __atomic_store_n(&crm_recording, 0, __ATOMIC_RELEASE);
            set_recording_custom(CUSTOM_RECORDING_NOT_RECORDING);
            is_rec(0);
            snd_stop();
            if (!flush_pending()) label = "Store copy failed";
        }
        end_writer();
        if (__atomic_load_n(&crm_shutdown, __ATOMIC_ACQUIRE) && !stop_why) stop_why = "camera power off: the buffer not yet on the card dropped";
        finalize();
        end_leases();
        int files_ok = finish(failed);
        const char *result = failed ? "RAW refused" : crm_src_quarantine || store_quarantine ? "Restart required"
                           : cancelled && !frames_done ? "RAW cancelled" : writer_error ? "Card write failed"
                           : !files_ok ? "File check failed" : frames_done && label && !strcmp(label, "Recording saved") ? "RAW saved"
                           : label ? label : "Stopped";
        snprintf(crm_last, sizeof(crm_last), "%s", result);
        crm_last_frames = w_frames; crm_last_take = take_no;
        if (failed) crm_notice(5000, "RAW refused: %s", failed);
        else if (crm_sound_on && !snd_samples && w_frames)
            crm_notice(5000, "%s\n%s: %d frames\nNo sound", result, data_path + 3, (int)w_frames);
        else crm_notice(5000, "%s\n%s: %d frames", result, data_path + 3, (int)w_frames);
        if (crm_enc_jobs && !power_w) { power_w = crm_geom->width; power_h = crm_geom->height; }
    }
    crm_setup = 0;
    __atomic_store_n(&crm_busy, 0, __ATOMIC_RELEASE);
}

/* recording indicator, once a second (crmraw.c) */
void crm_take_progress(uint32_t *seconds, uint32_t *buffered, uint32_t *store_total, int *saving)
{
    *seconds = (crm_ms() - run_start) / 1000u;
    *buffered = __atomic_load_n(&published, __ATOMIC_ACQUIRE) - __atomic_load_n(&w_bytes, __ATOMIC_ACQUIRE);
    *store_total = store.total;
    *saving = (int)__atomic_load_n(&stop_flag, __ATOMIC_ACQUIRE);
}
