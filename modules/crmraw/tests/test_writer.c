/* PC test of crm_writer.h: the header must be byte-identical to the original recorder's
 * (oracle_writer.c), and its ISO-BMFF boxes must agree with the frames written after it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "../crm_writer.h"

int oracle_header(uint8_t *out, uint32_t n, const uint32_t *sizes, const uint32_t *snd, uint32_t w, uint32_t h,
                  const uint8_t *cfg, uint32_t scale, uint32_t delta, uint32_t fps,
                  uint32_t qt, uint32_t iso, const char *date19, uint64_t file_bytes);
int oracle_base_iso(uint32_t iso);

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint32_t rng = 12345u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static uint64_t rd64(const uint8_t *p) { return (uint64_t)crm_rd_be32(p) << 32 | crm_rd_be32(p + 4); }

/* ---- box walker ---- */
struct track { char handler[5]; uint32_t stsz_size, stsz_count, co_count, stsc_count, stts_samples; const uint8_t *stsz, *co; };
struct walk { struct track t[8]; int n_tracks; int errors; };

static int is_container(const char *t)
{
    static const char *const c[] = { "moov", "trak", "mdia", "minf", "stbl", "dinf", "edts", "udta" };
    for (unsigned i = 0; i < sizeof(c) / sizeof(c[0]); i++) if (!memcmp(t, c[i], 4)) return 1;
    return 0;
}

static void walk_boxes(struct walk *w, const uint8_t *p, uint64_t n, int depth)
{
    uint64_t at = 0;
    while (at < n)
    {
        if (n - at < 8) { w->errors++; printf("  box header past the end at depth %d\n", depth); return; }
        uint64_t size = crm_rd_be32(p + at), hdr = 8;
        const char *type = (const char *)p + at + 4;
        if (size == 1) { size = rd64(p + at + 8); hdr = 16; }
        if (size < hdr || size > n - at) { w->errors++; printf("  bad size of %.4s at depth %d\n", type, depth); return; }
        const uint8_t *b = p + at + hdr;
        uint64_t bn = size - hdr;
        if (!memcmp(type, "trak", 4))
        {
            if (w->n_tracks >= 8) { w->errors++; return; }
            memset(&w->t[w->n_tracks], 0, sizeof(w->t[0]));
            w->n_tracks++;
        }
        struct track *t = w->n_tracks ? &w->t[w->n_tracks - 1] : 0;
        if (depth > 0 && is_container(type)) walk_boxes(w, b, bn, depth + 1);
        else if (!memcmp(type, "hdlr", 4) && t && bn >= 12) memcpy(t->handler, b + 8, 4);
        else if (!memcmp(type, "stsz", 4) && t)
        {
            t->stsz_size = crm_rd_be32(b + 4); t->stsz_count = crm_rd_be32(b + 8); t->stsz = b + 12;
            if (bn != 12 + (t->stsz_size ? 0 : 4ull * t->stsz_count)) { w->errors++; printf("  stsz size\n"); }
        }
        else if ((!memcmp(type, "co64", 4) || !memcmp(type, "stco", 4)) && t)
        {
            uint32_t e = type[3] == '4' ? 8u : 4u;
            t->co_count = crm_rd_be32(b + 4); t->co = b + 8;
            if (e != 8 || bn != 8 + 8ull * t->co_count) { w->errors++; printf("  %.4s size\n", type); }
        }
        else if (!memcmp(type, "stsc", 4) && t)
        {
            t->stsc_count = crm_rd_be32(b + 4);
            if (bn != 8 + 12ull * t->stsc_count) { w->errors++; printf("  stsc size\n"); }
        }
        else if (!memcmp(type, "stts", 4) && t)
        {
            uint32_t k = crm_rd_be32(b + 4);
            if (bn != 8 + 8ull * k) { w->errors++; printf("  stts size\n"); }
            else for (uint32_t i = 0; i < k; i++) t->stts_samples += crm_rd_be32(b + 8 + 8 * i);
        }
        at += size;
    }
}

