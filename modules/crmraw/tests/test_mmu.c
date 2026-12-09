/* PC test of crm_mmu.h against synthetic MMU tables laid out as ML's copy on the R6
 * (src/patch_mmu.c: L1 + 0x4000 / 0x4400 L2 for 0..1 MiB, TTBR0 tables at L1 + 0x4800 /
 * 0x4880, runtime L2 tables elsewhere) and as Canon's own at 0xDFFC0000. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

/* sparse fake memory: a few regions */
struct region { uint32_t base, size; uint8_t *data; };
static uint8_t l1_mem[0x4900], l2_rt_mem[0x800], canon_mem[0x8000], stray_mem[0x400];
static struct region regions[] = {
    { 0x00A04000u, sizeof(l1_mem), l1_mem },        /* ML's copy (16 KiB aligned) */
    { 0x00B00400u, sizeof(l2_rt_mem), l2_rt_mem },  /* two runtime L2 tables */
    { 0xDFFC0000u, sizeof(canon_mem), canon_mem },  /* Canon's tables */
    { 0x00C00000u, sizeof(stray_mem), stray_mem },  /* an L2 table nobody registered */
};
static int reads_outside;
static uint32_t fake_rd(uint32_t a)
{
    for (unsigned i = 0; i < sizeof(regions) / sizeof(regions[0]); i++)
        if (a >= regions[i].base && a + 4 <= regions[i].base + regions[i].size)
        {
            uint32_t v;
            memcpy(&v, regions[i].data + (a - regions[i].base), 4);
            return v;
        }
    reads_outside++;
    return 0xDEADBEEFu;
}
static void fake_wr(uint32_t a, uint32_t v)
{
    for (unsigned i = 0; i < sizeof(regions) / sizeof(regions[0]); i++)
        if (a >= regions[i].base && a + 4 <= regions[i].base + regions[i].size)
        {
            memcpy(regions[i].data + (a - regions[i].base), &v, 4);
            return;
        }
    fprintf(stderr, "bad write %08x\n", a);
}
#define CRM_RD32(a) fake_rd(a)
#include "../crm_mmu.h"

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* descriptors */
#define SEC(pa, tex, c, b, ap, s)  (((pa) & 0xFFF00000u) | ((s) << 16) | ((tex) << 12) | ((ap) << 10) | ((c) << 3) | ((b) << 2) | 2u)
#define SUPER(pa, tex, c, b, ap, s) (((pa) & 0xFF000000u) | (1u << 18) | ((s) << 16) | ((tex) << 12) | ((ap) << 10) | ((c) << 3) | ((b) << 2) | 2u)
#define PT(l2)                     (((l2) & ~0x3FFu) | 1u)
#define SMALL(pa, tex, c, b, ap, s) (((pa) & ~0xFFFu) | ((s) << 10) | ((tex) << 6) | ((ap) << 4) | ((c) << 3) | ((b) << 2) | 2u)
#define LARGE(pa, tex, c, b, ap, s) (((pa) & ~0xFFFFu) | ((s) << 10) | ((tex) << 12) | ((ap) << 4) | ((c) << 3) | ((b) << 2) | 1u)

