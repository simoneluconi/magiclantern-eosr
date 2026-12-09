/* Memory checks before Canon memory is read: the live ARMv7 short-descriptor MMU tables are
 * walked for each 4 KiB page; unmapped, no access or (for data) not Normal memory refuses.
 *
 * DIGIC X layout (TTBCR.N = 7): TTBR0 covers VA 0..0x01FFFFFF with a 32-entry L1 table per
 * core at L1 + 0x4800 / L1 + 0x4880, TTBR1 the rest with the 16 KiB table at L1. Canon's
 * tables are at 0xDFFC0000; ML copies them at boot (src/patch_mmu.c) and adds L2 tables for
 * remapped ROM pages. A table entry is read only if it lies in an area the caller listed as
 * holding MMU tables: an entry anywhere else means the layout is not the one checked, and the
 * page is refused.
 *
 * Pure C, built on the PC too (tests/test_mmu.c): memory reads go through CRM_RD32.
 * Based on the checks of Lucian Paraian's R6 RAW recorder (GPL), which accepted only Canon's
 * own tables. */
#ifndef CRM_MMU_H
#define CRM_MMU_H

#include <stdint.h>

#ifndef CRM_RD32
#define CRM_RD32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#endif

#define CRM_MMU_TTBR0_SPAN  0x02000000u     /* VA below this: TTBR0 (TTBCR.N = 7) */
#define CRM_MMU_L1_BYTES    0x4000u
#define CRM_MMU_L1_0_CPU0   0x4800u         /* TTBR0 tables, from the TTBR1 table */
#define CRM_MMU_L1_0_CPU1   0x4880u
#define CRM_MMU_L1_0_BYTES  0x80u
#define CRM_MMU_L2_BYTES    0x400u
#define CRM_MMU_AREAS_MAX   24u

struct crm_mmu_area { uint32_t lo, hi; };     /* [lo, hi) */
struct crm_mmu
{
    uint32_t l1_0, l1_1;                        /* TTBR0 / TTBR1 table bases, 0 = not set up */
    uint32_t n_areas;
    struct crm_mmu_area areas[CRM_MMU_AREAS_MAX];
};

static inline void crm_mmu_reset(struct crm_mmu *m) { m->l1_0 = m->l1_1 = 0; m->n_areas = 0; }

static inline int crm_mmu_add_area(struct crm_mmu *m, uint32_t lo, uint32_t bytes)
{
    if (m->n_areas >= CRM_MMU_AREAS_MAX || !bytes || lo + bytes < lo) return 0;
    m->areas[m->n_areas++] = (struct crm_mmu_area) { lo, lo + bytes };
    return 1;
}

/* 1 if the n bytes at a lie in one table area */
static inline int crm_mmu_in_tables(const struct crm_mmu *m, uint32_t a, uint32_t n)
{
    for (uint32_t i = 0; i < m->n_areas; i++)
        if (a >= m->areas[i].lo && a <= m->areas[i].hi && n <= m->areas[i].hi - a) return 1;
    return 0;
}

/* Takes the table bases from the translation registers; 0 if they describe the expected
 * layout, else why not (then nothing is read through m). The areas must be set first. */
static inline const char *crm_mmu_init(struct crm_mmu *m, uint32_t ttbr0, uint32_t ttbr1, uint32_t ttbcr)
{
    m->l1_0 = m->l1_1 = 0;
    if ((ttbcr & 7u) != 7u) return "TTBCR.N is not 7";
    uint32_t l1_1 = ttbr1 & ~0x3FFFu, l1_0 = ttbr0 & ~0x7Fu;
    if (l1_0 != l1_1 + CRM_MMU_L1_0_CPU0 && l1_0 != l1_1 + CRM_MMU_L1_0_CPU1) return "TTBR0 not next to TTBR1";
    if (!crm_mmu_in_tables(m, l1_1, CRM_MMU_L1_BYTES) || !crm_mmu_in_tables(m, l1_0, CRM_MMU_L1_0_BYTES))
        return "MMU tables outside the known areas";
    m->l1_0 = l1_0; m->l1_1 = l1_1;
    return 0;
}

/* The descriptors of the page at va: *l1 always, *l2 for a page table (else 0).
 * 0 if an entry lies outside the table areas or m is not set up. */
static inline int crm_mmu_desc(const struct crm_mmu *m, uint32_t va, uint32_t *l1, uint32_t *l2)
{
    if (!m->l1_1) return 0;
    uint32_t at = (va < CRM_MMU_TTBR0_SPAN ? m->l1_0 : m->l1_1) + (va >> 20) * 4u;
    if (!crm_mmu_in_tables(m, at, 4)) return 0;
    uint32_t d = CRM_RD32(at), e = 0;
    if ((d & 3u) == 1u)
    {
        at = (d & ~0x3FFu) + ((va >> 12) & 0xFFu) * 4u;
        if (!crm_mmu_in_tables(m, at, 4)) return 0;
        e = CRM_RD32(at);
    }
    *l1 = d; *l2 = e;
    return 1;
}

/* Page attributes, short-descriptor format, TEX remap off. */
struct crm_attr { uint32_t type, ap10, ap2, tex, c, b, shareable, domain; };
#define CRM_ATTR_SECTION        2u
#define CRM_ATTR_SUPERSECTION   16384u
#define CRM_ATTR_LARGE          64u
#define CRM_ATTR_SMALL          4u