/* the whole file: header region boxes, then frames */
static void check_layout(const uint8_t *h, uint32_t n, const uint32_t *sizes, const uint32_t *snd, uint64_t file_bytes)
{
    /* top level: ftyp moov free (header region) then mdat whose size runs to the file end */
    uint64_t at = 0;
    int seen_moov = 0, seen_mdat = 0;
    struct walk w;
    memset(&w, 0, sizeof(w));
    while (at < CRM_REGION)
    {
        uint64_t size = crm_rd_be32(h + at);
        const char *type = (const char *)h + at + 4;
        if (size == 1) size = rd64(h + at + 8);
        if (!memcmp(type, "mdat", 4)) { CHECK(at == CRM_REGION - 16u); CHECK(at + size == file_bytes); seen_mdat = 1; break; }
        CHECK(size >= 8 && at + size <= CRM_REGION - 16u);
        if (size < 8 || at + size > CRM_REGION - 16u) return;
        if (!memcmp(type, "moov", 4)) { walk_boxes(&w, h + at + 8, size - 8, 1); seen_moov = 1; }
        at += size;
    }
    CHECK(seen_moov && seen_mdat && w.errors == 0);

    uint32_t chunks = 0, samples = 0, runs = 0, prev = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        uint32_t a = snd ? snd[i] : 0u;
        if (a) { chunks++; samples += a; if (a != prev) runs++; prev = a; }
    }
    int video = 0, sound = 0, other = 0;
    for (int k = 0; k < w.n_tracks; k++)
    {
        struct track *t = &w.t[k];
        if (!memcmp(t->handler, "vide", 4))
        {
            video++;
            CHECK(t->stsz_size == 0 && t->stsz_count == n && t->co_count == n && t->stts_samples == n);
            uint64_t base = CRM_REGION;
            for (uint32_t i = 0; i < n && t->stsz && t->co; i++)
            {
                if (crm_rd_be32(t->stsz + 4 * i) != sizes[i] || rd64(t->co + 8 * i) != base + CRM_CRX_AT)
                { failures++; printf("FAIL video entry %u\n", i); break; }
                base += crm_region_bytes(sizes[i], snd ? snd[i] : 0u);
            }
            CHECK(base <= file_bytes);
        }
        else if (!memcmp(t->handler, "soun", 4))
        {
            sound++;
            CHECK(t->stsz_count == samples && t->co_count == chunks && t->stsc_count == runs && t->stts_samples == samples);
            uint64_t base = CRM_REGION;
            uint32_t c = 0;
            for (uint32_t i = 0; i < n && t->co; i++)
            {
                uint32_t a = snd[i], f = crm_frame_bytes(sizes[i]);
                if (a && rd64(t->co + 8 * c++) != base + f) { failures++; printf("FAIL sound chunk %u\n", i); break; }
                base += f + crm_snd_bytes(a);
            }
        }
        else
        {
            other++;
            CHECK(t->co_count == n && t->stsz_count == n);
            uint64_t base = CRM_REGION;
            for (uint32_t i = 0; i < n && t->co; i++)
            {
                uint64_t o = rd64(t->co + 8 * i) - base;
                if (o != 0 && o != 8) { failures++; printf("FAIL %.4s chunk %u\n", t->handler, i); break; }
                base += crm_region_bytes(sizes[i], snd ? snd[i] : 0u);
            }
        }
    }
    CHECK(video == 1 && sound == (chunks ? 1 : 0) && other == 2);
}

static uint8_t *ours, *theirs;
static uint8_t cfg[CRM_CFG_BYTES];

static void one(const char *what, uint32_t n, const uint32_t *sizes, const uint32_t *snd, uint32_t w, uint32_t h,
                uint32_t period, uint32_t iso, const char *date, uint64_t extra, int expect)
{
    struct crm_movie mv = { w, h, cfg, { 0, 0, 0 }, 0xE1234567u, iso, date, 0, 0 };
    CHECK(crm_rate_for_period(period, &mv.rate));
    uint64_t end = CRM_REGION;
    for (uint32_t i = 0; i < n; i++) end += crm_region_bytes(sizes[i], snd ? snd[i] : 0u);
    uint64_t file_bytes = end + extra;
    memset(ours, 0xA5, CRM_REGION); memset(theirs, 0x5A, CRM_REGION);
    int a = crm_header(ours, n, sizes, snd, &mv, file_bytes);
    int b = oracle_header(theirs, n, sizes, snd, w, h, cfg, mv.rate.scale, mv.rate.delta, mv.rate.fps,
                          mv.qt_time, iso, date, file_bytes);
    int before = failures;
    CHECK(a == b && a == expect);
    if (a && b) { CHECK(!memcmp(ours, theirs, CRM_REGION)); check_layout(ours, n, sizes, snd, file_bytes); }
    printf("%-34s n=%-6u %s\n", what, n, failures == before ? "ok" : "FAILED");
}

