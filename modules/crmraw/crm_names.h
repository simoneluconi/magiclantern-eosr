/* Take file names. Pure C (tests/test_names.c); the card lookups are callbacks.
 *
 * "Card root" (as the original recorder): X:/RAW_nnnn.CRM with its log X:/RAW_nnnn.TXT. A
 * number is free when no file of a take has it (CRM, TXT, or the original recorder's R6M).
 * "DCIM": X:/DCIM/100CANON/MVI_nnnn.CRM, for Canon's playback; the log stays at the card root
 * (X:/MVI_nnnn.TXT). The number is chosen from the files already in the folder, so it does
 * not collide with any of them; Canon's file-number setting is not read or changed. */
#ifndef CRM_NAMES_H
#define CRM_NAMES_H

#include <stdint.h>

#define CRM_TAKE_MAX        9999u
#define CRM_DCIM_DIR        "DCIM/100CANON"
#define CRM_USED_BYTES      ((CRM_TAKE_MAX + 1u + 7u) / 8u)
#define CRM_PATH_MAX        32u

/* 1 if path exists on the card */
typedef int (*crm_exists_fn)(const char *path, void *ctx);

static void crm_put4(char *p, uint32_t n)
{
    p[0] = (char)('0' + n / 1000u % 10u); p[1] = (char)('0' + n / 100u % 10u);
    p[2] = (char)('0' + n / 10u % 10u);   p[3] = (char)('0' + n % 10u);
}

/* X:/RAW_nnnn.ext (ext: 3 letters) */
static void crm_root_name(char out[CRM_PATH_MAX], char drive, uint32_t take, const char *ext)
{
    const char tpl[] = "A:/RAW_0000.CRM";
    for (uint32_t i = 0; i < sizeof(tpl); i++) out[i] = tpl[i];
    out[0] = drive;
    crm_put4(out + 7, take);
    out[12] = ext[0]; out[13] = ext[1]; out[14] = ext[2];
}

static int crm_root_used(char drive, uint32_t take, crm_exists_fn exists, void *ctx)
{
    static const char *const ext[] = { "CRM", "TXT", "R6M" };
    char path[CRM_PATH_MAX];
    for (uint32_t k = 0; k < sizeof(ext) / sizeof(ext[0]); k++)
    {
        crm_root_name(path, drive, take, ext[k]);
        if (exists(path, ctx)) return 1;
    }
    return 0;
}

/* After the highest used number of a run that starts at 1, found by doubling then halving
 * (about 2 log2(n) lookups instead of n); 0 if 1 is free or the search reaches the end. */
static uint32_t crm_root_gap(char drive, crm_exists_fn exists, void *ctx)
{
    uint32_t lo = 0, hi = 1;
    while (hi <= CRM_TAKE_MAX && crm_root_used(drive, hi, exists, ctx)) { lo = hi; hi *= 2u; }
    if (hi > CRM_TAKE_MAX + 1u) hi = CRM_TAKE_MAX + 1u;
    while (hi - lo > 1u)
    {
        uint32_t m = lo + (hi - lo) / 2u;
        if (crm_root_used(drive, m, exists, ctx)) lo = m; else hi = m;
    }
    return hi <= CRM_TAKE_MAX ? hi : 0u;
}

/* First free take number from 'from' (1..9999), or 0 if none. from <= 1 (the first take of a
 * power-on) starts after the run of used numbers; every number after that is checked. */
static uint32_t crm_root_free(char drive, uint32_t from, crm_exists_fn exists, void *ctx)
{
    if (from <= 1u) { uint32_t g = crm_root_gap(drive, exists, ctx); from = g ? g : 1u; }
    for (uint32_t t = from; t <= CRM_TAKE_MAX; t++)
        if (!crm_root_used(drive, t, exists, ctx)) return t;
    /* wrapped: numbers below the run (deleted takes) */
    for (uint32_t t = 1; t < from && t <= CRM_TAKE_MAX; t++)
        if (!crm_root_used(drive, t, exists, ctx)) return t;
    return 0;
}

/* DCF number of a file name in a DCIM folder ("IMG_0123.CR3", "MVI_0042.MP4", "_MG_0007.JPG"):
 * 1..9999, or 0 if the name is not of that form. */
static uint32_t crm_dcim_number(const char *name)
{
    uint32_t n = 0, i = 0;
    for (; i < 4; i++)
    {
        char c = name[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return 0;
    }
    for (; i < 8; i++)
    {
        char c = name[i];
        if (c < '0' || c > '9') return 0;
        n = n * 10u + (uint32_t)(c - '0');
    }
    if (name[8] != '.' || !name[9]) return 0;
    return n >= 1u && n <= CRM_TAKE_MAX ? n : 0u;
}

static void crm_used_mark(uint8_t used[CRM_USED_BYTES], uint32_t n)
{
    if (n && n <= CRM_TAKE_MAX) used[n >> 3] |= (uint8_t)(1u << (n & 7u));
}
static int crm_used_has(const uint8_t used[CRM_USED_BYTES], uint32_t n)
{
    return n && n <= CRM_TAKE_MAX && (used[n >> 3] >> (n & 7u)) & 1u;
}

/* X:/DCIM/100CANON/MVI_nnnn.CRM and X:/MVI_nnnn.TXT */
static void crm_dcim_name(char out[CRM_PATH_MAX], char drive, uint32_t take)
{
    const char tpl[] = "A:/" CRM_DCIM_DIR "/MVI_0000.CRM";
    for (uint32_t i = 0; i < sizeof(tpl); i++) out[i] = tpl[i];
    out[0] = drive;
    crm_put4(out + sizeof(tpl) - 9, take);
}
static void crm_dcim_log_name(char out[CRM_PATH_MAX], char drive, uint32_t take)
{
    const char tpl[] = "A:/MVI_0000.TXT";
    for (uint32_t i = 0; i < sizeof(tpl); i++) out[i] = tpl[i];
    out[0] = drive;
    crm_put4(out + 7, take);
}

/* The number after the highest one in the folder (as Canon numbers its own files); when 9999
 * is used, the lowest free one. Numbers whose log name exists are skipped. 0 if none. */
static uint32_t crm_dcim_pick(const uint8_t used[CRM_USED_BYTES], char drive, crm_exists_fn exists, void *ctx)
{
    uint32_t top = 0;
    for (uint32_t n = 1; n <= CRM_TAKE_MAX; n++) if (crm_used_has(used, n)) top = n;
    char log[CRM_PATH_MAX];
    for (uint32_t pass = 0; pass < 2; pass++)
    {
        uint32_t a = pass ? 1u : top + 1u, b = pass ? top : CRM_TAKE_MAX;
        for (uint32_t n = a; n <= b; n++)
        {
            if (crm_used_has(used, n)) continue;
            crm_dcim_log_name(log, drive, n);
            if (!exists(log, ctx)) return n;
        }
    }
    return 0;
}

#endif
