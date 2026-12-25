/* Memory checks before any Canon memory is read or handed to Canon, and the few Canon services
 * every part uses (heap, task events, DMA, resource leases). */
#include <dryos.h>
#include <patch_mmu.h>
#include <mmu_utils.h>
#include "crmraw.h"

#define CRM_CANON_TABLES        0xDFFC0000u     /* Canon's own tables, before ML switches to its copy */
#define CRM_CANON_TABLES_BYTES  0x8000u
#define CRM_PSR_CH12            3               /* channels 1 and 2 (CPU RAM) */

static inline uint32_t cp15_ttbr0(void) { uint32_t v; asm volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(v)); return v; }
static inline uint32_t cp15_ttbr1(void) { uint32_t v; asm volatile("mrc p15, 0, %0, c2, c0, 1" : "=r"(v)); return v; }
static inline uint32_t cp15_ttbcr(void) { uint32_t v; asm volatile("mrc p15, 0, %0, c2, c0, 2" : "=r"(v)); return v; }
static inline uint32_t cp15_sctlr(void) { uint32_t v; asm volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v)); return v; }
static inline uint32_t cp15_actlr(void) { uint32_t v; asm volatile("mrc p15, 0, %0, c1, c0, 1" : "=r"(v)); return v; }
static inline uint32_t cp15_dacr(void)  { uint32_t v; asm volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(v)); return v; }

/* The tables the translation registers name: ML's copy (src/patch_mmu.c) with every L2 table
 * it made, or Canon's own while ML has not switched. Anything else is refused. */
const char *crm_tables(struct crm_mmu *m)
{
    crm_mmu_reset(m);
    uint32_t ttbr0 = cp15_ttbr0(), ttbr1 = cp15_ttbr1(), ttbcr = cp15_ttbcr();
    uint32_t l1 = ttbr1 & ~0x3FFFu, ml = (uint32_t)(uintptr_t)global_mmu_conf.L1_table & ~CRM_UNCACHED;
    if (l1 == CRM_CANON_TABLES)
        crm_mmu_add_area(m, CRM_CANON_TABLES, CRM_CANON_TABLES_BYTES);
    else if (ml && l1 == ml)
    {
        crm_mmu_add_area(m, ml, MMU_L1_TABLE_SIZE);
        for (uint32_t i = 0; i < global_mmu_conf.max_L2_tables; i++)
        {
            uint32_t t = (uint32_t)(uintptr_t)global_mmu_conf.L2_tables[i].L2_table & ~CRM_UNCACHED;
            if (t && !crm_mmu_add_area(m, t, MMU_L2_TABLE_SIZE)) { crm_mmu_reset(m); return "too many MMU tables"; }
        }
    }
    else return "unknown MMU tables";
    return crm_mmu_init(m, ttbr0, ttbr1, ttbcr);
}

int crm_range(const struct crm_mmu *m, uint32_t a, uint32_t n)
{
    return n && a >= 0x1000u && a < 0x80000000u && n <= 0x80000000u - a && crm_mmu_range_ok(m, a, n);
}

int crm_normal(uint32_t a, uint32_t n)
{
    struct crm_mmu m;
    return crm_ptr_ok((const void *)(uintptr_t)a, n) && !crm_tables(&m) && crm_mmu_range_ok(&m, a, n);
}

int crm_psr(const struct crm_mmu *m)
{
    if (!crm_mmu_page_ok(m, CRM_PSR_MASK & ~0xFFFu, 1)) return -1;
    return (int)crm_rd(CRM_PSR_MASK);
}

int crm_cpu_dram_ok(struct crm_mmu *m)
{
    if (crm_tables(m)) return 0;
    int psr = crm_psr(m);
    return psr >= 0 && !(psr & CRM_PSR_CH12);
}

int crm_atomic_ok(uint32_t a, uint32_t n)
{
    struct crm_mmu m;
    if (!crm_normal(a, n) || crm_tables(&m)) return 0;
    return crm_mmu_atomic_ok(&m, a, n, cp15_sctlr(), cp15_actlr(), cp15_dacr());
}

int crm_private_ok(uint32_t a, uint32_t n)
{
    int low = (a >= 0x1000u && a < 0x02000000u && n <= 0x02000000u - a)
           || (a >= 0x40001000u && a < 0x42000000u && n <= 0x42000000u - a);
    return n && !(a & 3u) && low && crm_atomic_ok(a, n);
}

/* Canon's own malloc: its heap is all in low RAM. ML's malloc may take the block from the
 * AllocateMemory pool instead, which goes on above 0x02000000 (then the take was refused). */
extern void *__priv_malloc(size_t size);
extern void __priv_free(void *ptr);
void *crm_ctx_alloc(uint32_t n)
{
    void *c = __priv_malloc(n);
    if (c && !crm_private_ok((uint32_t)(uintptr_t)c, n)) { __priv_free(c); c = 0; }
    return c;
}
void crm_ctx_free(void *c) { if (c) __priv_free(c); }

/* Same-value exclusive store, at most 64 tries: proves the context accepts Canon's LDREX/STREX. */
int crm_exclusive_probe(uint32_t *p, uint32_t *attempts)
{
    for (uint32_t i = 0; i < 64; i++)
    {
        uint32_t value, status;
        asm volatile("dmb sy\n ldrex %0, [%2]\n strex %1, %0, [%2]\n dmb sy"
                     : "=&r"(value), "=&r"(status) : "r"(p) : "memory", "cc");
        *attempts = i + 1;
        if (!status) return 1;
    }
    asm volatile("clrex" ::: "memory");
    return 0;
}

