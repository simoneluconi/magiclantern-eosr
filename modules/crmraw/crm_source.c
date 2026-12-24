/* The RAW source: Canon's movie RAW ring (three 5496 x 2904 12-bit buffers on bank 4, written in
 * turn by the sensor) and the lease 0x31 the recorder takes for the frame band and the build
 * area. Every read of Canon's ring state is checked twice: a frame is used only while its
 * buffer is complete and the sensor writes another one.
 *
 * 23.98p / 25p: at each new frame edge the window's rows are copied (Canon's DMA) to the band
 * staging area; the encoder reads the copy. 50p / 59.94p: no copy, the encoder reads Canon's
 * buffer, which is checked again after the encode.
 * Port of Lucian Paraian's R6 RAW recorder (GPL). */
#include <dryos.h>
#include <propvalues.h>
#include <timer.h>
#include "crmraw.h"
#include "crm_util.h"

/* Windows of the RAW frame, largest first, in the menu's order (crmraw.c). Rows are for the 4K
 * readout (5496 x 2904); with open gate's 5496 x 3660 readout the take centres them again
 * (crm_src_capture). Whether the encoder's output buffers can hold a window is checked at run
 * time against Canon's own buffer sizes (crm_enc_check), not here. */
#define CRM_GEOM(w, h, x, y) { w, h, x, y }
#define CRM_GEOM_OK(w, h, x, y) \
    _Static_assert(((w) | (h) | (x) | (y)) % 2u == 0 && (w) + (x) <= CRM_SRC_LINE && \
                   (h) + (y) <= CRM_OG_RAW_HEIGHT && ((x) * 3u / 2u) % 32u == 0 && (y) * CRM_SRC_STRIDE % 32u == 0 && \
                   (h) * CRM_SRC_STRIDE % 32u == 0 && (h) * CRM_SRC_STRIDE + 64u <= CRM_SRC_BLOCK, "window " #w "x" #h)
CRM_GEOM_OK(5496u, 3656u, 0u, 0u);     /* open gate: 3660 rows, used in multiples of 8 */
CRM_GEOM_OK(5496u, 2904u, 0u, 0u);
CRM_GEOM_OK(5496u, 1920u, 0u, 488u);
CRM_GEOM_OK(5120u, 2144u, 192u, 376u);
CRM_GEOM_OK(4352u, 2448u, 576u, 224u);
CRM_GEOM_OK(4096u, 2304u, 704u, 296u);
CRM_GEOM_OK(4096u, 2160u, 704u, 368u);
CRM_GEOM_OK(3840u, 2160u, 832u, 368u);
const struct crm_geom crm_sizes[CRM_SIZES] = {
    CRM_GEOM(5496u, 3656u, 0u, 0u), CRM_GEOM(5496u, 2904u, 0u, 0u), CRM_GEOM(5496u, 1920u, 0u, 488u),
    CRM_GEOM(5120u, 2144u, 192u, 376u), CRM_GEOM(4352u, 2448u, 576u, 224u), CRM_GEOM(4096u, 2304u, 704u, 296u),
    CRM_GEOM(4096u, 2160u, 704u, 368u), CRM_GEOM(3840u, 2160u, 832u, 368u),
};
struct crm_geom crm_take_geom;          /* the take's window: a copy, its row centred per readout */
const struct crm_geom *crm_geom = &crm_sizes[CRM_SIZE_DEFAULT];

/* navigator root layout (RAW type CRM_NAV_RAW_TYPE) */
#define NAV_ALLOCS          0x1460u
#define NAV_FREES           0x1464u
#define NAV_DESC            (0xED0u + CRM_NAV_RAW_TYPE * 16u)   /* slot, offset, bytes, count */
#define NAV_INDEX_RD        (0x1ACu + 2u * CRM_NAV_RAW_TYPE)
#define NAV_INDEX_WR        (0x1ADu + 2u * CRM_NAV_RAW_TYPE)
#define NAV_SLOT_RAW        5u
#define NAV_MAP             2u
#define NAV_LAYOUT          7u

/* ---- Canon's ring state ---- */
struct src_state            /* 33 words, compared word by word */
{
    uint32_t root, map, layout, slot, offset, bytes, count, base_lo, base_hi;
    uint32_t rd, wr, allocs, frees, format, width, height, current_lo, current_hi;
    uint32_t raw_index, raw_callback, raw_pending, active, copy_checks, driver_ready, driver_base;
    uint32_t driver_mutex, driver_done, driver_lock, source_limit, psr, movie_select, shooting_type, arbiter_ok;
};
_Static_assert(sizeof(struct src_state) == 33u * 4u, "33 words");
#define W_RD 9u
/* words that identify the frame's buffer: they must not change around a copy (the writer index
 * and address may: the sensor moving to its next buffer) */
#define IDENTITY_WORDS 0xD120E3FFull

/* The ring: stock 3 x 5496 x 2904, or (open gate active) 2 x 0x1E70000 holding 5496 x 3660.
 * Taken from the first good read; a take keeps the ring it started with (crm_src_take_start). */
uint32_t crm_ring_n = 3u, crm_ring_bytes = CRM_RAW_BYTES, crm_ring_h = CRM_RAW_HEIGHT;
static int ring_locked;
static int ring_known(uint32_t bytes, uint32_t n, uint32_t h)
{
    return (bytes == CRM_RAW_BYTES && n == 3u && h == CRM_RAW_HEIGHT) || (bytes == CRM_OG_RAW_BYTES && n == 2u && h == CRM_OG_RAW_HEIGHT);
}

static const char *src_check(const struct src_state *m, struct crm_seg_bus *src)
{
    if (m->root < 0x1000 || m->root > CRM_UNCACHED - CRM_NAV_BYTES || (m->root & 3)) return "navigator root";
    if (m->map != NAV_MAP || m->layout != NAV_LAYOUT || m->slot != NAV_SLOT_RAW || m->offset || !ring_known(m->bytes, m->count, m->height))
        return "source descriptor";
    if (m->bytes != crm_ring_bytes || m->count != crm_ring_n)
    {
        if (ring_locked) return "source ring changed";
        crm_ring_n = m->count; crm_ring_bytes = m->bytes; crm_ring_h = m->height;
    }
    const uint32_t n = crm_ring_n, bytes = crm_ring_bytes;
    if (m->base_hi != CRM_RAW_BANK || m->base_lo || m->rd >= n || m->wr >= n || m->rd == m->wr) return "source ring";
    if (m->format != 2 || m->width != CRM_RAW_WIDTH || m->height != crm_ring_h || m->active != 1) return "source format/path";
    if (m->current_hi != CRM_RAW_BANK || m->current_lo != m->wr * bytes) return "writer identity";
    if (m->raw_index >= 3 || m->raw_callback != CRM_RAW_CALLBACK || m->raw_pending) return "RAW engine not idle";
    if (m->copy_checks != 1 || m->driver_ready != 1 || m->driver_base != CRM_COPY_BASE || !m->driver_mutex || !m->driver_done || !m->driver_lock)
        return "copy driver";
    if (m->source_limit < n * bytes || (m->psr & 11u) || !m->arbiter_ok) return "DRAM preconditions";
    if (m->movie_select != 2 || m->shooting_type != 3) return "movie context";
    src->lo = m->rd * bytes; src->hi = CRM_RAW_BANK;
    return 0;
}

static const uint32_t alias_expected[4] = { 1, 0x10000001u, 2, 0x10000002u };

/* Bus address of the uncached CPU range [p, p+n) through Canon's alias window (win). */
int crm_cpu_bus(uint32_t p, uint32_t n, const uint32_t win[12], struct crm_seg_bus *out)
{
    if (!n || p < CRM_UNCACHED || p >= 0x80000000u || n > 0x80000000u - p || (p & 31)) return 0;
    for (int i = 0; i < 4; i++) if (win[i] != alias_expected[i] || win[i + 4] != alias_expected[i]) return 0;
    uint32_t end = p + n - 1, a = win[p >> 28], b = win[end >> 28];
    uint64_t first = ((uint64_t)(a & 7) << 32) | (a & 0xF0000000u) | (p & 0x0FFFFFFFu);
    uint64_t last = ((uint64_t)(b & 7) << 32) | (b & 0xF0000000u) | (end & 0x0FFFFFFFu);
    if ((a & 0x0FFFFFF8u) || (b & 0x0FFFFFF8u) || last != first + n - 1) return 0;
    out->lo = (uint32_t)first; out->hi = (uint32_t)(first >> 32);
    return out->hi == 1 || out->hi == 2;
}

/* the writer's buffer in the last good read (its index's, unless Canon was between its two updates) */
static uint32_t read_cur = 3u;
static int read_mid_ok;     /* accept a read between the two updates (after-encode check only) */

static const char *src_read_once(struct src_state *m, uint32_t win[12], uint32_t sizes[5])
{
    struct crm_mmu mm;
    memset(m, 0, sizeof(*m));
    const char *e = crm_tables(&mm);
    if (e) return e;
    int psr = crm_psr(&mm);
    if (psr < 0 || (psr & 3)) return "CPU DRAM unavailable";
    static const uint32_t ranges[][2] = { { CRM_NAV_ROOT, 16 }, { CRM_ALIAS_MAP, 48 }, { CRM_CH_SIZES, 20 }, { CRM_COPY_DRIVER, 64 },
                                          { CRM_COPY_CHECKS, 4 }, { CRM_RAW_FORMAT, 0xA0 }, { CRM_RAW_ENGINE, 0xB0 },
                                          { CRM_MEMIF, 5 * CRM_MEMIF_BANK } };
    for (uint32_t i = 0; i < CRM_COUNT(ranges); i++)
        if (!crm_range(&mm, ranges[i][0], ranges[i][1]) || !crm_range(&mm, ranges[i][0] + CRM_UNCACHED, ranges[i][1]))
            return "metadata page unavailable";
    for (int i = 0; i < 12; i++) win[i] = crm_rd(CRM_ALIAS_MAP + 4 * i);
    for (int i = 0; i < 4; i++) if (win[i] != alias_expected[i] || win[i + 4] != alias_expected[i]) return "CPU alias map changed";
    for (int i = 0; i < 12; i++) if (crm_rd_unc(CRM_ALIAS_MAP + 4 * i) != win[i]) return "unstable CPU alias map";
    for (int i = 0; i < 5; i++) sizes[i] = crm_rd_unc(CRM_CH_SIZES + 4 * i);
    m->root = crm_rd_unc(CRM_NAV_ROOT); m->layout = crm_rd_unc(CRM_NAV_ROOT + 8);
    if (m->root < 0x1000 || m->root > CRM_UNCACHED - CRM_NAV_BYTES || (m->root & 3) || !crm_range(&mm, m->root + CRM_UNCACHED, CRM_NAV_BYTES))
        return "navigator unavailable";
    m->map = crm_rd_unc(m->root); m->allocs = crm_rd_unc(m->root + NAV_ALLOCS); m->frees = crm_rd_unc(m->root + NAV_FREES);
    if (m->map != NAV_MAP || m->layout != NAV_LAYOUT) return "unsupported navigator map";
    uint32_t d = m->root + NAV_DESC;
    m->slot = crm_rd_unc(d); m->offset = crm_rd_unc(d + 4); m->bytes = crm_rd_unc(d + 8); m->count = crm_rd_unc(d + 12);
    if (m->slot != NAV_SLOT_RAW) return "unsupported source pool";
    m->base_lo = crm_rd_unc(m->root + 8 + 8 * m->slot); m->base_hi = crm_rd_unc(m->root + 12 + 8 * m->slot);
    m->rd = crm_byte_unc(m->root + NAV_INDEX_RD); m->wr = crm_byte_unc(m->root + NAV_INDEX_WR);
    m->format = crm_rd_unc(CRM_RAW_FORMAT + 0x98); m->active = crm_rd_unc(CRM_RAW_FORMAT + 0x24);
    m->width = crm_rd_unc(CRM_RAW_ENGINE + 0x70); m->height = crm_rd_unc(CRM_RAW_ENGINE + 0x74);
    m->current_lo = crm_rd_unc(CRM_RAW_FORMAT + 0x78); m->current_hi = crm_rd_unc(CRM_RAW_FORMAT + 0x7C);
    m->raw_index = crm_rd_unc(CRM_RAW_ENGINE); m->raw_callback = crm_rd_unc(CRM_RAW_ENGINE + 0x10); m->raw_pending = crm_rd_unc(CRM_RAW_ENGINE + 0x30);
    m->copy_checks = crm_rd_unc(CRM_COPY_CHECKS);
    uint32_t c = CRM_COPY_DRIVER + 0x20;
    m->driver_base = crm_rd_unc(c + 12); m->driver_ready = crm_rd_unc(c + 16);
    m->driver_mutex = crm_rd_unc(c + 20); m->driver_done = crm_rd_unc(c + 24); m->driver_lock = crm_rd_unc(c + 28);
    m->source_limit = sizes[3]; m->psr = (uint32_t)psr;
    m->movie_select = (uint32_t)lv_movie_select; m->shooting_type = (uint32_t)shooting_type;
    m->arbiter_ok = crm_byte_unc(CRM_MEMIF) != 255 && crm_byte_unc(CRM_MEMIF + 3 * CRM_MEMIF_BANK + CRM_MEMIF_CLIENT) == 1;
    asm volatile("dmb sy" ::: "memory");
    if (crm_rd_unc(CRM_NAV_ROOT) != m->root || crm_rd_unc(m->root + NAV_ALLOCS) != m->allocs || crm_rd_unc(m->root + NAV_FREES) != m->frees)
        return "metadata changed while read";
    struct crm_seg_bus src;
    const char *r = src_check(m, &src);
    /* Canon updates the writer index and the writer's address at different moments: after the
     * encode, a read between the two is used with the frame's buffer differing from both */
    if (r && read_mid_ok && !strcmp(r, "writer identity") && m->current_hi == CRM_RAW_BANK && !(m->current_lo % crm_ring_bytes)
        && m->current_lo / crm_ring_bytes < crm_ring_n)
    {
        const uint32_t lo = m->current_lo;
        m->current_lo = m->wr * crm_ring_bytes;
        r = src_check(m, &src);
        if (!r) { read_cur = lo / crm_ring_bytes; return 0; }
        m->current_lo = lo;
        return r;
    }
    read_cur = m->wr;
    return r;
}

/* Canon updates its state in several steps: a read that fails a check is repeated at once. */
#define READ_TRIES 8
static const char *src_read(struct src_state *m, uint32_t win[12], uint32_t sizes[5])
{
    const char *e = 0;
    for (int i = 0; i < READ_TRIES; i++)
    {
        e = src_read_once(m, win, sizes);
        if (!e) { if (i) crm_src_stats.read_retries++; return 0; }
    }
    return e;
}

/* ---- the lease ---- */
#define SRC_MAGIC 0x31464652u
struct src_ctx { uint32_t magic, self, phase, info, attempts; };   /* Canon's callbacks write phase and info */
enum { PH_IDLE, PH_REQUESTED, PH_GRANTED, PH_RETURNING, PH_RETURNED, PH_REFUSED, PH_IN_CALLBACK };
static struct src_ctx *ctx, *spare;
static int ctx_valid, image_armed;
int crm_src_quarantine;
struct crm_src_stats crm_src_stats;

/* ROM row of the lease and its two functions */
int crm_src_rom_ok(void)
{
    if (!crm_rom_ok()) return 0;
    return crm_rd(CRM_SRC_ROW) == CRM_SRC_LEASE && crm_rd(CRM_SRC_ROW + 4) == 2 && crm_rd(CRM_SRC_ROW + 16) == CRM_SRC_LOW
        && crm_rd(CRM_SRC_ROW + 20) == 2 && crm_rd(CRM_SRC_ROW + 24) == CRM_SRC_BLOCK && crm_rd(CRM_SRC_ROW + 40) == CRM_SRC_LOW + CRM_SRC_BLOCK
        && crm_rd(CRM_SRC_ROW + 44) == 2 && crm_rd(CRM_SRC_ROW + 48) == CRM_SRC_BLOCK && crm_rd(CRM_SRC_ROW + 128) == CRM_SRC_BLOCK_IDS;
}

/* Canon's tables for blocks 76, 77 (ours when owned) and their conflicts 78, 83 (free). With
 * waiters_ok, Canon may be waiting for them: a request for a conflicting resource (the movie
 * player's 0x33 wants block 78 when Play is pressed while a take is still being written, the
 * recorder wants this lease at the next REC) waits until the lease comes back. Refusing to
 * return it then left both waiting for good (issue #14: a battery pull). */
static int src_resource_ex(int owned, int waiters_ok)
{
    struct crm_res t;
    if (!crm_res_tables(&t)) return 0;
    if (crm_byte_unc(CRM_MEMIF + CRM_MEMIF_BANK + CRM_MEMIF_CLIENT) != 1 || crm_byte_unc(CRM_MEMIF + 3 * CRM_MEMIF_BANK + CRM_MEMIF_CLIENT) != 1)
        return 0;
    static const uint32_t ids[4] = { 76, 77, 78, 83 };
    for (int i = 0; i < 4; i++)
        if (crm_res_owned(ids[i]) != (uint32_t)(owned && ids[i] <= 77) || (!waiters_ok && !crm_res_idle(&t, ids[i]))) return 0;
    for (uint32_t id = 76; id <= 77; id++)
    {
        uint32_t ptr = crm_rd(t.conf + id * 4);
        if (ptr != (id == 76 ? CRM_SRC_CONF76 : CRM_SRC_CONF77) || !crm_mmu_page_ok(&t.m, ptr & ~4095u, 1)) return 0;
        const volatile uint16_t *list = (const volatile uint16_t *)(uintptr_t)ptr;
        if (list[0] != 3 || list[1] != 78 || list[2] != 83 || list[3] != id) return 0;
    }
    return !owned || (ctx && __atomic_load_n(&ctx->phase, __ATOMIC_ACQUIRE) == PH_GRANTED
                      && __atomic_load_n(&ctx->info, __ATOMIC_RELAXED) == CRM_SRC_ROW);
}
static int src_resource(int owned) { return src_resource_ex(owned, 0); }

/* both components mapped as Canon maps them (uncached supersections) */
static int src_pages(void)
{
    struct crm_mmu m;
    if (!crm_cpu_dram_ok(&m)) return 0;
    for (uint32_t page = CRM_SRC_CPU & ~0xFFFFFu; page <= ((CRM_SRC_CPU + 2u * CRM_SRC_BLOCK - 1u) & ~0xFFFFFu); page += 0x100000u)
    {
        uint32_t l1, l2;
        if (!crm_mmu_desc(&m, page, &l1, &l2) || l1 != ((page & 0xFF000000u) | CRM_SRC_SECTION)) return 0;
    }
    return 1;
}

#define GUARD 0xA5u
static int guards_ok(uint32_t a)
{
    const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)a;
    for (int i = 0; i < 32; i++) if (p[i] != GUARD) return 0;
    return 1;
}
static int band_guards(void) { return guards_ok(CRM_SRC_CPU) && guards_ok(CRM_SRC_CPU + 32 + CRM_BAND_BYTES); }
int crm_build_guards(void) { return guards_ok(CRM_BUILD_CPU) && guards_ok(CRM_SRC_CPU + 2u * CRM_SRC_BLOCK - 32u); }
int crm_src_owned(void) { return src_resource(1) && src_pages() && band_guards(); }
/* still ours, mapping and guards intact, perhaps with Canon waiting for it */
int crm_src_held(void) { return src_resource_ex(1, 1) && src_pages() && band_guards(); }
/* ours, with Canon waiting for it (or for a resource it conflicts with) */
int crm_src_wanted(void) { return crm_src_held() && !src_resource(1); }