/* 0 for a fault entry or a supersection with extended physical address bits */
static inline int crm_attr_decode(uint32_t l1, uint32_t l2, struct crm_attr *a)
{
    a->domain = (l1 >> 5) & 15u;
    if ((l1 & 3u) == 2u)
    {
        if (l1 & (1u << 18))
        {
            if (l1 & 0x00F001E0u) return 0;
            a->type = CRM_ATTR_SUPERSECTION; a->domain = 0;
        }
        else a->type = CRM_ATTR_SECTION;
        a->ap10 = (l1 >> 10) & 3u; a->ap2 = (l1 >> 15) & 1u; a->tex = (l1 >> 12) & 7u;
        a->c = (l1 >> 3) & 1u; a->b = (l1 >> 2) & 1u; a->shareable = (l1 >> 16) & 1u;
        return 1;
    }
    if ((l1 & 3u) != 1u) return 0;
    if ((l2 & 3u) == 1u) { a->type = CRM_ATTR_LARGE; a->tex = (l2 >> 12) & 7u; }
    else if (l2 & 2u)    { a->type = CRM_ATTR_SMALL; a->tex = (l2 >> 6) & 7u; }
    else return 0;
    a->ap10 = (l2 >> 4) & 3u; a->ap2 = (l2 >> 9) & 1u;
    a->c = (l2 >> 3) & 1u; a->b = (l2 >> 2) & 1u; a->shareable = (l2 >> 10) & 1u;
    return 1;
}

/* Readable Normal memory for a privileged load: AP[1:0] != 0 and TEX = 1xx, or TEX = 000 with
 * C = 1, or TEX = 001 with C = B (write-back / write-through / non-cacheable Normal). */
static inline int crm_attr_normal(const struct crm_attr *a)
{
    if (!a->ap10) return 0;
    if (a->tex & 4u) return 1;
    if (a->tex == 0) return a->c;
    if (a->tex == 1) return a->c == a->b;
    return 0;
}

/* 1 if the 4 KiB page at va may be read; normal: only Normal memory, else any memory type
 * (registers are Device memory). */
static inline int crm_mmu_page_ok(const struct crm_mmu *m, uint32_t va, int normal)
{
    uint32_t d, e;
    struct crm_attr a;
    if (!crm_mmu_desc(m, va, &d, &e) || !crm_attr_decode(d, e, &a)) return 0;
    return normal ? crm_attr_normal(&a) : a.ap10 != 0;
}

/* 1 if every page of [a, a+n) is readable Normal memory. Same answer as crm_mmu_page_ok() on
 * every page, one MiB at a time: a section's attributes hold for its whole MiB, and a page
 * table's entries for that MiB are checked to lie in one table area together (the encoder's
 * buffers are tens of MiB: page by page this took about a millisecond per frame). */
static inline int crm_mmu_range_ok(const struct crm_mmu *m, uint32_t a, uint32_t n)
{
    if (!n || a + (n - 1u) < a || !m->l1_1) return 0;
    for (uint32_t p = a & ~0xFFFu, last = (a + n - 1u) & ~0xFFFu; ; p += 0x1000u)
    {
        uint32_t mb_last = p | 0x000FF000u, stop = last < mb_last ? last : mb_last;
        uint32_t at = (p < CRM_MMU_TTBR0_SPAN ? m->l1_0 : m->l1_1) + (p >> 20) * 4u;
        if (!crm_mmu_in_tables(m, at, 4)) return 0;
        uint32_t d = CRM_RD32(at);
        struct crm_attr attr;
        if ((d & 3u) == 1u)
        {
            uint32_t t = d & ~0x3FFu, i0 = (p >> 12) & 0xFFu, i1 = (stop >> 12) & 0xFFu;
            if (!crm_mmu_in_tables(m, t + i0 * 4u, (i1 - i0 + 1u) * 4u)) return 0;
            for (uint32_t i = i0; i <= i1; i++)
                if (!crm_attr_decode(d, CRM_RD32(t + i * 4u), &attr) || !crm_attr_normal(&attr)) return 0;
        }
        else if (!crm_attr_decode(d, 0, &attr) || !crm_attr_normal(&attr)) return 0;
        if (stop == last) return 1;
        p = stop;
    }
}

/* Memory where Canon's callbacks may write with exclusive loads and stores (LDREX/STREX): MMU,
 * caches and SMP coherency on (SCTLR M, C; ACTLR.SMP), no TEX remap, writable, shareable,
 * write-back (or Canon's outer non-cacheable / inner write-back), domain client or manager. */
static inline int crm_attr_atomic_ok(const struct crm_attr *a, uint32_t sctlr, uint32_t actlr, uint32_t dacr)
{
    if ((sctlr & 5u) != 5u || (sctlr & (1u << 28)) || !(actlr & (1u << 6))) return 0;
    if (!a->ap10 || a->ap2 || !a->shareable) return 0;
    if (!((a->tex <= 1u && a->c && a->b) || (a->tex == 4u && !a->c && a->b))) return 0;
    if ((sctlr & (1u << 29)) && !(a->ap10 & 1u)) return 0;
    uint32_t domain = (dacr >> (a->domain * 2u)) & 3u;
    return domain == 1u || domain == 3u;
}

static inline int crm_mmu_atomic_ok(const struct crm_mmu *m, uint32_t a, uint32_t n,
                                    uint32_t sctlr, uint32_t actlr, uint32_t dacr)
{
    if (!n || a + (n - 1u) < a) return 0;
    for (uint32_t p = a & ~0xFFFu, last = (a + n - 1u) & ~0xFFFu; ; p += 0x1000u)
    {
        uint32_t d, e;
        struct crm_attr at;
        if (!crm_mmu_desc(m, p, &d, &e) || !crm_attr_decode(d, e, &at) || !crm_attr_atomic_ok(&at, sctlr, actlr, dacr))
            return 0;
        if (p == last) return 1;
    }
}

#endif