int main(void)
{
    ours = malloc(CRM_REGION); theirs = malloc(CRM_REGION);
    uint32_t nmax = 600000u;     /* more than the header holds */
    uint32_t *sizes = malloc(4u * nmax), *snd = malloc(4u * nmax);
    if (!ours || !theirs || !sizes || !snd) return 2;
    for (uint32_t i = 0; i < CRM_CFG_BYTES; i++) cfg[i] = (uint8_t)rnd();

    /* sizes from small to 24 MB frames; files past 4 GiB */
    for (uint32_t i = 0; i < nmax; i++) sizes[i] = 2000000u + rnd() % 22000000u;
    const uint32_t periods[4] = { 41708u, 40000u, 20000u, 16683u };
    const uint32_t per_frame[4] = { 2002u, 1920u, 960u, 801u };
    const uint32_t wh[3][2] = { { 4352u, 2448u }, { 5496u, 1920u }, { 3840u, 2160u } };
    const uint32_t isos[] = { 100u, 400u, 12800u, 0u, 51200u, 102400u };

    for (int r = 0; r < 4; r++)
    {
        for (uint32_t i = 0; i < nmax; i++)     /* Canon-like pattern, 59.94p alternates 801/800 */
            snd[i] = r == 3 ? (i & 1 ? 800u : 801u) : r == 0 && i % 5 == 4 ? 2000u : per_frame[r];
        char what[64];
        snprintf(what, sizeof(what), "period %u, sound", periods[r]);
        one(what, 1, sizes, snd, wh[r % 3][0], wh[r % 3][1], periods[r], isos[r], "2026:12:09 10:11:12", 0, 1);
        one(what, 300, sizes, snd, wh[r % 3][0], wh[r % 3][1], periods[r], isos[r + 1], 0, 777, 1);
        snprintf(what, sizeof(what), "period %u, no sound", periods[r]);
        one(what, 2, sizes, 0, wh[r % 3][0], wh[r % 3][1], periods[r], isos[r + 2], "2026:01:02 03:04:05", 0, 1);
        one(what, 5000, sizes, 0, wh[r % 3][0], wh[r % 3][1], periods[r], 0, 0, 12345, 1);
    }
    /* sound missing on some frames (first frame, a dropout), random counts */
    for (uint32_t i = 0; i < 4000; i++) snd[i] = i == 0 || (i > 1000 && i < 1010) ? 0u : 1900u + rnd() % 200u;
    one("sound with gaps", 4000, sizes, snd, 4096, 2160, 40000u, 800u, 0, 1, 1);
    /* the longest take the header holds, and one frame more */
    uint32_t fit = (CRM_REGION - sizeof(crm_head) - 24u) / CRM_PER_FRAME;
    one("most frames, no sound", fit, sizes, 0, 4352, 2448, 40000u, 100u, 0, 0, 1);
    one("one frame too many", fit + 1, sizes, 0, 4352, 2448, 40000u, 100u, 0, 0, 0);
    /* refusals: a file shorter than its frames, sound out of range */
    {
        struct crm_movie mv = { 4352, 2448, cfg, { 25000u, 1000u, 25u }, 0, 0, 0, 0, 0 };
        CHECK(!crm_header(ours, 3, sizes, 0, &mv, CRM_REGION + 3ull * crm_frame_bytes(sizes[0]) - 1));
        snd[0] = CRM_SND_MAX_PER_FRAME + 1u;
        CHECK(!crm_header(ours, 1, sizes, snd, &mv, 1ull << 40));
        CHECK(!crm_header(ours, 0, sizes, 0, &mv, 1ull << 40));
        mv.cfg = 0;
        CHECK(!crm_header(ours, 1, sizes, 0, &mv, 1ull << 40));
    }
    /* rates */
    struct crm_rate rt;
    CHECK(!crm_rate_for_period(41667u, &rt));       /* 24.00p is not known (fps24 module) */
    CHECK(crm_rate_for_period(16683u, &rt) && rt.scale == 60000u && rt.delta == 1001u && rt.fps == 60u);
    /* BaseISO code against the original for every ISO the camera can report */
    int iso_bad = 0;
    for (uint32_t iso = 0; iso <= 409601u; iso++) if (crm_base_iso(iso) != oracle_base_iso(iso)) iso_bad++;
    CHECK(iso_bad == 0 && crm_base_iso(100) == 160 && crm_base_iso(400) == 224);
    /* the 64-bit division the module uses instead of the compiler's */
    for (int i = 0; i < 100000; i++)
    {
        uint64_t a = (uint64_t)rnd() << 32 | rnd();
        uint32_t d = rnd() >> (rnd() % 32);
        if (d && crm_udiv64(a, d) != a / d) { failures++; printf("FAIL udiv64\n"); break; }
    }
    CHECK(crm_udiv64(5, 0) == 0);

    printf("test_writer: %d failures\n", failures);
    return failures != 0;
}