static int ctx_check(struct src_ctx *c)
{
    return crm_private_ok((uint32_t)(uintptr_t)c, sizeof(*c)) && c->magic == SRC_MAGIC && c->self == (uint32_t)(uintptr_t)c;
}
static void src_granted(struct src_ctx *c, uint32_t info)
{
    if (!ctx_check(c)) return;
    uint32_t want = PH_REQUESTED;
    if (!__atomic_compare_exchange_n(&c->phase, &want, PH_IN_CALLBACK, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&c->info, info, __ATOMIC_RELAXED);
    want = PH_IN_CALLBACK;
    (void)__atomic_compare_exchange_n(&c->phase, &want, info == CRM_SRC_ROW ? PH_GRANTED : PH_REFUSED, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}
static void src_returned(struct src_ctx *c)
{
    if (!ctx_check(c)) return;
    uint32_t want = PH_RETURNING;
    (void)__atomic_compare_exchange_n(&c->phase, &want, PH_RETURNED, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}
static int phase_wait(uint32_t *phase, uint32_t want)
{
    uint32_t start = crm_ms();
    for (;;)
    {
        uint32_t n = __atomic_load_n(phase, __ATOMIC_ACQUIRE);
        if (n == want) return 1;
        if (n == PH_REFUSED || crm_ms() - start >= CRM_WAIT_MS) return 0;
        msleep(10);
    }
}

/* A context Canon may have seen stays allocated for good; one whose lease came back normally
 * (or that never reached Canon) serves the next take. */
int crm_src_reset(int new_take)
{
    if (new_take && (crm_src_quarantine || (ctx && ctx_valid && ctx->phase != PH_RETURNED && ctx->phase != PH_IDLE))) return 0;
    if (ctx && ctx_valid) spare = ctx;
    ctx = 0; ctx_valid = image_armed = 0;
    return 1;
}

static struct src_ctx *ctx_new(void)
{
    struct src_ctx *c = spare;
    spare = 0;
    if (c && crm_private_ok((uint32_t)(uintptr_t)c, sizeof(*c))) return c;
    for (int tries = 0; tries < 4; tries++)     /* a refused block was never given to Canon: kept, not reused */
    {
        c = malloc(sizeof(*c));
        if (!c) return 0;
        if (crm_private_ok((uint32_t)(uintptr_t)c, sizeof(*c))) return c;
        msleep(1);
    }
    return 0;
}

/* Leases both components for the take; guards mark the band ends and the build area ends. */
const char *crm_src_grant(void)
{
    int free_bytes, largest;
    if (!crm_heap_free(&free_bytes, &largest) || (uint32_t)free_bytes < CRM_HEAP_RESERVE)
    {
        crm_note("Canon heap free %d, under the %d kept for Canon", free_bytes, (int)CRM_HEAP_RESERVE);
        return "Canon heap low";
    }
    ctx = ctx_new();
    if (!ctx) return "source context refused";
    memset(ctx, 0, sizeof(*ctx));
    ctx->magic = SRC_MAGIC; ctx->self = (uint32_t)(uintptr_t)ctx; ctx_valid = 1;
    if (!crm_src_rom_ok() || !src_resource(0) || !crm_exclusive_probe(&ctx->phase, &ctx->attempts)) return "source resource precheck refused";
    if (!src_resource(0)) return "source state changed before request";
    __atomic_store_n(&ctx->phase, PH_REQUESTED, __ATOMIC_RELEASE);
    crm_lease_get(CRM_SRC_LEASE, (void *)src_granted, ctx);
    /* granted and ours; a Canon request already waiting ends the take at its first frame */
    if (!phase_wait(&ctx->phase, PH_GRANTED) || !src_resource_ex(1, 1)) { crm_src_quarantine = 1; return "source grant unverified"; }
    if (!src_pages()) return "source image mapping refused";
    memset((void *)CRM_SRC_CPU, GUARD, 32); memset((void *)(CRM_SRC_CPU + 32 + CRM_BAND_BYTES), GUARD, 32);
    memset((void *)CRM_BUILD_CPU, GUARD, 32); memset((void *)(CRM_SRC_CPU + 2u * CRM_SRC_BLOCK - 32u), GUARD, 32);
    image_armed = 1;
    return 0;
}

/* 1 when the lease is back (or was never requested); a grant left unconfirmed stays Canon's */
int crm_src_return(void)
{
    if (!ctx_valid) return 1;
    uint32_t phase = __atomic_load_n(&ctx->phase, __ATOMIC_ACQUIRE);
    if (phase != PH_GRANTED) return phase == PH_RETURNED || phase == PH_IDLE;
    if (crm_src_quarantine || !src_resource_ex(1, 1) || (image_armed && (!src_pages() || !band_guards()))) goto uncertain;
    /* with Canon waiting, the blocks may be the waiter's as soon as they are back: only
     * Canon's callback confirms the return then */
    int waited = !src_resource(1);
    __atomic_store_n(&ctx->phase, PH_RETURNING, __ATOMIC_RELEASE);
    crm_lease_put(CRM_SRC_ROW, (void *)src_returned, ctx);
    if (!phase_wait(&ctx->phase, PH_RETURNED) || (!waited && !src_resource(0))) goto uncertain;
    return 1;
uncertain:
    crm_src_quarantine = 1;
    __atomic_store_n(&ctx->phase, PH_REFUSED, __ATOMIC_RELEASE);
    return 0;
}

/* ---- frame edges ---- */
uint32_t crm_period_us = 40000u;
int crm_direct;
uint32_t crm_edge_ms;
uint32_t crm_edge_skip2;            /* the reader index seen two buffers on (a frame skipped) */
struct crm_seg_bus crm_src_bus;
int crm_src_restart_now;
const char *crm_src_refusal;

static struct src_state before, after;
static struct crm_seg_bus band_bus;     /* the band's bus address (bank 2) */
static uint32_t direct_win[12], direct_sizes[5];
#define EDGE_GAP_MAX    30u     /* ms between the polls around an accepted reader change */
/* Late catch, 23.98p / 25p: Canon writes a buffer again two periods after its edge (80 ms at
 * 25p): 80 - 19 ms longest copy - 5 ms margin. 50p / 59.94p: two periods less 8 ms. */
#define LATE_MAX        55u
#define COPY_WINDOW     75u     /* the copy ends within this of the frame's edge */
static uint32_t late_max = LATE_MAX, gap50_max;
static uint32_t last_rd, last_stamp, edge_late, copy_rd;
static int last_valid, rotation_proved;
static uint64_t last_edge_us;

/* 1 while buffer t holds a complete frame the sensor is not writing */
static int target_ok(const struct src_state *s, uint32_t t)
{
    return t < crm_ring_n && (s->rd == t || s->rd == (t + 1u) % crm_ring_n) && s->wr != t;
}

/* allocs, frees and the RAW engine's event index change without touching the buffers */
static int src_unchanged(const struct src_state *a, const struct src_state *b, uint32_t elapsed)
{
    struct crm_seg_bus v;
    if (elapsed > 40 || src_check(a, &v) || src_check(b, &v)) return 0;
    struct src_state o = *b;
    o.allocs = a->allocs; o.frees = a->frees; o.raw_index = a->raw_index;
    return !memcmp(a, &o, sizeof(o));
}
/* only words outside the buffer identity differ */
static int src_same_buffer(const struct src_state *a, const struct src_state *b)
{
    struct crm_seg_bus v;
    if (src_check(a, &v) || src_check(b, &v)) return 0;
    const uint32_t *x = (const uint32_t *)a, *y = (const uint32_t *)b;
    for (uint32_t i = 0; i < 33u; i++) if (x[i] != y[i] && ((IDENTITY_WORDS >> i) & 1u)) return 0;
    return 1;
}
/* the sensor moved on at most one buffer while buffer t stayed a complete frame */
static int src_target_same(const struct src_state *a, const struct src_state *b, uint32_t t)
{
    struct crm_seg_bus v;
    if (src_check(a, &v) || src_check(b, &v) || !target_ok(a, t) || !target_ok(b, t)) return 0;
    if (b->rd != a->rd && b->rd != (a->rd + 1u) % crm_ring_n) return 0;
    const uint32_t *x = (const uint32_t *)a, *y = (const uint32_t *)b;
    for (uint32_t i = 0; i < 33u; i++) if (i != W_RD && x[i] != y[i] && ((IDENTITY_WORDS >> i) & 1u)) return 0;
    return 1;
}

static void late_edge(uint32_t now)
{
    last_edge_us += crm_period_us;
    uint32_t when = (uint32_t)crm_udiv64(last_edge_us + 500u, 1000u);
    if ((int32_t)(when - now) > 0) { when = now; last_edge_us = (uint64_t)now * 1000u; }
    edge_late = 1; crm_src_stats.late_catches++; crm_edge_ms = when;
}

/* still ours: Canon waiting for the lease ends the take at the next frame (crm_src_wanted), cleanly */
static int src_ok_during_wait(void) { return crm_src_held(); }
static void pause_poll(void);

/* 23.98p / 25p: the next reader change, seen by two polls at most EDGE_GAP_MAX apart, or a
 * frame already one or two buffers on (late catch) */
static const char *wait_edge(uint32_t win[12], uint32_t sizes[5], const uint32_t expected[12], const uint32_t limits[5])
{
    uint32_t start = crm_ms(), previous_ms = 0, previous_rd = 0;
    int have_previous = 0;
    edge_late = 0;
    for (;;)
    {
        uint32_t stamp = crm_ms();
        const char *e = src_read(&before, win, sizes);
        if (!src_ok_during_wait()) return "source lease or bounds changed during edge wait";
        if (e) { have_previous = 0; crm_src_stats.edge_errors++; }
        else
        {
            if (memcmp(win, expected, 48) || memcmp(sizes, limits, 20)) return "source aliases changed during edge wait";
            uint32_t gap = crm_ms() - previous_ms;
            if (last_valid && stamp - last_stamp <= (crm_period_us + 500u) / 1000u + late_max)
            {
                uint32_t steps = (before.rd + crm_ring_n - last_rd) % crm_ring_n;
                if (steps == 2u || (steps == 1u && (!have_previous || (before.rd != previous_rd && gap > EDGE_GAP_MAX))))
                { late_edge(stamp); return 0; }
            }
            if (have_previous && before.rd != previous_rd)
            {
                if ((before.rd + crm_ring_n - previous_rd) % crm_ring_n == 2u) crm_edge_skip2++;
                if (gap <= EDGE_GAP_MAX) { crm_edge_ms = stamp; return 0; }
                crm_src_stats.edge_rejects++;
            }
            previous_rd = before.rd; previous_ms = stamp; have_previous = 1;
        }
        if (crm_ms() - start >= 2000) return "no timely fresh RAW buffer edge";
        pause_poll();
    }
}

/* 50p / 59.94p: msleep(1) sleeps to the next 10 ms tick, so short waits use Canon's microsecond
 * timer; its callback (interrupt context) only gives the semaphore. */
static struct semaphore *nap_sem;
static void nap_cbr(int expiry, void *priv) { (void)expiry; if (priv) give_semaphore((struct semaphore *)priv); }
void crm_sem_drain(struct semaphore *s)
{
    for (int i = 0; s && i < 64 && take_semaphore_now(s) == 0; i++) {}
}

static void nap(uint32_t us)
{
    struct semaphore *s = nap_sem;
    crm_sem_drain(s);   /* a late give of an earlier nap would end this one at once */
    if (s && us && !((uint32_t)SetHPTimerAfterNow((int)us, nap_cbr, nap_cbr, s) & 1u))
    {
        take_semaphore(s, (int)(us / 1000u) + 10);
        return;
    }
    msleep(1);
}
/* 1 ms at every rate: at 23.98p / 25p too the RAW edge is timed by these polls, and DryOS's
 * msleep(1) (its 10 ms tick) put the edges up to 10 ms off, enough for the cadence check to stop
 * takes when the camera is busy (the first minute after power-on, R6 2026-12-09) */
static void pause_poll(void) { nap(1000u); }
void crm_pause(void) { pause_poll(); }
int crm_src_callbacks_ok(void) { return CRM_THUMB(src_granted) && CRM_THUMB(src_returned) && CRM_THUMB(nap_cbr); }
#define RETRY_US 250u
static void retry_poll(const char *e) { if (crm_direct && e) nap(RETRY_US); else pause_poll(); }

/* 50p: each frame's edge is kept as an interval lo..hi (us) from the reads either side of the
 * reader change, narrowed by the previous frame's interval one period on. A frame is taken only
 * by a read before lo + 3 periods (the ring would have gone round); an empty interval means the
 * frames are off the grid. */
#define DRIFT_US        50u
#define TOL_US          2000u
#define MARGIN_US       2000u
#define IDX_MARGIN_US   4000u
static uint64_t e50_lo_us, e50_hi_us, e50_next_hi_us;
static uint32_t e50_seen_old_ms, e50_idx_owed;
int crm_src_missed;                 /* a 50p frame was missed: the take ends, saved */

static void take50(uint64_t lo, uint64_t hi, uint32_t seen_old, uint64_t next_hi)
{
    if (lo > hi) lo = hi;
    e50_lo_us = lo; e50_hi_us = hi; e50_seen_old_ms = seen_old; e50_next_hi_us = next_hi;
    crm_edge_ms = (uint32_t)crm_udiv64(hi - 1u, 1000u);
}

static const char *wait_edge50(uint32_t win[12], uint32_t sizes[5], const uint32_t expected[12], const uint32_t limits[5])
{
    const uint64_t p = crm_period_us;
    uint32_t start = crm_ms(), prev = 0, prev_rd = 0;
    int have = 0;
    edge_late = 0;
    for (;;)
    {
        uint32_t t0 = crm_ms();
        const char *e = src_read(&before, win, sizes);
        uint64_t hi = ((uint64_t)crm_ms() + 1u) * 1000u;
        if (!src_ok_during_wait()) return "source lease or bounds changed during edge wait";
        if (e) crm_src_stats.edge_errors++;
        else
        {
            if (memcmp(win, expected, 48) || memcmp(sizes, limits, 20)) return "source aliases changed during edge wait";
            uint32_t rd = before.rd;
            if (last_valid)
            {
                /* past N periods the reader index could have gone round (2 slots: a double step
                 * reads as none, so only the time tells) */
                if (hi + MARGIN_US > e50_lo_us + crm_ring_n * p) { crm_src_missed = 1; return "50p frame missed"; }
                uint32_t steps = (rd + crm_ring_n - last_rd) % crm_ring_n;
                if (!steps) { if (t0 > e50_seen_old_ms) e50_seen_old_ms = t0; }
                else
                {
                    uint64_t lo = e50_lo_us + p - DRIFT_US, top = e50_hi_us + p + DRIFT_US, seen = (uint64_t)e50_seen_old_ms * 1000u, next_hi = 0;
                    if (seen > lo) lo = seen;
                    if (steps == 2u) { next_hi = hi; hi -= p - DRIFT_US; }     /* the newer frame is already in */
                    if (e50_next_hi_us && e50_next_hi_us < hi) hi = e50_next_hi_us;
                    if (top < hi) hi = top;
                    /* Canon's index may move late while its frames stay on the grid: once, by less
                     * than a period less IDX_MARGIN_US, the frame is taken at its grid time */
                    if (lo > hi + TOL_US)
                    {
                        uint32_t late = (uint32_t)(lo - hi);
                        if (e50_lo_us + p - DRIFT_US > hi + TOL_US || late + IDX_MARGIN_US > p || e50_idx_owed)
                        { crm_src_missed = 1; return "50p edge off the frame grid"; }
                        e50_idx_owed = 1; lo = hi;
                    }
                    else e50_idx_owed = 0;
                    edge_late = steps == 2u || !have;
                    if (edge_late) crm_src_stats.late_catches++;
                    take50(lo, hi, steps == 1u ? t0 : 0u, next_hi);
                    return 0;
                }
            }
            else if (have && rd != prev_rd && t0 - prev <= gap50_max)
            {
                if ((rd + crm_ring_n - prev_rd) % crm_ring_n == 2u) crm_edge_skip2++;
                take50((uint64_t)prev * 1000u, hi, t0, 0);
                return 0;
            }
            prev = t0; prev_rd = rd; have = 1;
        }
        if (crm_ms() - start >= 2000) return "no timely fresh RAW buffer edge";
        /* sleep to 2 ms before the earliest next edge, then read every 1 ms */
        uint64_t now = (uint64_t)crm_ms() * 1000u, next = e50_lo_us + p - DRIFT_US;
        uint32_t us = 1000u;
        if (last_valid && next > now + 3000u) { us = (uint32_t)(next - now - 2000u); if (us > 15000u) us = 15000u; }
        if (e && us == 1000u) retry_poll(e); else nap(us);
    }
}

/* One frame: the ring rotating and stable, the next edge, then (23.98p / 25p) the band copy,
 * each step checked against Canon's state before and after. 0 on success, else why not. */
const char *crm_src_capture(void)
{
    uint32_t win[12], sizes[5], postwin[12], postsizes[5], seen = 0, start = crm_ms();
    const char *e = 0;
    /* the ring the take found (stock, or open gate's) stays for the whole take */
    ring_locked = 1;
    if (crm_geom->height > crm_ring_h) return "5.5K 3:2 needs Open gate 4K on";
    /* open gate's taller readout: the smaller windows centred in it (rows in multiples of 8) */
    if (crm_geom == &crm_take_geom && crm_ring_h != CRM_RAW_HEIGHT)
        crm_take_geom.row = ((crm_ring_h - crm_take_geom.height) / 2u) & ~7u;
    if (crm_geom->row + crm_geom->height > crm_ring_h) return "frame window outside the RAW frame";
    /* the full-height windows: ~30 ms a frame, more than 50p / 59.94p allow (2026-12-20) */
    if (crm_period_us < 30000u && crm_geom->height >= CRM_RAW_HEIGHT) return "5.5K 17:9 and 3:2: 23.98p or 25p only";
    /* 2 slots: the buffer is written again ~a readout before 2 periods from its edge */
    if (crm_direct && crm_ring_n == 2u) late_max = 2u * crm_period_us / 1000u - 33u;
    /* the three-buffer rotation is seen once per take */
    const uint32_t need = rotation_proved ? 0u : (1u << crm_ring_n) - 1u;
    do
    {
        e = src_read(&before, win, sizes);
        if (!e) seen |= 1u << before.rd;
        if (!e && (seen & need) == need) break;
        pause_poll();
    } while (crm_ms() - start < 2000);
    if (e || (seen & need) != need) return "no stable rotating RAW source";

    uint32_t expected[12], limits[5];
    memcpy(expected, win, 48); memcpy(limits, sizes, 20);
    start = crm_ms();
    int stable = 0;
    do
    {
        uint32_t stamp = crm_ms();
        e = src_read(&before, win, sizes);
        if (!e && src_resource_ex(1, 1) && src_pages() && !memcmp(win, expected, 48) && !memcmp(sizes, limits, 20)
            && crm_cpu_bus(CRM_SRC_CPU + 32, CRM_BAND_BYTES, win, &band_bus) && band_bus.lo == CRM_SRC_LOW + 32 && band_bus.hi == 2
            && CRM_SRC_LOW <= sizes[1] && 2u * CRM_SRC_BLOCK <= sizes[1] - CRM_SRC_LOW)
        {
            e = src_read(&after, postwin, postsizes);
            if (!e && src_unchanged(&before, &after, crm_ms() - stamp) && !memcmp(win, postwin, 48) && !memcmp(sizes, postsizes, 20))
            { stable = 1; break; }
        }
        retry_poll(e);
    } while (crm_ms() - start < 2000);
    if (!stable) return "source or owned destination changed";

    /* no file I/O between the edge and the copy */
    e = crm_direct ? wait_edge50(win, sizes, expected, limits) : wait_edge(win, sizes, expected, limits);
    if (e) return e;
    /* the next frame: the buffer after the last one taken (the newest for a take's first frame) */
    copy_rd = last_valid ? (last_rd + 1u) % crm_ring_n : before.rd;
    uint32_t stamp = crm_edge_ms;
    e = src_read(&after, postwin, postsizes);
    for (int i = 0; e && crm_direct && i < 64 && crm_ms() - stamp + 1u < late_max; i++)
    {
        retry_poll(e);
        e = src_read(&after, postwin, postsizes);
    }
    const uint32_t cur_after = read_cur;
    int alias = memcmp(win, postwin, 48) || memcmp(sizes, postsizes, 20);
    if (e || alias || (!src_unchanged(&before, &after, crm_ms() - stamp) && !src_same_buffer(&before, &after)
                       && !src_target_same(&before, &after, copy_rd)))
    { crm_src_refusal = e ? e : "before copy"; return "final source metadata changed"; }
    before = after;     /* a writer move before the copy is not counted again */
    uint32_t age = crm_ms() - stamp;
    if (age > late_max + (crm_direct ? 0u : 4u)) return "fresh RAW edge aged before copy";
    if (!target_ok(&before, copy_rd) || cur_after == copy_rd) return "next frame buffer not complete";
    crm_src_bus = (struct crm_seg_bus){ copy_rd * crm_ring_bytes + CRM_SRC_STRIDE * crm_geom->row, CRM_RAW_BANK };
    if (crm_src_bus.lo > sizes[3] || CRM_BAND_BYTES > sizes[3] - crm_src_bus.lo) return "source band bounds";

    if (crm_direct)     /* the encoder reads the frame there; checked again after the encode */
    {
        memcpy(direct_win, win, 48); memcpy(direct_sizes, sizes, 20);
    }
    else
    {
        start = crm_ms();
        enum crm_dma_result r = crm_dma_run(band_bus.lo, band_bus.hi, crm_src_bus.lo, crm_src_bus.hi, CRM_BAND_BYTES);
        uint32_t copy_ms = crm_ms() - start;
        if (copy_ms > crm_src_stats.copy_max_ms) crm_src_stats.copy_max_ms = copy_ms;
        /* refused before Canon's copy ran (a bank asleep, tables unreadable): nothing changed */
        if (r == CRM_DMA_NOT_STARTED) return "band copy not started";
        if (r != CRM_DMA_DONE || !src_ok_during_wait()) { crm_src_quarantine = 1; return "DMA error or bounds changed"; }
        memset(postwin, 0, sizeof(postwin)); memset(postsizes, 0, sizeof(postsizes));
        e = src_read(&after, postwin, postsizes);
        uint32_t window = crm_ms() - stamp;
        alias = memcmp(win, postwin, 48) || memcmp(sizes, postsizes, 20);
        if (e || window > COPY_WINDOW || alias
            || (!src_unchanged(&before, &after, window) && !src_same_buffer(&before, &after) && !src_target_same(&before, &after, copy_rd)))
        { crm_src_refusal = e ? e : "after copy"; return "source changed during the copy"; }
        if (!src_unchanged(&before, &after, window)) crm_src_stats.kept++;
        if (!src_resource_ex(1, 1) || !src_pages()) return "lease or mapping changed after copy";
    }
    last_rd = copy_rd; last_stamp = crm_edge_ms;
    if (!edge_late) last_edge_us = (uint64_t)crm_edge_ms * 1000u;
    last_valid = 1; rotation_proved = 1;
    return 0;
}

/* 50p: after the encode the buffer must still hold the frame encoded: reader on it or one on,
 * writer elsewhere, identity unchanged, read before lo + 3 periods. The read also narrows the
 * next frame's edge time. */
int crm_src_direct_intact(void)
{
    uint32_t win[12], sizes[5], t0 = 0;
    struct src_state now;
    const char *e = 0;
    /* with 2 slots the sensor starts writing this buffer again N periods after the frame's
     * start, i.e. about a readout (~20 ms in open gate) before lo + N periods */
    const uint64_t end = e50_lo_us + crm_ring_n * (uint64_t)crm_period_us - (crm_ring_n == 2u ? 25000u : 0u);
    read_mid_ok = 1;
    for (int i = 0; i < 200; i++)
    {
        t0 = crm_ms();
        e = src_read(&now, win, sizes);
        if (!e) break;
        if (((uint64_t)crm_ms() + 1u) * 1000u + MARGIN_US + RETRY_US > end) break;
        retry_poll(e);
    }
    read_mid_ok = 0;
    const uint32_t cur = read_cur;
    uint64_t at = ((uint64_t)crm_ms() + 1u) * 1000u;
    int alias = e || memcmp(win, direct_win, 48) || memcmp(sizes, direct_sizes, 20);
    if (alias || at + MARGIN_US > end || !target_ok(&now, copy_rd) || cur == copy_rd
        || (!src_same_buffer(&before, &now) && !src_target_same(&before, &now, copy_rd)))
    { crm_src_refusal = e ? e : "after encode"; return 0; }
    if (now.rd == copy_rd) { if (t0 > e50_seen_old_ms) e50_seen_old_ms = t0; }
    else e50_next_hi_us = at;
    return 1;
}

/* 50p: a take whose first frame was overwritten or too old starts again at the next frame,
 * at most MAX_RESTARTS times; nothing was stored. */
#define MAX_RESTARTS 5u
int crm_src_restart_ok(const char *why, int frames_done)
{
    if (!crm_direct || frames_done || crm_src_quarantine || crm_src_stats.restarts >= MAX_RESTARTS
        || (strcmp(why, "frame overwritten during encode") && strcmp(why, "fresh RAW edge aged before copy"))) return 0;
    crm_src_stats.restarts++; crm_src_restart_now = 1; last_valid = 0;
    return 1;
}

static uint32_t own_sem_ok(struct semaphore *s) { return s && !((uint32_t)(uintptr_t)s & 1u); }

/* per-take settings from the measured period */
void crm_src_take_start(void)
{
    memset(&crm_src_stats, 0, sizeof(crm_src_stats));
    /* the full-height formats at 23.98p / 25p are read in place too: copy + encode + record
     * copy came to ~46 ms a frame at 5496x2904, more than a 40 ms period */
    /* open gate's two-slot ring leaves ~55 ms per frame at 25p: copy mode caught most frames late
     * (24 of 29, 4352x2448, 2026-12-20); in place, the after-encode check covers the two slots */
    crm_direct = crm_period_us < 30000u || crm_geom->height >= CRM_RAW_HEIGHT || crm_rd(CRM_OPENGATE_WORD) != CRM_OPENGATE_STOCK;
    ring_locked = 0;    /* the next good read takes the ring as it is now */
    late_max = crm_direct ? 2u * crm_period_us / 1000u - 8u : LATE_MAX;
    gap50_max = 2u * crm_period_us / 1000u - 3u;
    if (!nap_sem) { struct semaphore *s = create_named_semaphore("crmnap", 0); if (own_sem_ok(s)) nap_sem = s; }
    last_valid = 0; rotation_proved = 0; crm_src_missed = 0; crm_src_restart_now = 0; crm_src_refusal = 0;
    e50_seen_old_ms = 0; e50_next_hi_us = 0; e50_idx_owed = 0; crm_edge_skip2 = 0;
}

const char *crm_src_environment(uint32_t win[12], uint32_t sizes[5])
{
    struct crm_mmu m;
    if (!crm_cpu_dram_ok(&m)) return "CPU DRAM unavailable";
    if (!crm_range(&m, CRM_ALIAS_MAP + CRM_UNCACHED, 48) || !crm_range(&m, CRM_CH_SIZES + CRM_UNCACHED, 20)) return "memory metadata unavailable";
    for (int i = 0; i < 12; i++) win[i] = crm_rd_unc(CRM_ALIAS_MAP + 4 * i);
    for (int i = 0; i < 4; i++) if (win[i] != alias_expected[i] || win[i + 4] != alias_expected[i]) return "CPU aliases changed";
    for (int i = 0; i < 5; i++) sizes[i] = crm_rd_unc(CRM_CH_SIZES + 4 * i);
    if ((uint64_t)sizes[0] + sizes[1] != 0x40000000u) return "CPU DRAM sizes changed";
    if (lv_movie_select != 2 || shooting_type != 3) return "use movie standby";
    return 0;
}

/* ---- frame rate ---- */
/* the edge lies on the grid of the period, within half a frame */
int crm_at_expected_edge(uint32_t edge, uint32_t first, uint32_t slot)
{
    uint32_t elapsed = edge - first, expected = (uint32_t)crm_udiv64((uint64_t)slot * crm_period_us + 500u, 1000u);
    uint32_t distance = elapsed > expected ? elapsed - expected : expected - elapsed;
    return distance < crm_period_us / 2000u;
}

/* 23.98p / 25p: consecutive edges on the grid of the period for need intervals */
static int probe_period(uint32_t period_us, uint32_t need, uint32_t need_obs, uint32_t timeout_ms)
{
    struct src_state st;
    uint32_t al[12], sz[5], start = crm_ms(), previous_poll = 0, previous_rd = 0, first = 0, last_edge = 0;
    uint32_t intervals = 0, observed = 0, keep = crm_period_us;
    int have_previous = 0;
    crm_period_us = period_us;
    do
    {
        uint32_t stamp = crm_ms();
        if (src_read(&st, al, sz)) previous_poll = stamp;
        else
        {
            if (!have_previous || stamp - previous_poll > 20u) observed = 0;
            else if (st.rd != previous_rd)
            {
                uint32_t elapsed = stamp - last_edge;
                uint32_t step = (uint32_t)crm_udiv64((uint64_t)elapsed * 1000u + period_us / 2u, period_us);
                uint32_t expected = (uint32_t)crm_udiv64((uint64_t)step * period_us + 500u, 1000u);
                uint32_t err = elapsed > expected ? elapsed - expected : expected - elapsed;
                uint32_t advance = (st.rd + crm_ring_n - previous_rd) % crm_ring_n;
                if (observed && (advance != 1u || !step || step > 3u || err > (period_us < 30000u ? 7u : 15u)
                                 || !crm_at_expected_edge(stamp, first, intervals + step))) observed = 0;
                if (!observed) { first = stamp; intervals = 0; }
                else intervals += step;
                observed++; last_edge = stamp;
                if (intervals >= need && observed >= need_obs) return 1;
            }
            previous_poll = stamp; previous_rd = st.rd; have_previous = 1;
        }
        msleep(1);
        /* REC pressed again: the setup ends now (the four checks took up to ~13 s) */
    } while (crm_ms() - start < timeout_ms && !__atomic_load_n(&crm_stop_request, __ATOMIC_ACQUIRE));
    crm_period_us = keep;
    return 0;
}

/* 50p / 59.94p with reads about 10 ms apart: a read that finds the reader k buffers on places k
 * edges after the read before it; the first edge's time (lo..hi) must fit all of them. After
 * 300 ms the step rate turns away a slower ring and tells 50p (under 55/s) from 59.94p. */
static int probe_fast(uint32_t p, uint32_t need, uint32_t need_obs)
{
    const uint32_t gap = 2u * p / 1000u - 3u;
    struct src_state st;
    uint32_t al[12], sz[5], start = crm_ms(), prev = 0, prev_rd = 0, first = 0, tfirst = 0, tot = 0, m = 0, obs = 0;
    int have = 0;
    int32_t lo = 0, hi = 0;
    do
    {
        uint32_t t0 = crm_ms();
        if (!src_read(&st, al, sz))
        {
            uint32_t t1 = crm_ms() + 1u;
            if (!have || t1 - prev > gap + 1u) { first = tfirst = t0; tot = m = obs = 0; }
            else if (st.rd != prev_rd)
            {
                uint32_t k = (st.rd + crm_ring_n - prev_rd) % crm_ring_n;
                int32_t l = (int32_t)(prev - first) * 1000 - (int32_t)(m + 1u) * (int32_t)p;
                int32_t h = (int32_t)(t1 - first) * 1000 - (int32_t)(m + k) * (int32_t)p;
                if (!obs || l > lo) lo = l;
                if (!obs || h < hi) hi = h;
                m += k; obs++; tot += k;
                if (lo > hi + (int32_t)TOL_US) { first = t0; m = obs = 0; }
                else if (m >= need && obs >= need_obs) { crm_period_us = p; return 1; }
            }
            if (t0 - tfirst >= 300u)
            {
                uint32_t rate = tot * 1000u / (t0 - tfirst);
                if (rate < 35u || (p > 18000u ? rate > 55u : rate < 55u)) return 0;
            }
            prev = t0; prev_rd = st.rd; have = 1;
        }
        msleep(1);
    } while (crm_ms() - start < 3000u && !__atomic_load_n(&crm_stop_request, __ATOMIC_ACQUIRE));
    return 0;
}

/* Measures the frame period before a take. Canon's rate words (read only) choose which check
 * runs first; each check measures the edges itself. When the words match the last full check
 * of this power-on, a short check of the known rate comes first. */
#define QUICK50 12u
static uint32_t known_period, known_w0, known_w1;
int crm_probe_rate(void)
{
    uint32_t w0 = crm_rd8(CRM_LV_UNI), w1 = crm_rd(CRM_RATE_COLUMN), k = known_period;
    ring_locked = 0;    /* a new take: the ring as it is now (open gate may have changed it) */
    if (k && w0 == known_w0 && w1 == known_w1
        && (k < 30000u ? probe_fast(k, QUICK50, 6u) : probe_period(k, k == 40000u ? 25u : 24u, 16u, 2500u))) return 1;
    known_period = 0;
#define P24 probe_period(41708u, 24u, 16u, 4500u)
#define P25 probe_period(40000u, 25u, 16u, 2500u)
#define P50 probe_fast(20000u, 50u, 16u)
#define P60 probe_fast(16683u, 60u, 16u)
    int ok;
    if (w0 == 1u && w1 == 4u) ok = P24 || P25 || P50 || P60;
    else if (w0 == 1u && w1 == 3u) ok = P25 || P24 || P50 || P60;
    else if (w0 == 1u && w1 == 1u) ok = P50 || P60 || P25 || P24;
    else ok = P60 || P50 || P25 || P24;
#undef P24
#undef P25
#undef P50
#undef P60
    if (!ok) return 0;
    known_period = crm_period_us; known_w0 = w0; known_w1 = w1;
    return 1;
}

/* Canon's LV divider "Uni" (a byte): LV and the RAW ring run at fps / Uni. Standby: Low res.
 * sets it to 2 at 50p / 59.94p (4 at 100p / 119.88p) until Canon's own REC starts, which a RAW
 * take never does; a shutter slower than one frame raises it too. The rate probe would only
 * fail after seconds, or pass at 25p with every 2nd frame: refused before it, with the reason. */
const char *crm_lv_slowed(const char **last)
{
    uint32_t uni = crm_rd8(CRM_LV_UNI), col = crm_rd(CRM_RATE_COLUMN), low_res = crm_rd8(CRM_LOW_RES_SETTING);
    if (uni == 1u) return 0;
    crm_note("LV divider %d, Standby: Low res. %d, rate column %d", (int)uni, (int)low_res, (int)col);
    /* rate columns 0 59.94p, 1 50p, 10 119.88p, 11 100p: the ones Low res. slows */
    if (low_res && (col <= 1u || col == 10u || col == 11u))
    {
        *last = "Low res. ON";
        return "RAW: Standby: Low res. is ON\nSet it OFF for 50p/59.94p RAW";
    }
    if (!uni)
    {
        *last = "Live view not ready";
        return "RAW: live view not ready\nTry again";
    }
    *last = "Too dark";
    return "RAW: too dark, live view slowed\n(shutter slower than 1/fps)\nFaster shutter or more light";
}
