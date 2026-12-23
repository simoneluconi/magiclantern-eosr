/* Canon's encoder manager (AlgsMgr), used as Canon's own stills code uses it: lossy CRX (codec
 * 13) on encoder slot 22. Per frame: the manager idle and in still mode, the output pool lease
 * 0x410C added to the manager from inside Canon's encoder task, one job posted, its result
 * checked in Canon's completion callback, copied out by the take, then the output handle and
 * the pool lease handed back. Any doubt leaves the job's context to Canon until power-off.
 * Port of Lucian Paraian's R6 RAW recorder (GPL). */
#include <dryos.h>
#include "crmraw.h"

/* encoder driver and manager layout */
#define DRV_BASE            8u
#define DRV_BYTES           12u
#define DRV_MODE            0x10u
#define DRV_CURSOR          0x14u
#define DRV_COUNT           0x18u
#define DRV_SDRAM           0x1Cu
#define DRV_TABLE           0x28u
#define MGR_TASK            4u
#define MGR_STATE           12u
#define MGR_MODE            0x30u
#define MGR_HOOK_CBR        0xDCu       /* the encoder-task hook (CRM_F_ENC_HOOK_SET) */
#define MGR_HOOK_CTX        0xE0u
#define MGR_WORK            0xE8u
#define MGR_WORK_BYTES      0xECu
#define MGR_NODES           0x10Cu      /* output pool node list head */
#define MGR_HANDLES         0x114u      /* handle list head */
#define MGR_JOBS            0x11Cu      /* job list head */
#define MGR_POOL_BUSY       0x180u
#define MGR_POOL_COUNT      0x184u
#define MGR_BUSY            0x194u
#define MGR_SLOT_INIT       0x19Cu      /* 28 words */
#define MGR_GATE            0x20Cu
#define MGR_PENDING         0x284u
#define MGR_ERROR           0x28Cu
#define MGR_BYTES           0x380u
#define MGR_OUT_SIZES       0x130u      /* 3 words: output buffer sizes, cached by the first pool ever added */
#define SLOT_BYTES          0x1D0u
#define SLOTS               28u
#define WORKSPACE           131072u     /* encoder workspace */
#define WORK_COLD           0x3320u     /* workspace cursor with no slot set up */
#define WORK_SLOT22         13696u      /* what slot 22 takes */
#define MODE_STILL          0x1001u
#define HEAP_RESERVE        CRM_HEAP_RESERVE

static inline uint32_t phys(uint32_t p) { return p & 0x3FFFFFFFu; }
static inline uint32_t load(uint32_t a) { return crm_rd(phys(a) + CRM_UNCACHED); }
static int in_ram(uint32_t p, uint32_t n) { return n && p >= 0x1000u && p < 0x80000000u && n <= 0x80000000u - p && !((p ^ (p + n - 1)) & 0x40000000u); }
static int mapped(const struct crm_mmu *m, uint32_t a, uint32_t n) { return in_ram(a, n) && crm_range(m, phys(a) + CRM_UNCACHED, n); }

/* ---- the manager's state ---- */
struct enc_slot { uint32_t width, height, bits, encoding, ct, started, hold, initialised; };
struct enc_state
{
    uint32_t driver, global_mode, mode, base, bytes, cursor, table, count;
    uint32_t manager, manager_mode, manager_work, manager_bytes;
    uint32_t handles_next, handles_prev, jobs_next, jobs_prev;
    struct enc_slot slots[SLOTS];
};

static const char *owner_shape(const struct enc_state *s)
{
    if (!in_ram(s->driver, 0x60) || !in_ram(s->manager, MGR_BYTES)) return "encoder contexts absent";
    if ((s->mode != MODE_STILL && s->mode != 0x2000u) || s->mode != s->global_mode || s->manager_mode != s->mode) return "encoder modes differ";
    if (s->count != SLOTS || s->bytes != WORKSPACE || !in_ram(s->base, s->bytes) || phys(s->base) != phys(s->driver)) return "workspace shape differs";
    uint32_t base = phys(s->base), table = phys(s->table), cursor = phys(s->cursor);
    if (table != base + 0x60 || cursor < table + SLOTS * SLOT_BYTES || cursor > base + s->bytes
        || phys(s->manager_work) != base || s->manager_bytes != s->bytes) return "workspace bounds differ";
    return 0;
}

static const char *read_state(struct enc_state *s)
{
    struct crm_mmu m;
    memset(s, 0, sizeof(*s));
    if (crm_tables(&m)) return "MMU tables";
    if (!mapped(&m, CRM_ENC_DRIVER, 12) || !mapped(&m, CRM_ENC_MANAGER, 4)) return "encoder globals unmapped";
    s->driver = load(CRM_ENC_DRIVER); s->global_mode = load(CRM_ENC_DRIVER + 8); s->manager = load(CRM_ENC_MANAGER);
    if ((s->driver & 3) || (s->manager & 3) || !mapped(&m, s->driver, 0x60) || !mapped(&m, s->manager, MGR_BYTES)) return "encoder contexts unavailable";
    uint32_t d = s->driver, g = s->manager;
    s->mode = load(d + DRV_MODE); s->base = load(d + DRV_BASE); s->bytes = load(d + DRV_BYTES); s->cursor = load(d + DRV_CURSOR);
    s->table = load(d + DRV_TABLE); s->count = (load(d + DRV_COUNT) >> 16) & 255;
    s->manager_mode = load(g + MGR_MODE); s->manager_work = load(g + MGR_WORK); s->manager_bytes = load(g + MGR_WORK_BYTES);
    s->handles_next = load(g + MGR_HANDLES); s->handles_prev = load(g + MGR_HANDLES + 4);
    s->jobs_next = load(g + MGR_JOBS); s->jobs_prev = load(g + MGR_JOBS + 4);
    const char *e = owner_shape(s);
    if (e) return e;
    if (!mapped(&m, s->table, SLOTS * SLOT_BYTES)) return "slot table unmapped";
    for (uint32_t i = 0; i < SLOTS; i++)
    {
        uint32_t p = s->table + i * SLOT_BYTES;
        struct enc_slot *t = &s->slots[i];
        t->width = load(p + 0x118); t->height = load(p + 0x11C); t->bits = load(p + 0x128) & 255;
        t->ct = load(p + 0x144); t->encoding = load(p + 0x14C); t->started = load(p + 0x180); t->hold = load(p + 0x1B8);
        t->initialised = load(g + MGR_SLOT_INIT + 4 * i);
    }
    asm volatile("dmb sy" ::: "memory");
    if (load(CRM_ENC_DRIVER) != s->driver || load(CRM_ENC_MANAGER) != s->manager || load(d + DRV_CURSOR) != s->cursor)
        return "encoder metadata changed";
    return 0;
}