static void build(uint32_t l1)
{
    /* TTBR1 table: identity sections by default fault */
    for (uint32_t i = 0; i < 4096; i++) fake_wr(l1 + 4 * i, 0);
    fake_wr(l1 + 4 * 0x020, SEC(0x02000000u, 0, 1, 1, 1, 1));         /* cached RAM, write-back */
    fake_wr(l1 + 4 * 0x400, SEC(0x00000000u, 4, 0, 0, 1, 1));         /* uncached alias: Normal NC */
    fake_wr(l1 + 4 * 0x401, SEC(0x00100000u, 4, 0, 1, 1, 1));         /* Canon's outer NC / inner WB */
    for (uint32_t i = 0; i < 16; i++)                                  /* 0x71000000 supersection (Canon's 0x54402) */
        fake_wr(l1 + 4 * (0x710 + i), (0x71000000u & 0xFF000000u) | 0x54402u);
    fake_wr(l1 + 4 * 0xC02, SEC(0xC0200000u, 0, 0, 1, 1, 1));         /* registers: Device */
    fake_wr(l1 + 4 * 0xD00, SEC(0xD0000000u, 0, 1, 1, 0, 1));         /* no access */
    fake_wr(l1 + 4 * 0xE01, SEC(0xE0100000u, 0, 1, 1, 3, 0));         /* ROM section */
    fake_wr(l1 + 4 * 0xE07, PT(0x00B00400u));                          /* ML runtime L2: ROM page remapped */
    fake_wr(l1 + 4 * 0xE08, PT(0x00C00000u));                          /* L2 outside the known areas */
    fake_wr(l1 + 4 * 0xE09, PT(l1 + 0x4000));                          /* L2 inside the L1 area */
    fake_wr(l1 + 4 * 0xF00, SUPER(0xF0000000u, 0, 1, 1, 1, 1) | 0x00100000u);  /* extended PA bits */
    /* runtime L2 for 0xE0700000: 64 KiB large pages (16 copies each), one remapped to RAM */
    for (uint32_t i = 0; i < 256; i++) fake_wr(0x00B00400u + 4 * i, LARGE(0xE0700000u + (i & ~15u) * 0x1000u, 0, 1, 1, 3, 0));
    for (uint32_t i = 0x40; i < 0x50; i++) fake_wr(0x00B00400u + 4 * i, LARGE(0x00810000u, 1, 1, 1, 1, 1));
    fake_wr(0x00B00400u + 4 * 0x80, 0);                                /* a fault page */
    for (uint32_t i = 0; i < 256; i++) fake_wr(0x00C00000u + 4 * i, SMALL(0xE0800000u + i * 0x1000u, 0, 1, 1, 3, 0));
    /* L2 for 0..1 MiB (per core) and 0xE0900000 */
    for (uint32_t i = 0; i < 256; i++)
    {
        fake_wr(l1 + 0x4000 + 4 * i, i ? SMALL(i * 0x1000u, 0, 1, 1, 1, 1) : 0);
        fake_wr(l1 + 0x4400 + 4 * i, i ? SMALL(i * 0x1000u, 0, 1, 1, 1, 1) : 0);
    }
    /* TTBR0 tables: 0..1 MiB through the L2, the rest cached RAM sections */
    for (uint32_t c = 0; c < 2; c++)
    {
        uint32_t t0 = l1 + 0x4800 + 0x80 * c;
        fake_wr(t0, PT(l1 + 0x4000 + 0x400 * c));
        for (uint32_t i = 1; i < 32; i++) fake_wr(t0 + 4 * i, SEC(i << 20, 0, 1, 1, 1, 1));
    }
}

/* the page-by-page definition crm_mmu_range_ok() must match */
static int ref_range_ok(const struct crm_mmu *m, uint32_t a, uint32_t n)
{
    if (!n || a + (n - 1u) < a) return 0;
    for (uint32_t p = a & ~0xFFFu, last = (a + n - 1u) & ~0xFFFu; ; p += 0x1000u)
    {
        if (!crm_mmu_page_ok(m, p, 1)) return 0;
        if (p == last) return 1;
    }
}

/* ranges around every MiB that has a descriptor, plus pseudo-random ones */
static int range_sweep(const struct crm_mmu *m)
{
    static const uint32_t mbs[] = { 0x000, 0x001, 0x01F, 0x020, 0x021, 0x400, 0x401, 0x402, 0x710, 0x71F, 0x720,
                                    0xC02, 0xD00, 0xE01, 0xE07, 0xE08, 0xE09, 0xF00 };
    static const uint32_t offs[] = { 0, 0x1, 0xFFF, 0x1000, 0x44FFF, 0x45000, 0x7F000, 0x80000, 0xFF000, 0xFFFFF };
    static const uint32_t lens[] = { 1, 4, 0x1000, 0x1001, 0x40000, 0xFF000, 0x100000, 0x100001, 0x200000, 0x1000000 };
    int bad = 0, n = 0;
    for (unsigned i = 0; i < sizeof(mbs) / sizeof(mbs[0]); i++)
        for (unsigned j = 0; j < sizeof(offs) / sizeof(offs[0]); j++)
            for (unsigned k = 0; k < sizeof(lens) / sizeof(lens[0]); k++)
                for (int back = 0; back < 2; back++)
                {
                    uint32_t a = (mbs[i] << 20) + offs[j] - (back ? lens[k] : 0);
                    n++;
                    if (crm_mmu_range_ok(m, a, lens[k]) != ref_range_ok(m, a, lens[k])) { bad++; if (bad < 5) printf("  differs at %08x + %x\n", a, lens[k]); }
                }
    uint32_t x = 12345u;
    for (int r = 0; r < 200000; r++)
    {
        x = x * 1664525u + 1013904223u; uint32_t a = x;
        x = x * 1664525u + 1013904223u; uint32_t len = (x >> 8) & 0x3FFFFFu;
        n++;
        if (crm_mmu_range_ok(m, a, len) != ref_range_ok(m, a, len)) { bad++; if (bad < 5) printf("  differs at %08x + %x\n", a, len); }
    }
    return n > 0 && bad == 0;
}

