#include <dryos.h>
#include <property.h>
#include <util.h>

/* helper functions for atomic in-/decrasing variables */
void util_atomic_inc(uint32_t *value)
{
    uint32_t old_int = cli();
    (*value)++;
    sei(old_int);
}

void util_atomic_dec(uint32_t *value)
{
    uint32_t old_int = cli();
    (*value)--;
    sei(old_int);
}

/* Canon's time zone struct (CANON_TIME_ZONE in consts.h: a pointer to it): +0x20 the zone table
 * length, +0x24 the table ({offset in minutes, zone} each), +0x28 daylight saving 0 / 1, +0x2C
 * the offset for a zone not in the table, +0x30 the zone. Read twice, equal reads only (Canon's
 * settings task may change it meanwhile). */
#ifdef CANON_TIME_ZONE
static int time_zone_read(struct time_zone *tz)
{
    const uint32_t q = *(volatile uint32_t *)CANON_TIME_ZONE;
    if (q < 0x1000 || q >= 0x40000000 || (q & 3)) return 0;
    const volatile int32_t *s = (const volatile int32_t *)q;
    const int len = s[0x20 / 4], dst = s[0x28 / 4], zone = s[0x30 / 4];
    const uint32_t tab = (uint32_t)s[0x24 / 4];
    if (len < 1 || len > 64 || tab < 0x1000 || tab >= 0x40000000 || (tab & 3) || (dst != 0 && dst != 1)) return 0;
    const volatile int32_t *t = (const volatile int32_t *)tab;
    int off = s[0x2C / 4];
    for (int i = 0; i < len; i++)
        if (t[2 * i + 1] == zone) { off = t[2 * i]; break; }   /* the first match, as Canon */
    if (off < -12 * 60 || off > 14 * 60) return 0;
    tz->offset_min = off; tz->dst = dst; tz->zone = zone;
    return 1;
}
#endif

int get_time_zone(struct time_zone *tz)
{
    memset(tz, 0, sizeof(*tz));
#ifdef CANON_TIME_ZONE
    struct time_zone a, b;
    for (int tries = 0; tries < 3; tries++)
        if (time_zone_read(&a) && time_zone_read(&b) && !memcmp(&a, &b, sizeof(a))) { *tz = a; return 1; }
#endif
    return 0;
}

/* simple binary search */
/* crit returns negative if the tested value is too high, positive if too low, 0 if perfect */
int bin_search(int lo, int hi, CritFunc crit)
{
    ASSERT(crit);
    if (lo >= hi - 1)
        return lo;
    int m = (lo + hi) / 2;
    int c = crit(m);
    if (c == 0)
        return m;
    if (c > 0)
        return bin_search(m, hi, crit);
    return bin_search(lo, m, crit);
}