/* the manager idle: state object as Canon's, gate as expected, nothing pending */
static int ready_gate(uint32_t manager, uint32_t gate)
{
    if (!crm_normal(CRM_ENC_MANAGER, 4) || crm_rd(CRM_ENC_MANAGER) != manager || !crm_normal(manager, MGR_BYTES)
        || crm_rd(manager) != CRM_ENC_MANAGER_SIG) return 0;
    uint32_t p = crm_rd(manager + MGR_STATE);
    if (!crm_normal(p, 32)) return 0;
    return crm_rd(p) == CRM_ENC_STATE_SIG && !crm_rd(p + 8) && crm_rd(p + 12) == CRM_ENC_STATE_W12 && crm_rd(p + 16) == CRM_ENC_STATE_W16
        && crm_rd(p + 20) == 12 && crm_rd(p + 24) == 3 && crm_rd(p + 28) == 1
        && crm_rd(manager + MGR_GATE) == gate && !crm_rd(manager + MGR_ERROR) && !crm_rd(manager + MGR_BUSY);
}
static int ready(uint32_t manager) { return ready_gate(manager, 0); }

/* 0 idle, else 1 not ready, 2 / 4 handle list, 8 job list */
static uint32_t busy(const struct enc_state *s)
{
    return (ready(s->manager) ? 0u : 1u) | (s->handles_next != s->manager + MGR_HANDLES ? 2u : 0u)
         | (s->handles_prev != s->manager + MGR_HANDLES ? 4u : 0u)
         | (s->jobs_next != s->manager + MGR_JOBS || s->jobs_prev != s->manager + MGR_JOBS ? 8u : 0u);
}

/* Canon calls the release callback before it unlinks the handle: the next frame may find the
 * manager still busy for a moment. */
#define IDLE_WAIT_MS 200u
static const char *wait_idle(struct enc_state *s)
{
    uint32_t start = crm_ms();
    const char *reason;
    while (!(reason = read_state(s)) && busy(s) && crm_ms() - start < IDLE_WAIT_MS) crm_pause();
    return reason;
}

/* Slot 22 cold (no slot set up yet) or warm from our own jobs at this size: 1 cold, 2 warm. */
uint32_t crm_enc_jobs;
static struct enc_state initial, seen;
static int shape(const struct enc_state *s, uint32_t round, const struct crm_geom *g)
{
    if (owner_shape(s)) return 0;
    if (round && (s->driver != initial.driver || s->manager != initial.manager || s->base != initial.base
                  || s->table != initial.table || s->bytes != initial.bytes)) return 0;
    int cold = 1;
    for (uint32_t i = 0; i < SLOTS; i++)
    {
        const struct enc_slot *v = &s->slots[i];
        if (v->width || v->height || v->bits || v->encoding || v->ct || v->started || v->hold || v->initialised)
        {
            cold = 0;
            if (i != CRM_ENC_SLOT || !round) return 0;
        }
    }
    if (cold) return phys(s->cursor) == phys(s->base) + WORK_COLD ? 1 : 0;
    const struct enc_slot *v = &s->slots[CRM_ENC_SLOT];
    /* +0x180 counts the jobs started on the slot: exactly ours */
    if (v->width != g->width || v->height != g->height || v->bits != 12 || v->encoding != 5 || v->ct != 3
        || v->started != round || v->hold > 1 || v->initialised != 1) return 0;
    return phys(s->cursor) == phys(s->base) + WORK_COLD + WORK_SLOT22 ? 2 : 0;
}

/* Canon's output buffer check, done before the first job of a take (Canon itself compares only
 * once slot 22 is set up, so an oversize first job would not be refused). The manager cuts each
 * pool half into buffers of three sizes (E035CBFE) and caches them at +0x130 with the first pool
 * ever added; a job needs three sizes from its uncompressed bytes per tile and margin (E035C67A).
 * Same integer steps as the ROM; one tile, margin 200 (crm_job). */
static uint32_t c16m16(uint32_t x) { return ((x + 15u) & ~15u) - 16u; }
static void out_sizes(uint32_t half, uint32_t s[3])
{
    uint32_t r = half >> 8, a = r * 45u / 75u, b = r * 20u / 75u, c = r * 10u / 75u;
    s[0] = (a >= 6u ? c16m16(a / 6u) : a / 6u) << 8;
    s[1] = (b >= 6u ? c16m16(b / 6u) : b / 6u) << 8;
    s[2] = (c >= 9u ? c16m16(c / 9u) : c / 9u) << 8;
}
/* Two checks (on the camera, 5248x2144 was refused at its first job): at submit the whole job's bytes, with the margin
 * forced to 200 while the manager holds one pool node (E035E6EE -> E035C67A, 5th arg 0, node
 * search E0361870); on later jobs the bytes per tile with the job's margin (E035FBA8 -> E035F402). */
