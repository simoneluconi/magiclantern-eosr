/* Record store in DMA-only DRAM: leased segments used in a fixed order as one ring. Positions
 * are linear over the segments; a record never spans two segments. The take task is the only
 * producer, the writer task the only consumer. Bookkeeping only (tests/test_store.c).
 * Port of Lucian Paraian's r6_crx_store.h (GPL). */
#ifndef CRM_STORE_H
#define CRM_STORE_H

#include <stdint.h>

#define CRM_STORE_SEGMENTS  24u
#define CRM_STORE_QUEUE     1024u
#define CRM_STORE_NONE      0xFFFFFFFFu
#define CRM_STORE_ALIGN     4096u

struct crm_store_seg { uint32_t lo, hi, bytes, base; };    /* bus address (lo, bank) */
struct crm_store
{
    struct crm_store_seg seg[CRM_STORE_SEGMENTS];
    uint32_t count, total, wpos;
    uint32_t q_pos[CRM_STORE_QUEUE], q_len[CRM_STORE_QUEUE];
    uint32_t head, tail;
};
_Static_assert(!(CRM_STORE_QUEUE & (CRM_STORE_QUEUE - 1u)), "queue size is a power of two");

/* Adds [lo, lo+bytes) on bank hi, trimmed to CRM_STORE_ALIGN; shorter than min: skipped.
 * Returns the bytes added. The total stays below 2^31. */
static uint32_t crm_store_add(struct crm_store *s, uint32_t lo, uint32_t hi, uint32_t bytes, uint32_t min)
{
    uint32_t start = (lo + CRM_STORE_ALIGN - 1u) & ~(CRM_STORE_ALIGN - 1u);
    if (start < lo || bytes < start - lo) return 0;
    uint32_t n = (bytes - (start - lo)) & ~(CRM_STORE_ALIGN - 1u);
    if (!n || n < min || s->count >= CRM_STORE_SEGMENTS || n > 0x7FFFFFFFu - s->total) return 0;
    s->seg[s->count] = (struct crm_store_seg){ start, hi, n, s->total };
    s->count++;
    s->total += n;
    return n;
}

/* segment holding position pos (count if none) */
static uint32_t crm_store_seg_of(const struct crm_store *s, uint32_t pos)
{
    for (uint32_t i = 0; i < s->count; i++)
        if (pos - s->seg[i].base < s->seg[i].bytes) return i;
    return s->count;
}

static uint32_t crm_store_dist(const struct crm_store *s, uint32_t a, uint32_t b)
{
    return b >= a ? b - a : s->total - a + b;
}

/* Position for a record of n bytes, or CRM_STORE_NONE while there is no room. Producer only. */
static uint32_t crm_store_room(struct crm_store *s, uint32_t n)
{
    uint32_t head = s->head, tail = __atomic_load_n(&s->tail, __ATOMIC_ACQUIRE);
    if (!n || !s->count || n > s->total || head - tail >= CRM_STORE_QUEUE) return CRM_STORE_NONE;
    if (head == tail) s->wpos = 0;
    uint32_t p = s->wpos, i = crm_store_seg_of(s, p), moves = 0;
    if (i >= s->count) return CRM_STORE_NONE;
    while (n > s->seg[i].base + s->seg[i].bytes - p)
    {
        if (++moves > s->count) return CRM_STORE_NONE;
        i = i + 1u < s->count ? i + 1u : 0u;
        p = s->seg[i].base;
    }
    if (head == tail) return p;
    uint32_t oldest = s->q_pos[tail % CRM_STORE_QUEUE];
    uint32_t free_bytes = crm_store_dist(s, s->wpos, oldest);
    if (!free_bytes) return CRM_STORE_NONE;
    uint32_t skip = crm_store_dist(s, s->wpos, p);
    return skip <= free_bytes && n <= free_bytes - skip ? p : CRM_STORE_NONE;
}

/* Producer: the record at pos (from crm_store_room) is complete in the store. */
static void crm_store_publish(struct crm_store *s, uint32_t pos, uint32_t n)
{
    uint32_t head = s->head;
    s->q_pos[head % CRM_STORE_QUEUE] = pos;
    s->q_len[head % CRM_STORE_QUEUE] = n;
    s->wpos = pos + n == s->total ? 0 : pos + n;
    __atomic_store_n(&s->head, head + 1u, __ATOMIC_RELEASE);
}

/* Consumer: the oldest record, 0 if none. */
static uint32_t crm_store_next(const struct crm_store *s, uint32_t *pos, uint32_t *len)
{
    uint32_t tail = s->tail, head = __atomic_load_n(&s->head, __ATOMIC_ACQUIRE);
    if (tail == head) return 0;
    *pos = s->q_pos[tail % CRM_STORE_QUEUE];
    *len = s->q_len[tail % CRM_STORE_QUEUE];
    return 1;
}

static void crm_store_pop(struct crm_store *s)
{
    __atomic_store_n(&s->tail, s->tail + 1u, __ATOMIC_RELEASE);
}

#endif