static void set_areas(struct crm_mmu *m, uint32_t l1, int with_runtime)
{
    crm_mmu_reset(m);
    crm_mmu_add_area(m, l1, 0x4900);
    if (with_runtime) crm_mmu_add_area(m, 0x00B00400u, 0x400);
}

int main(void)
{
    struct crm_mmu m;
    const uint32_t L1 = 0x00A04000u;
    build(L1);

    /* register checks */
    set_areas(&m, L1, 1);
    CHECK(crm_mmu_init(&m, L1 + 0x4800, L1, 7) == 0);
    CHECK(crm_mmu_init(&m, L1 + 0x4880 + 0x13, L1 | 0x5A, 7) == 0);     /* cpu1, attribute bits */
    CHECK(crm_mmu_init(&m, L1 + 0x4800, L1, 0) != 0);                   /* TTBCR.N */
    CHECK(crm_mmu_init(&m, L1 + 0x4900, L1, 7) != 0);                   /* TTBR0 elsewhere */
    CHECK(crm_mmu_init(&m, 0xDFFC4800u, 0xDFFC0000u, 7) != 0);          /* Canon's, not listed */
    CHECK(!crm_mmu_page_ok(&m, 0x00001000u, 1));                        /* failed init reads nothing */
    crm_mmu_reset(&m);
    CHECK(crm_mmu_init(&m, L1 + 0x4800, L1, 7) != 0);                   /* no areas */
    set_areas(&m, L1, 1);
    CHECK(crm_mmu_init(&m, L1 + 0x4800, L1, 7) == 0);

    /* pages */
    CHECK(!crm_mmu_page_ok(&m, 0x00000000u, 0));        /* null page */
    CHECK(crm_mmu_page_ok(&m, 0x00001000u, 1));
    CHECK(crm_mmu_page_ok(&m, 0x01FFF000u, 1));
    CHECK(crm_mmu_page_ok(&m, 0x02000000u, 1));         /* first TTBR1 section */
    CHECK(!crm_mmu_page_ok(&m, 0x02100000u, 0));        /* fault */
    CHECK(crm_mmu_page_ok(&m, 0x40000000u, 1));         /* uncached alias */
    CHECK(crm_mmu_page_ok(&m, 0x40100000u, 1));
    CHECK(crm_mmu_page_ok(&m, 0x71410000u, 1));         /* supersection */
    CHECK(!crm_mmu_page_ok(&m, 0xC0200000u, 1));        /* Device: not for data */
    CHECK(crm_mmu_page_ok(&m, 0xC0200000u, 0));
    CHECK(!crm_mmu_page_ok(&m, 0xD0000000u, 0));        /* AP 0 */
    CHECK(crm_mmu_page_ok(&m, 0xE0100000u, 1));         /* ROM */
    CHECK(crm_mmu_page_ok(&m, 0xE0700000u, 1));         /* through the runtime L2 */
    CHECK(crm_mmu_page_ok(&m, 0xE0745000u, 1));         /* remapped large page */
    CHECK(!crm_mmu_page_ok(&m, 0xE0780000u, 0));        /* fault entry in the L2 */
    CHECK(!crm_mmu_page_ok(&m, 0xE0800000u, 0));        /* L2 not in the known areas */
    CHECK(crm_mmu_page_ok(&m, 0xE0901000u, 1));         /* L2 inside the L1 area */
    CHECK(!crm_mmu_page_ok(&m, 0xF0000000u, 0));        /* extended supersection */
    reads_outside = 0;
    for (uint32_t va = 0; va < 0xFFF00000u; va += 0x00100000u) (void)crm_mmu_page_ok(&m, va + 0x5000u, 0);
    CHECK(reads_outside == 0);                          /* never reads outside the tables */

    /* without the runtime table listed, its section is refused */
    set_areas(&m, L1, 0);
    CHECK(crm_mmu_init(&m, L1 + 0x4800, L1, 7) == 0);
    CHECK(!crm_mmu_page_ok(&m, 0xE0700000u, 0));
    CHECK(crm_mmu_page_ok(&m, 0xE0100000u, 1));

    /* ranges */
    set_areas(&m, L1, 1);
    CHECK(crm_mmu_init(&m, L1 + 0x4800, L1, 7) == 0);
    CHECK(crm_mmu_range_ok(&m, 0x00001000u, 0x2000u));
    CHECK(crm_mmu_range_ok(&m, 0x01FFFF00u, 0x200u));   /* across TTBR0 / TTBR1 */
    CHECK(!crm_mmu_range_ok(&m, 0x00000FF0u, 0x20u));   /* starts in the null page */
    CHECK(!crm_mmu_range_ok(&m, 0x020FFF00u, 0x200u));  /* runs into a fault section */
    CHECK(!crm_mmu_range_ok(&m, 0x00001000u, 0));
    CHECK(!crm_mmu_range_ok(&m, 0xFFFFF000u, 0x2000u)); /* wraps */
    CHECK(crm_mmu_range_ok(&m, 0x40000000u, 0x00200000u));
    CHECK(crm_mmu_range_ok(&m, 0x71000000u, 0x01000000u));  /* a whole supersection */
    CHECK(!crm_mmu_range_ok(&m, 0xE0740000u, 0x00050000u)); /* runs into the fault entry */
    reads_outside = 0;
    CHECK(range_sweep(&m));                                 /* same answers as page by page */
    CHECK(reads_outside == 0);
    set_areas(&m, L1, 0);
    CHECK(crm_mmu_init(&m, L1 + 0x4800, L1, 7) == 0);
    CHECK(range_sweep(&m));                                 /* runtime table not listed */
    set_areas(&m, L1, 1);
    CHECK(crm_mmu_init(&m, L1 + 0x4800, L1, 7) == 0);

    /* memory for Canon's callbacks (exclusive access) */
    const uint32_t sctlr = 5u, actlr = 1u << 6, dacr = 0x55555555u;
    CHECK(crm_mmu_atomic_ok(&m, 0x00002000u, 64, sctlr, actlr, dacr));             /* write-back, shareable */
    CHECK(crm_mmu_atomic_ok(&m, 0x40100000u, 64, sctlr, actlr, dacr));             /* outer NC / inner WB */
    CHECK(!crm_mmu_atomic_ok(&m, 0x40000000u, 64, sctlr, actlr, dacr));            /* non-cacheable */
    CHECK(!crm_mmu_atomic_ok(&m, 0xE0100000u, 64, sctlr, actlr, dacr));            /* not shareable */
    CHECK(!crm_mmu_atomic_ok(&m, 0x00002000u, 64, sctlr, 0, dacr));                /* SMP off */
    CHECK(!crm_mmu_atomic_ok(&m, 0x00002000u, 64, 1u, actlr, dacr));               /* caches off */
    CHECK(!crm_mmu_atomic_ok(&m, 0x00002000u, 64, sctlr, actlr, 0));               /* domain no access */
    CHECK(!crm_mmu_atomic_ok(&m, 0x00000F00u, 0x200u, sctlr, actlr, dacr));        /* null page */
    struct crm_attr a;
    CHECK(crm_attr_decode(SEC(0, 0, 1, 1, 1, 1) | (1u << 15), 0, &a) && a.ap2 == 1);
    CHECK(!crm_attr_atomic_ok(&a, sctlr, actlr, dacr));                              /* read-only */

    /* Canon's own tables at 0xDFFC0000 */
    build(0xDFFC0000u);
    crm_mmu_reset(&m);
    crm_mmu_add_area(&m, 0xDFFC0000u, 0x8000u);
    CHECK(crm_mmu_init(&m, 0xDFFC4800u, 0xDFFC0000u, 7) == 0);
    CHECK(crm_mmu_page_ok(&m, 0x00001000u, 1));
    CHECK(crm_mmu_page_ok(&m, 0x71410000u, 1));
    CHECK(!crm_mmu_page_ok(&m, 0xE0700000u, 0));        /* runtime L2 not in Canon's area */
    CHECK(range_sweep(&m));

    printf("test_mmu: %d failures\n", failures);
    return failures != 0;
}