static void out_needed_submit(uint32_t bytes, uint32_t margin, uint32_t q[3])
{
    uint32_t e = (bytes >> 2) * margin / 100u, a = e * 45u / 75u, b = e * 20u / 75u, c = e * 10u / 75u;
    q[0] = a >= 3u ? c16m16(a / 3u) : a / 3u;
    q[1] = b >= 3u ? c16m16(b / 3u) : b / 3u;
    q[2] = c >= 4u ? (((c >> 2) + 15u) & ~15u) - 16u : c >> 2;
}
static void out_needed_tile(uint32_t bytes, uint32_t margin, uint32_t q[3])
{
    uint32_t r = bytes >> 2, e = r * margin / 100u;
    uint32_t a = e * 42u / 68u, b = e * 16u / 68u, c = (120u * r / 100u) * 10u / 68u;
    q[0] = a >= 3u ? c16m16(a / 3u) : a / 3u;
    q[1] = b >= 3u ? c16m16(b / 3u) : b / 3u;
    q[2] = c >= 4u ? (((c >> 2) + 15u) & ~15u) - 16u : c >> 2;
}
static void out_needed(const struct crm_geom *g, uint32_t margin, uint32_t q[3])
{
    uint32_t bytes = g->width * g->height * 12u / 8u, a[3], b[3];
    out_needed_submit(bytes, 200u, a);      /* one pool node: Canon forces 200 */
    out_needed_tile(bytes, margin, b);      /* one tile */
    for (int i = 0; i < 3; i++) q[i] = a[i] > b[i] ? a[i] : b[i];
}
static uint32_t size_noted;
static const char *size_check(uint32_t manager, const struct crm_geom *g)
{
    uint32_t have[3], model[3], need[3];
    out_sizes(CRM_POOL_HALF, model);
    for (int i = 0; i < 3; i++) have[i] = load(manager + MGR_OUT_SIZES + 4u * i);
    int cached = have[0] || have[1] || have[2];
    if (!cached) memcpy(have, model, sizeof(have));
    out_needed(g, 200u, need);
    if (size_noted != g->width * 65536u + g->height)
    {
        size_noted = g->width * 65536u + g->height;
        crm_note("encoder sizes %ux%u: Canon %s %u/%u/%u, model %u/%u/%u, needs %u/%u/%u", g->width, g->height,
                 cached ? "cached" : "not cached", have[0], have[1], have[2], model[0], model[1], model[2], need[0], need[1], need[2]);
    }
    for (int i = 0; i < 3; i++) if (need[i] > have[i]) return "frame size too large for the encoder buffers";
    return 0;
}

int crm_enc_heap_ok(uint32_t reserve)
{
    int free_bytes, largest;
    return crm_heap_free(&free_bytes, &largest) && (uint32_t)free_bytes >= reserve;
}

/* Before a frame: the manager idle, in still mode, and slot 22 reusable. */
const char *crm_enc_check(const struct crm_geom *g, uint32_t *manager)
{
    const char *reason = wait_idle(&seen);
    if (reason) return reason;
    const struct enc_state *s = &seen;
    if (!ready(s->manager)) return "encoder state is not idle";
    if (s->mode != MODE_STILL || busy(s)) return "native manager not idle in still mode";
    if (load(s->driver + DRV_SDRAM) != 1) return "SDRAM mode changed";
    if ((reason = size_check(s->manager, g))) return reason;
    if (!shape(s, crm_enc_jobs, g)) return "encoder reuse state refused";
    if (!crm_enc_jobs) initial = *s;
    if (s->bytes - WORK_COLD < WORK_SLOT22) return "workspace layout changed";
    if (!crm_enc_heap_ok(HEAP_RESERVE)) return "Canon heap low";
    *manager = s->manager;
    return 0;
}

/* nothing changed since crm_enc_check */
static const char *recheck(void)
{
    struct enc_state now;
    if (!crm_enc_heap_ok(HEAP_RESERVE + 131072u)) return "native metadata reserve unavailable";
    if (read_state(&now) || memcmp(&now, &seen, sizeof(now)) || !crm_build_guards()) return "encoder metadata or ring bounds changed";
    return 0;
}

/* ---- Canon's heap and task events ---- */
static struct crm_ctx *submitting;      /* set by the take task around crm_submit only */
static int submit_allocs;

static void *canon_alloc(uint32_t n)
{
    if (!n || n > 4096 || !crm_normal(CRM_ENC_HEAP, 8)) return 0;
    uint32_t heap = crm_rd(CRM_ENC_HEAP);
    if (!crm_normal(heap, 0x60)) return 0;
    void *p = ((void *(*)(uint32_t, uint32_t))(CRM_F_HEAP_ALLOC | 1u))(heap, n);
    if (p && !crm_atomic_ok((uint32_t)(uintptr_t)p, n)) return 0;   /* kept by Canon's heap: never handed out */
    /* the job envelope is the first allocation of a submit: its result array is what the callback gets */
    if (p && submitting && ++submit_allocs == 1 && n == sizeof(struct crm_job) && crm_ptr_ok(p, n))
    {
        submitting->job_cpu = (uint32_t)(uintptr_t)p;
        submitting->mail.expected_result = (uint32_t)(uintptr_t)p + CRM_JOB_RESULT_AT;
    }
    return p;
}
static void canon_free(void *p) { ((void (*)(void *))(CRM_F_HEAP_FREE | 1u))(p); }

#define POST_BAD_ARGS       0x1001
#define POST_TASK_CHANGED   0x1003
#define POST_NO_PACKET      0x1005
#define QUEUE_FULL          13

