/* crm_store.h: records stay inside one segment and never overlap a record not yet consumed. */
#include <stdio.h>
#include <stdlib.h>
#include "../crm_store.h"

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static struct crm_store s;

static int overlaps(uint32_t a, uint32_t an, uint32_t b, uint32_t bn) { return a < b + bn && b < a + an; }

int main(void)
{
    /* trimming: unaligned start, short segment skipped by min */
    CHECK(crm_store_add(&s, 0x1000100u, 3, 0x2000000u, 0x1000000u) == 0x1FFF000u);
    CHECK(s.seg[0].lo == 0x1001000u && s.seg[0].base == 0);
    CHECK(!crm_store_add(&s, 0x0, 4, 0x800000u, 0x1000000u));
    CHECK(crm_store_add(&s, 0x10000000u, 4, 0x1800000u, 0x1000000u) == 0x1800000u);
    CHECK(crm_store_add(&s, 0x20000000u, 5, 0x3000000u, 0x1000000u) == 0x3000000u);
    CHECK(s.count == 3 && s.total == 0x1FFF000u + 0x1800000u + 0x3000000u);
    CHECK(crm_store_seg_of(&s, s.total) == s.count);
    CHECK(crm_store_seg_of(&s, 0x1FFF000u) == 1);
    CHECK(crm_store_room(&s, s.total + 1u) == CRM_STORE_NONE);

    srand(12345);
    uint64_t produced = 0, consumed = 0;
    uint32_t stalls = 0;
    for (int step = 0; step < 2000000; step++)
    {
        if (rand() % 3)
        {
            uint32_t n = ((uint32_t)rand() % (12u * 1048576u) + 512u) & ~511u;
            uint32_t p = crm_store_room(&s, n);
            if (p == CRM_STORE_NONE) { stalls++; continue; }
            uint32_t i = crm_store_seg_of(&s, p);
            CHECK(i < s.count);
            if (i < s.count) CHECK(p - s.seg[i].base + n <= s.seg[i].bytes);
            for (uint32_t t = s.tail; t != s.head; t++)
                CHECK(!overlaps(p, n, s.q_pos[t % CRM_STORE_QUEUE], s.q_len[t % CRM_STORE_QUEUE]));
            crm_store_publish(&s, p, n);
            produced += n;
        }
        else
        {
            uint32_t pos, len;
            if (!crm_store_next(&s, &pos, &len)) continue;
            crm_store_pop(&s);
            consumed += len;
        }
        if (failures > 20) break;
    }
    CHECK(produced > consumed && consumed > 1000000000ull && stalls);
    /* an empty store starts again at 0 */
    uint32_t pos, len;
    while (crm_store_next(&s, &pos, &len)) crm_store_pop(&s);
    CHECK(crm_store_room(&s, 4096) == 0);
    printf("test_store: %llu MiB through the store, %u stalls, %d failures\n",
           (unsigned long long)(produced >> 20), stalls, failures);
    return failures != 0;
}