int crm_sig_ok(const struct crm_sig16 *s)
{
    for (uint32_t j = 0; j < 4; j++) if (crm_rd(s->at + 4 * j) != s->w[j]) return 0;
    return 1;
}

int crm_words_ok(const uint32_t (*w)[2], uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) if (crm_rd(w[i][0]) != w[i][1]) return 0;
    return 1;
}

int crm_rom_ok(void)
{
    for (uint32_t i = 0; i < CRM_COUNT(crm_sig8); i++)
    {
        const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)crm_sig8[i].at;
        for (uint32_t j = 0; j < 8; j++) if (p[j] != crm_sig8[i].b[j]) return 0;
    }
    for (uint32_t i = 0; i < CRM_COUNT(crm_sig_source); i++) if (!crm_sig_ok(&crm_sig_source[i])) return 0;
    return crm_words_ok(crm_rom_words, CRM_COUNT(crm_rom_words));
}

enum crm_dma_result crm_dma_run(uint32_t dlo, uint32_t dhi, uint32_t slo, uint32_t shi, uint32_t n)
{
    struct crm_mmu m;
    if (dhi < 1 || dhi > 5 || shi < 1 || shi > 5 || crm_tables(&m)) return CRM_DMA_NOT_STARTED;
    int psr = crm_psr(&m);
    if (psr < 0 || ((uint32_t)psr & ((1u << (dhi - 1)) | (1u << (shi - 1))))) return CRM_DMA_NOT_STARTED;
    asm volatile("dsb sy" ::: "memory");
    typedef int (*dma_fn)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    int r = ((dma_fn)(CRM_F_DMA | 1u))(dlo, dhi, slo, shi, n, 1, 2);
    asm volatile("dsb sy" ::: "memory");
    return r == 0 ? CRM_DMA_DONE : CRM_DMA_FAILED;
}

void crm_lease_get(uint32_t id, void *cbr, void *ctx)
{
    ((void (*)(uint32_t, void *, void *))(CRM_F_LEASE_GET | 1u))(id, cbr, ctx);
}

void crm_lease_put(uint32_t row, void *cbr, void *ctx)
{
    ((void (*)(uint32_t, void *, void *))(CRM_F_LEASE_PUT | 1u))(row, cbr, ctx);
}

/* Canon's resource tables mapped, the resource map idle, the DMA client registry valid. */
int crm_res_tables(struct crm_res *t)
{
    if (crm_tables(&t->m)) return 0;
    const uint32_t fixed[][2] = { { CRM_RES_GLOBALS, 16 }, { CRM_RES_OWNED, 32 }, { CRM_RES_CONFLICTS, 4 },
                                  { CRM_MEMIF, 5 * CRM_MEMIF_BANK }, { CRM_MEMIF + CRM_UNCACHED, 5 * CRM_MEMIF_BANK } };
    for (uint32_t i = 0; i < CRM_COUNT(fixed); i++) if (!crm_range(&t->m, fixed[i][0], fixed[i][1])) return 0;
    int psr = crm_psr(&t->m);
    if (psr < 0 || (psr & CRM_PSR_CH12)) return 0;
    uint32_t mode = crm_rd(CRM_RES_GLOBALS), wait = crm_rd(CRM_RES_GLOBALS + 4), revoke = crm_rd(CRM_RES_GLOBALS + 8);
    uint32_t defs = crm_rd(CRM_RES_GLOBALS + 12), conf = crm_rd(CRM_RES_CONFLICTS);
    if ((mode | wait | revoke | defs | conf) & 3u) return 0;
    if (mode >= 0x02000000u || wait >= 0x02000000u || revoke >= 0x02000000u || defs >= 0x02000000u || conf >= 0x02000000u) return 0;
    const uint32_t lists = CRM_RES_BLOCKS * 4u;
    if (!crm_range(&t->m, mode, 32) || crm_rd(mode) || crm_rd(mode + 20) || !crm_range(&t->m, wait, lists)
        || !crm_range(&t->m, revoke, 2u * lists) || !crm_range(&t->m, defs, lists) || !crm_range(&t->m, conf, lists)) return 0;
    if (crm_byte_unc(CRM_MEMIF) == 255) return 0;
    t->wait = wait; t->revoke = revoke; t->conf = conf;
    return 1;
}

uint32_t crm_res_owned(uint32_t block)
{
    return (crm_rd(CRM_RES_OWNED + (block / 32u) * 4u) >> (block % 32u)) & 1u;
}

/* nobody waiting for the block and no revocation registered */
int crm_res_idle(const struct crm_res *t, uint32_t block)
{
    return block < CRM_RES_BLOCKS && !crm_rd(t->wait + block * 4u) && !crm_rd(t->revoke + block * 8u)
        && !crm_rd(t->revoke + block * 8u + 4u);
}

uint32_t crm_heap_reserve(void)
{
    return crm_rd(CRM_OPENGATE_WORD) != CRM_OPENGATE_STOCK ? 1048576u : 2u * 1048576u;
}

int crm_heap_free(int *free_bytes, int *largest)
{
    extern int GetMemoryInformation(int *total, int *free);
    extern int GetSizeOfMaxRegion(int *largest);
    int total = 0;
    *free_bytes = *largest = 0;
    if (GetMemoryInformation(&total, free_bytes) || GetSizeOfMaxRegion(largest)) return 0;
    int ok = total >= 0 && *free_bytes >= 0 && *free_bytes <= total && *largest >= 0 && *largest <= *free_bytes;
    if (ok && *free_bytes < crm_heap_min) crm_heap_min = *free_bytes;
    return ok;
}
int crm_heap_min = 0x7FFFFFFF;