/* Posts event 1 (encoder hook), 2 (job) or 4 (handle release) to the encoder task's queue. */
static int post(uint32_t manager, uint32_t event, void *payload, uint32_t bytes)
{
    if (!((event == 2 && bytes == sizeof(struct crm_job)) || (event == 4 && bytes == sizeof(struct crm_release_msg)) || (event == 1 && bytes == 8))
        || !crm_normal(manager, 8) || !crm_normal((uint32_t)(uintptr_t)payload, bytes)) return POST_BAD_ARGS;
    uint32_t task = crm_rd(manager + MGR_TASK);
    if (!crm_normal(task, 20) || crm_rd(task) != CRM_ENC_TASK_SIG) return POST_TASK_CHANGED;
    uint32_t queue = crm_rd(task + 16);
    if (!queue || (queue & 1u)) return POST_TASK_CHANGED;
    if (event == 2 && !ready(manager)) return POST_TASK_CHANGED;
    struct crm_packet *packet = ((struct crm_packet *(*)(void))(CRM_F_PACKET_GET | 1u))();
    if (!packet) return POST_NO_PACKET;
    if (!crm_atomic_ok((uint32_t)(uintptr_t)packet, sizeof(*packet))) return CRM_POST_AMBIGUOUS;
    uintptr_t p = (uintptr_t)packet, j = (uintptr_t)payload;
    if (p < j + bytes && j < p + sizeof(*packet)) return CRM_POST_AMBIGUOUS;
    *packet = (struct crm_packet){ manager, event, (uint32_t)j, bytes };
    int status = ((int (*)(uint32_t, void *))(CRM_F_QUEUE_POST | 1u))(queue, packet);
    if (!status) return 0;
    if (status == QUEUE_FULL) { ((void (*)(void *))(CRM_F_PACKET_PUT | 1u))(packet); return status; }
    return CRM_POST_AMBIGUOUS;
}

/* ---- output pool lease (0x410C) ---- */
enum { PH_IDLE, PH_REQUESTED, PH_GRANTED, PH_RETURNING, PH_RETURNED, PH_REFUSED, PH_IN_CALLBACK };
enum { POOL_IDLE, POOL_ASKED, POOL_ADDING, POOL_ADDED, POOL_REFUSED };

static int ctx_ok(struct crm_ctx *c)
{
    return crm_normal((uint32_t)(uintptr_t)c, sizeof(*c)) && c->mail.magic == CRM_MAIL_MAGIC && c->mail.self == (uint32_t)(uintptr_t)c;
}

/* the resource broker's 15 rows for the pool resources, all idle */
static int broker_clear(void)
{
    if (!crm_normal(CRM_ENC_BROKER, 4)) return 0;
    uint32_t b = crm_rd(CRM_ENC_BROKER);
    if (!crm_normal(b, 0x1F8)) return 0;
    if (crm_rd(b) || crm_rd(b + 4) || crm_rd(b + 8) || crm_rd(b + 0x1C4) || crm_rd(b + 0x1E0)) return 0;
    for (uint32_t i = 0; i < 15; i++)
    {
        uint32_t at = b + 12 + 24 * i, id = i < 12 ? 0x4108u + i : 0x4116u + i - 12;
        if (crm_rd(at) != id || crm_rd(at + 8) || crm_rd(at + 12) || crm_rd(at + 16) || crm_rd(at + 20)) return 0;
    }
    return 1;
}

/* the pool's ROM row (its blocks contiguous, one per half with the big pool), its DMA client on
 * bank 4, its blocks ours when owned, the stock pool's block 162 and its neighbours free. With
 * waiters_ok Canon may be waiting for them: the lease must still go back then, or the waiter
 * waits for good (as the source lease did, issue #14). */
static int pool_resource_ex(int owned, int waiters_ok)
{
    struct crm_res t;
    static const uint32_t blocks[CRM_POOL_BLOCKS] = CRM_POOL_BLOCK_IDS;
    const uint32_t block_bytes = CRM_POOL_BYTES / CRM_POOL_BLOCKS;
    if (!crm_res_tables(&t)) return 0;
    if (crm_rd(CRM_POOL_ROW) != CRM_POOL_LEASE || crm_rd(CRM_POOL_ROW + 4) != CRM_POOL_BLOCKS) return 0;
    for (uint32_t k = 0; k < CRM_POOL_BLOCKS; k++)
    {
        if (crm_rd(CRM_POOL_ROW + 16 + 24 * k) != CRM_POOL_LOW + k * block_bytes || crm_rd(CRM_POOL_ROW + 20 + 24 * k) != CRM_POOL_BANK
            || crm_rd(CRM_POOL_ROW + 24 + 24 * k) != block_bytes
            || *(const volatile uint16_t *)(uintptr_t)(CRM_POOL_ROW + 128 + 2 * k) != blocks[k]) return 0;
        if (crm_res_owned(blocks[k]) != (uint32_t)(owned != 0) || (!waiters_ok && !crm_res_idle(&t, blocks[k]))) return 0;
    }
    const volatile uint8_t *reg = (const volatile uint8_t *)CRM_MEMIF;
    if (reg[0] == 255 || reg[CRM_MEMIF_POOL] != 1 || reg[CRM_MEMIF_BANK + CRM_MEMIF_POOL] != 1
        || crm_byte_unc(CRM_MEMIF + CRM_MEMIF_BANK + CRM_MEMIF_POOL) != 1) return 0;
    for (uint32_t i = 97; i <= 101; i++) if (reg[3 * CRM_MEMIF_BANK + i] != 1) return 0;
    static const uint32_t ids[] = { 47, 102, 106, 142, 163, 228, 162 };
    for (uint32_t i = 0; i < CRM_COUNT(ids); i++)
    {
        int ours = CRM_POOL_BLOCKS == 1 && ids[i] == blocks[0] && owned;
        if (crm_res_owned(ids[i]) != (uint32_t)ours || (!waiters_ok && !crm_res_idle(&t, ids[i]))) return 0;
    }
    return 1;
}
static int pool_resource_ok(int owned) { return pool_resource_ex(owned, 0); }

/* Canon caches the output buffer sizes with the first pool it is given in a boot (empty at
 * boot, T0). With the big pool they are ours: put them back to empty once the pool is gone, so
 * a later pool of Canon's (stills) is cut by its own size again. */
static void pool_sizes_forget(uint32_t m)
{
#ifdef CRM_BIG_POOL
    uint32_t s[3];
    out_sizes(CRM_POOL_HALF, s);
    uint32_t a = m + MGR_OUT_SIZES;
    if (crm_rd(m + MGR_POOL_COUNT) || crm_rd(m + MGR_POOL_BUSY) || crm_rd(m + MGR_NODES) != m + MGR_NODES) return;
    if (crm_rd(a) != s[0] || crm_rd(a + 4) != s[1] || crm_rd(a + 8) != s[2]) return;
    for (uint32_t i = 0; i < 3; i++) *(volatile uint32_t *)(uintptr_t)(phys(a + 4 * i) + CRM_UNCACHED) = 0;
    for (uint32_t i = 0; i < 3; i++) *(volatile uint32_t *)(uintptr_t)(a + 4 * i) = 0;   /* and the cached view */
#else
    (void)m;
#endif
}

int crm_enc_pool_owned(struct crm_ctx *c)
{
    return __atomic_load_n(&c->lease_phase, __ATOMIC_ACQUIRE) == PH_GRANTED && __atomic_load_n(&c->lease_info, __ATOMIC_RELAXED) == CRM_POOL_ROW;
}

static void pool_granted(struct crm_ctx *c, uint32_t info)
{
    if (!ctx_ok(c)) return;
    uint32_t want = PH_REQUESTED;
    if (!__atomic_compare_exchange_n(&c->lease_phase, &want, PH_IN_CALLBACK, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&c->lease_info, info, __ATOMIC_RELAXED);
    want = PH_IN_CALLBACK;
    (void)__atomic_compare_exchange_n(&c->lease_phase, &want, info == CRM_POOL_ROW ? PH_GRANTED : PH_REFUSED, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}
static void pool_returned(struct crm_ctx *c)
{
    if (!ctx_ok(c)) return;
    uint32_t want = PH_RETURNING;
    (void)__atomic_compare_exchange_n(&c->lease_phase, &want, PH_RETURNED, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

#define STAGE(n) __atomic_store_n(&c->pool_gate, (n), __ATOMIC_RELAXED)
/* the two halves added to the manager exactly as Canon adds them, with 41 empty buffers each */
static int pool_ok(struct crm_ctx *c, uint32_t gate)
{
    uint32_t m = c->manager, node = __atomic_load_n(&c->pool_node, __ATOMIC_RELAXED);
    STAGE(101); if (!crm_enc_pool_owned(c) || !ready_gate(m, gate)) return 0;
    STAGE(102); if (!broker_clear()) return 0;
    STAGE(103); if (!pool_resource_ex(1, 1)) return 0;
    STAGE(104);
    if (!crm_normal(node, 88) || crm_rd(m + MGR_NODES) != node || crm_rd(m + MGR_NODES + 4) != node
        || crm_rd(node) != m + MGR_NODES || crm_rd(node + 4) != m + MGR_NODES) return 0;
    STAGE(105);
    if (crm_rd(m + MGR_POOL_BUSY) || crm_rd(m + MGR_POOL_COUNT) != 1 || crm_rd(m + MGR_PENDING)
        || crm_rd(m + MGR_HANDLES + 4) != m + MGR_HANDLES || crm_rd(m + MGR_JOBS + 4) != m + MGR_JOBS) return 0;
    STAGE(106);
    if (crm_rd(node + 8) != 1 || crm_rd(node + 12) || crm_rd(node + 16) != CRM_POOL_LOW || crm_rd(node + 20) != CRM_POOL_BANK
        || crm_rd(node + 24) != CRM_POOL_LOW + CRM_POOL_HALF || crm_rd(node + 28) != CRM_POOL_BANK || crm_rd(node + 32) != CRM_POOL_HALF
        || crm_rd(node + 0x34) != 40 || crm_rd(node + 0x3C) != 40 || crm_rd(node + 0x48)) return 0;
    STAGE(107); if (!crm_rd(node + 36) || crm_rd(node + 36) != crm_rd(node + 40)) return 0;
    uint32_t table = crm_rd(node + 0x38), returned = crm_rd(node + 0x40);
    STAGE(108); if (!crm_normal(table, 41 * 24) || !crm_normal(returned, 41 * 24)) return 0;
    for (uint32_t i = 0; i < 41; i++)
    {
        uint32_t at = table + 24 * i, lo = crm_rd(at), n = crm_rd(at + 16), back = returned + 24 * i;
        STAGE(1000 + i);
        if (crm_rd(at + 4) != CRM_POOL_BANK || crm_rd(at + 8) != lo || crm_rd(at + 12) != CRM_POOL_BANK || !n || lo < CRM_POOL_LOW
            || lo - CRM_POOL_LOW >= CRM_POOL_BYTES || n > CRM_POOL_BYTES - (lo - CRM_POOL_LOW)) return 0;
        STAGE(2000 + i); if (crm_rd(back) != lo || crm_rd(back + 4) != CRM_POOL_BANK) return 0;
        STAGE(3000 + i); if (crm_rd(back + 8) || crm_rd(back + 12) || crm_rd(back + 16) || crm_rd(back + 20)) return 0;
    }
    STAGE(200);
    return 1;
}

/* Runs in Canon's encoder task (hook event 1) on core 0: adds the two pool halves. */
static void pool_add_in_task(struct crm_ctx *c, uint32_t unused1, uint32_t unused2)
{
    (void)unused1; (void)unused2;
    if (!ctx_ok(c)) return;
    uint32_t want = POOL_ASKED;
    if (!__atomic_compare_exchange_n(&c->pool_phase, &want, POOL_ADDING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    STAGE(1);
    uint32_t sp, core, m = c->manager, attr[15] = { 0 };
    asm volatile("mov %0, sp" : "=r"(sp));
    asm volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(core));
    if (!crm_normal(m, MGR_BYTES)) goto refused;
    uint32_t task = crm_rd(m + MGR_TASK);
    if ((core & 255u) || !crm_normal(task, 24) || crm_rd(task) != CRM_ENC_TASK_SIG || !crm_enc_pool_owned(c) || !ready_gate(m, 1)) goto refused;
    STAGE(2);
    if (((int (*)(int, void *))(CRM_F_TASK_ATTR | 1u))(-1, attr)) goto refused;
    STAGE(3);
    /* this is Canon's encoder task, with at least 2 KiB of its stack left */
    if (attr[3] != CRM_ENC_TASK_ENTRY || attr[4] != task || !crm_normal(attr[7], attr[8]) || sp < attr[7] || sp - attr[7] < 2048
        || sp - attr[7] >= attr[8]) goto refused;
    STAGE(4);
    if (!broker_clear() || !pool_resource_ex(1, 1) || crm_rd(m + MGR_POOL_BUSY) || crm_rd(m + MGR_POOL_COUNT)
        || crm_rd(m + MGR_NODES) != m + MGR_NODES || crm_rd(m + MGR_NODES + 4) != m + MGR_NODES || crm_rd(m + MGR_PENDING)) goto refused;
    typedef uint32_t (*add_fn)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    add_fn add = (add_fn)(CRM_F_POOL_ADD | 1u);
    STAGE(5);
    if (__atomic_load_n(&c->pool_phase, __ATOMIC_ACQUIRE) != POOL_ADDING) goto refused;
    c->pool_status[0] = add(m, 0, CRM_POOL_LOW, CRM_POOL_BANK, CRM_POOL_HALF, 0, 0, 0);
    if (c->pool_status[0] || __atomic_load_n(&c->pool_phase, __ATOMIC_ACQUIRE) != POOL_ADDING) goto refused;
    STAGE(6);
    c->pool_status[1] = add(m, 0, CRM_POOL_LOW + CRM_POOL_HALF, CRM_POOL_BANK, CRM_POOL_HALF, 0, 0, 0);
    if (c->pool_status[1] || __atomic_load_n(&c->pool_phase, __ATOMIC_ACQUIRE) != POOL_ADDING) goto refused;
    __atomic_store_n(&c->pool_node, crm_rd(m + MGR_NODES + 4), __ATOMIC_RELAXED);
    STAGE(7);
    if (!pool_ok(c, 1)) goto refused;
    want = POOL_ADDING;
    (void)__atomic_compare_exchange_n(&c->pool_phase, &want, POOL_ADDED, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
    return;
refused:
    __atomic_store_n(&c->pool_phase, POOL_REFUSED, __ATOMIC_RELEASE);
}
#undef STAGE

/* Waits on Canon's tasks poll with crm_pause(): a 1 ms timer nap at 50p / 59.94p (DryOS's own
 * sleep rounds to its 10 ms tick, more than half a 59.94p frame), the plain sleep otherwise. */
static int wait_word(uint32_t *p, uint32_t value, uint32_t failed)
{
    uint32_t start = crm_ms();
    for (;;)
    {
        uint32_t n = __atomic_load_n(p, __ATOMIC_ACQUIRE);
        if (n == value) return 1;
        if (n == failed || crm_ms() - start >= CRM_WAIT_MS) return 0;
        crm_pause();
    }
}

static int ready_wait(uint32_t m)
{
    uint32_t start = crm_ms();
    while (!ready(m))
    {
        if (crm_ms() - start >= CRM_WAIT_MS) return 0;
        crm_pause();
    }
    return 1;
}

/* The manager idle, its hook free, no pool: reads only, nothing asked of Canon yet. */
static int crm_enc_idle(uint32_t m)
{
    return ready(m) && broker_clear() && pool_resource_ok(0) && !crm_rd(m + MGR_HOOK_CBR) && !crm_rd(m + MGR_HOOK_CTX)
        && !crm_rd(m + MGR_POOL_BUSY) && !crm_rd(m + MGR_POOL_COUNT) && !crm_rd(m + MGR_PENDING)
        && crm_rd(m + MGR_NODES) == m + MGR_NODES && crm_rd(m + MGR_NODES + 4) == m + MGR_NODES;
}

/* Lease the pool, then have Canon's encoder task add it to the manager (crm_enc_idle first). */
static int crm_enc_prepare(struct crm_ctx *c)
{
    uint32_t m = c->manager;
    __atomic_store_n(&c->lease_phase, PH_REQUESTED, __ATOMIC_RELEASE);
    crm_lease_get(CRM_POOL_LEASE, (void *)pool_granted, c);
    if (!wait_word(&c->lease_phase, PH_GRANTED, PH_REFUSED) || !crm_enc_pool_owned(c)) return 0;
    if (!ready(m) || !broker_clear() || !pool_resource_ex(1, 1) || crm_rd(m + MGR_HOOK_CBR) || crm_rd(m + MGR_HOOK_CTX)) return 0;
    __atomic_store_n(&c->pool_phase, POOL_ASKED, __ATOMIC_RELEASE);
    ((void (*)(void *, void *))(CRM_F_ENC_HOOK_SET | 1u))((void *)pool_add_in_task, c);
    if (crm_rd(m + MGR_HOOK_CBR) != (uint32_t)(uintptr_t)pool_add_in_task || crm_rd(m + MGR_HOOK_CTX) != (uint32_t)(uintptr_t)c) return 0;
    uint32_t *message = canon_alloc(8);
    if (!message) return 0;
    message[0] = message[1] = 0xFFFFFFFFu;
    c->trigger_status = (uint32_t)post(m, 1, message, 8);
    if (c->trigger_status)
    {
        if ((int)c->trigger_status != CRM_POST_AMBIGUOUS) canon_free(message);
        return 0;
    }
    if (!wait_word(&c->pool_phase, POOL_ADDED, POOL_REFUSED) || !ready_wait(m)) return 0;
    if (!pool_ok(c, 0) || crm_rd(m + MGR_HOOK_CBR) != (uint32_t)(uintptr_t)pool_add_in_task
        || crm_rd(m + MGR_HOOK_CTX) != (uint32_t)(uintptr_t)c) return 0;
    ((void (*)(void))(CRM_F_ENC_HOOK_CLR | 1u))();
    return !crm_rd(m + MGR_HOOK_CBR) && !crm_rd(m + MGR_HOOK_CTX) && pool_ok(c, 0);
}

/* After the handle release: the manager idle again, then the lease back. */
static int pool_release(struct crm_ctx *c)
{
    uint32_t m = c->manager, start = crm_ms();
    for (;;)
    {
        if (ready(m) && crm_rd(m + MGR_NODES) == m + MGR_NODES && crm_rd(m + MGR_NODES + 4) == m + MGR_NODES && !crm_rd(m + MGR_POOL_BUSY)
            && !crm_rd(m + MGR_POOL_COUNT) && crm_rd(m + MGR_HANDLES + 4) == m + MGR_HANDLES && crm_rd(m + MGR_JOBS + 4) == m + MGR_JOBS) break;
        if (crm_ms() - start >= CRM_WAIT_MS) return 0;
        crm_pause();
    }
    if (!crm_enc_pool_owned(c) || !broker_clear() || !pool_resource_ex(1, 1) || crm_rd(m + MGR_PENDING)) return 0;
    /* with Canon waiting, the blocks may be the waiter's as soon as they are back */
    int waited = !pool_resource_ok(1);
    __atomic_store_n(&c->lease_phase, PH_RETURNING, __ATOMIC_RELEASE);
    crm_lease_put(CRM_POOL_ROW, (void *)pool_returned, c);
    if (!wait_word(&c->lease_phase, PH_RETURNED, PH_REFUSED) || (!waited && !pool_resource_ok(0))) return 0;
    pool_sizes_forget(m);
    return 1;
}

/* ---- the job ---- */
static struct semaphore *done_sem;      /* 50p: given by the completion callback */

void crm_enc_quarantine(struct crm_ctx *c)
{
    __atomic_store_n(&c->pool_phase, POOL_REFUSED, __ATOMIC_RELEASE);
    __atomic_store_n(&c->lease_phase, PH_REFUSED, __ATOMIC_RELEASE);
    crm_mail_event(&c->mail, CRM_EV_FAILURE, c->mail.cookie);
}

static int op_post(struct crm_job *job, uint32_t n)
{
    if (!crm_src_held() || !pool_ok(submitting, 0)) return POST_TASK_CHANGED;
    return post(submitting->manager, 2, job, n);
}
static int op_arm(void *v)
{
    struct crm_ctx *c = v;
    if (!crm_ptr_ok((const void *)(uintptr_t)c->mail.expected_result, 4)) return 0;
    crm_mail_event(&c->mail, CRM_EV_ACCEPTED, c->mail.cookie);
    return crm_mail_state(&c->mail) == CRM_SUBMITTED;
}
static int op_seen(void *v) { return __atomic_load_n(&((struct crm_ctx *)v)->mail.callback_seen, __ATOMIC_ACQUIRE) != 0; }
static void op_quarantine(void *v) { crm_enc_quarantine(v); }

/* Canon's memory read byte by byte while the mailbox shows the callback copying */
static int callback_copy(void *dst, uint32_t src, uint32_t n, void *v)
{
    struct crm_ctx *c = v;
    if (crm_mail_state(&c->mail) != CRM_COPYING || !crm_normal(src, n)) return 0;
    for (uint32_t i = 0; i < n; i++) ((uint8_t *)dst)[i] = ((const volatile uint8_t *)(uintptr_t)src)[i];
    return crm_mail_state(&c->mail) == CRM_COPYING;
}

/* Canon's completion callback (encoder task): snapshot of the result while Canon holds it. */
static const struct crm_geom *job_geom;
static void job_done(struct crm_ctx *c, const uint32_t *borrowed)
{
    if (!crm_normal((uint32_t)(uintptr_t)c, sizeof(*c))) return;
    uint32_t cookie = c->mail.cookie;
    if (!crm_mail_claim(&c->mail, cookie)) return;
    struct crm_reader reader = { callback_copy, c };
    const struct crm_geom *g = job_geom;
    if (!g || !crm_enc_pool_owned(c) || !crm_normal(c->manager, 4) || crm_rd(c->manager) != CRM_ENC_MANAGER_SIG)
    { c->output.why = 30; crm_enc_quarantine(c); return; }
    c->output.why = crm_snapshot_job(c->job_cpu, (uint32_t)(uintptr_t)borrowed, &c->output, &reader, c->limits,
                                     crm_rd(c->manager), g->width, g->height);
    if (c->output.why) { crm_enc_quarantine(c); return; }
    for (uint32_t i = 0; i < c->output.extent_count; i++)
    {
        struct crm_seg e = c->output.extents[i];
        if (e.hi != CRM_POOL_BANK || e.lo < CRM_POOL_LOW || e.lo - CRM_POOL_LOW >= CRM_POOL_BYTES || e.bytes > CRM_POOL_BYTES - (e.lo - CRM_POOL_LOW))
        { c->output.why = 40; crm_enc_quarantine(c); return; }
    }
    (void)crm_mail_publish(&c->mail, cookie, borrowed, crm_normal((uint32_t)(uintptr_t)borrowed, 4));
    struct semaphore *s = done_sem;
    if (s && crm_direct) give_semaphore(s);
}

/* Canon's handle-release callback */
static void handle_released(struct crm_ctx *c, uint32_t status)
{
    if (!ctx_ok(c)) return;
    crm_mail_event(&c->mail, status ? CRM_EV_FAILURE : CRM_EV_RELEASE_ACK, c->mail.cookie);
}

int crm_enc_callbacks_ok(void)
{
    return CRM_THUMB(pool_granted) && CRM_THUMB(pool_returned) && CRM_THUMB(pool_add_in_task)
        && CRM_THUMB(job_done) && CRM_THUMB(handle_released);
}

int crm_enc_wait(struct crm_ctx *c, uint32_t want, uint32_t ms)
{
    uint32_t start = crm_ms();
    while (crm_mail_state(&c->mail) != want)
    {
        if (crm_mail_state(&c->mail) == CRM_QUARANTINED) return 0;
        if (crm_ms() - start >= ms) { crm_enc_quarantine(c); return 0; }
        if (crm_direct && done_sem) take_semaphore(done_sem, 10); else msleep(10);
    }
    return 1;
}

void crm_enc_done_sem(int on)
{
    if (on && !done_sem)
    {
        struct semaphore *s = create_named_semaphore("crmdone", 0);
        if (s && !((uint32_t)(uintptr_t)s & 1u)) done_sem = s;
    }
}

/* Encoder callback contexts: a pool of 32 in Canon's heap, each reused only after its job
 * ended normally (release acknowledged, pool lease returned). */
#define CONTEXTS 32u
static struct crm_ctx *contexts[CONTEXTS];
static uint32_t contexts_n, contexts_next;

struct crm_ctx *crm_ctx_get(void)
{
    struct crm_ctx *c;
    if (contexts_n < CONTEXTS)
    {
        c = canon_alloc(sizeof(*c));
        if (c) contexts[contexts_n++] = c;
        return c;
    }
    uint32_t i = contexts_next;
    contexts_next = (contexts_next + 1u) % CONTEXTS;
    c = contexts[i];
    if (c && crm_mail_state(&c->mail) == CRM_SAFE_TO_FREE && __atomic_load_n(&c->lease_phase, __ATOMIC_ACQUIRE) == PH_RETURNED) return c;
    c = canon_alloc(sizeof(*c));    /* the old one stays Canon's */
    if (c) contexts[i] = c;
    return c;
}

/* Sets up context c for the next job, leases the pool and submits one request: codec 13, 12 bit,
 * the window read from (src_lo, src_hi) with Canon's full source line. 0 when queued, else why
 * not; *clean stays 1 only if nothing was asked of Canon. */
const char *crm_enc_submit(struct crm_ctx *c, uint32_t manager, const uint32_t limits[5], uint32_t src_lo, uint32_t src_hi,
                           const struct crm_geom *g, int *clean)
{
    *clean = 1;
    if (!crm_atomic_ok((uint32_t)(uintptr_t)c, sizeof(*c))) return "callback RAM is not coherent shareable memory";
    memset(c, 0, sizeof(*c));
    c->mail.magic = CRM_MAIL_MAGIC; c->mail.self = (uint32_t)(uintptr_t)c;
    c->mail.cookie = 0x6C4F0001u + crm_enc_jobs; c->mail.expected_count = 1;
    c->manager = manager;
    memcpy(c->limits, limits, sizeof(c->limits));
    const char *e = recheck();
    if (e) return e;
    /* a busy encoder or a broker row in use is only a refusal: nothing was asked of Canon, so
     * no quarantine (which needed a camera restart before the next take) */
    if (!crm_enc_idle(manager)) return "encoder not idle";
    if (crm_direct) crm_sem_drain(done_sem);    /* gives of jobs that ended before their wait */
    *clean = 0;
    if (!crm_enc_prepare(c)) { crm_enc_quarantine(c); return "owned buffer setup refused"; }
    struct crm_request req;
    memset(&req, 0, sizeof(req));
    req.codec = CRM_CODEC_CRX; req.width = g->width; req.height = g->height; req.bits = 12;
    req.source_lo = src_lo; req.source_hi = src_hi; req.source_line = CRM_SRC_LINE;
    static const struct crm_submit_ops ops = { canon_alloc, canon_free, op_post, op_arm, op_seen, op_quarantine };
    job_geom = g;
    submitting = c; submit_allocs = 0;
    int r = crm_submit(&req, 1, (uint32_t)(uintptr_t)job_done, (uint32_t)(uintptr_t)c, &ops, c);
    submitting = 0;
    if (r) return "native job submission failed";
    crm_enc_jobs++;
    return 0;
}

/* After the take copied the result: the handle back to Canon, then the pool lease. */
int crm_enc_release(struct crm_ctx *c)
{
    crm_mail_event(&c->mail, CRM_EV_FILE_STORED, c->mail.cookie);
    struct crm_release_msg *msg = canon_alloc(sizeof(*msg));
    if (!msg) { crm_enc_quarantine(c); return 0; }
    *msg = (struct crm_release_msg){ c->output.handle, (uint32_t)(uintptr_t)handle_released, (uint32_t)(uintptr_t)c };
    crm_mail_event(&c->mail, CRM_EV_RELEASE_SENT, c->mail.cookie);
    int r = post(c->manager, 4, msg, sizeof(*msg));
    if (r)
    {
        if (r != CRM_POST_AMBIGUOUS) canon_free(msg);
        crm_enc_quarantine(c);
        return 0;
    }
    if (!crm_enc_wait(c, CRM_SAFE_TO_FREE, CRM_WAIT_MS)) return 0;
    if (!pool_release(c)) { crm_enc_quarantine(c); return 0; }
    return 1;
}
