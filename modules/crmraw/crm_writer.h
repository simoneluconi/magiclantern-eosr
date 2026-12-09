/* Header region of a .CRM take, built from the template in crm_template.h.
 *
 * File layout: the header region (CRM_REGION bytes: ftyp, moov, free, then the mdat box header
 * in its last 16 bytes), then one region per frame: timecode sample at +0, CTMD at +8, the
 * CRX sample at +CRM_CRX_AT, rounded up to 512 bytes; with sound, the frame's sound samples
 * (16-bit stereo, big-endian as Canon's 'twos') follow, rounded up to 512 bytes, one chunk of
 * the sound track per frame. A take without sound has no sound track.
 *
 * Port of Lucian Paraian's r6_crm_writer.h (GPL). Pure C, no camera calls: the PC test
 * (tests/test_writer.c) checks that it writes the same bytes as the original. */
#ifndef CRM_WRITER_H
#define CRM_WRITER_H

#include <stdint.h>
#include <string.h>
#include "crm_util.h"
#include "crm_template.h"

/* Camera model ids in the template's Canon makernotes: CMT2 carries the R6's, CMT3 the R5's.
 * DaVinci Resolve needs the R5 id in CMT3 to decode the file (original recorder's finding),
 * so it is kept. It is written here, in one place, so a playback test on the camera can
 * switch it (CRM_CMT3_MODEL_ID = CRM_MODEL_R6) without touching the template. */
#define CRM_MODEL_R5            0x80000421u
#define CRM_MODEL_R6            0x80000453u
#define CRM_CMT2_MODEL_AT       2019u       /* template offset, little-endian u32 */
#define CRM_CMT3_MODEL_AT       2438u
#ifndef CRM_CMT3_MODEL_ID
#define CRM_CMT3_MODEL_ID       CRM_MODEL_R5
#endif

#define CRM_CFG_BYTES           64u         /* CRX configuration (codec 13 main header) */
#define CRM_SND_MAX_PER_FRAME   1048576u    /* sanity limit on one frame's sound samples */

#ifndef CRM_NO_PLAYBACK_BOXES
#include "crm_preview.h"
/* The XMP and preview boxes of Canon's own CR3/CRM files, after the moov: Canon's CRM reader
 * (CrmPrvw E0440C2E, CrmBody E0440DE8 on the R6 1.9.0) finds them through CTBO entries 1 and
 * 2 and refuses the file without them (seen on the camera: "CrmBody: Unknown Version Error",
 * the prolog size taken as entry 1 minus the moov offset). PRVW as CrmBody reads it: 0x38
 * bytes, +0x18 and +0x28 zero, +0x34 the JPEG size (big-endian), then the JPEG. */
static const uint8_t crm_uuid_xmp[16] =  { 0xbe, 0x7a, 0xcf, 0xcb, 0x97, 0xa9, 0x42, 0xe8, 0x9c, 0x71, 0x99, 0x94, 0x91, 0xe3, 0xaf, 0xac };
static const uint8_t crm_uuid_prvw[16] = { 0xea, 0xf4, 0x2b, 0x5e, 0x1c, 0x98, 0x4b, 0x88, 0xb9, 0xfb, 0xb7, 0xdc, 0x40, 0x6e, 0x4d, 0x16 };
#define CRM_XMP_BOX     (24u + (uint32_t)sizeof(crm_xmp))
#define CRM_PRVW_BOX    (0x38u + (uint32_t)sizeof(crm_preview_jpeg))
#endif

static uint32_t crm_frame_bytes(uint32_t size) { return (CRM_CRX_AT + size + 511u) & ~511u; }
static uint32_t crm_snd_bytes(uint32_t samples) { return (samples * 4u + 511u) & ~511u; }
static uint32_t crm_region_bytes(uint32_t size, uint32_t samples) { return crm_frame_bytes(size) + crm_snd_bytes(samples); }

/* Canon makernote ShotInfo BaseISO code: 32 * log2(iso * 32 / 100), rounded (exiftool Canon.pm),
 * in integers: x = iso * 32 / 100 with 31 fraction bits; k whole stops, then the fraction of a
 * stop is the number of 2^(k + (j + 0.5) / 32) steps x passes. ISO 100 gives 160, ISO 400 224. */
static int crm_base_iso(uint32_t iso)
{
    static const uint32_t half[32] = {
        2170868212u, 2218404036u, 2266980759u, 2316621173u, 2367348571u, 2419186755u,
        2472160047u, 2526293303u, 2581611923u, 2638141863u, 2695909648u, 2754942382u,
        2815267765u, 2876914102u, 2939910317u, 3004285971u, 3070071267u, 3137297074u,
        3205994934u, 3276197082u, 3347936457u, 3421246719u, 3496162267u, 3572718252u,
        3650950594u, 3730896002u, 3812591987u, 3896076880u, 3981389855u, 4068570940u,
        4157661043u, 4248701965u
    };
    const uint64_t one = 1ull << 31;
    if (!iso || iso > 409600u) return 0;
    const uint64_t x = crm_udiv64((uint64_t)iso * (32ull << 31), 100u);
    int k = 0, f = 0;
    if (x >= one)
    {
        while (x >= one << (k + 1)) k++;
        while (f < 32 && x >= (uint64_t)half[f] << k) f++;
    }
    else
    {
        while (x << -k < one) k--;
        while (f < 32 && x << -k >= half[f]) f++;
    }
    return 32 * k + f;
}

/* Movie time base for a frame period: 0 if the period is not one the recorder knows. */
struct crm_rate { uint32_t scale, delta, fps; };
static int crm_rate_for_period(uint32_t period_us, struct crm_rate *r)
{
    static const struct { uint32_t period_us; struct crm_rate rate; } rates[] = {
        { 41708u, { 24000u, 1001u, 24u } },     /* 23.976p */
        { 40000u, { 25000u, 1000u, 25u } },
        { 20000u, { 50000u, 1000u, 50u } },
        { 16683u, { 60000u, 1001u, 60u } },     /* 59.94p */
    };
    for (uint32_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
        if (rates[i].period_us == period_us) { *r = rates[i].rate; return 1; }
    return 0;
}

/* What the header describes besides the frame tables. */
struct crm_movie
{
    uint32_t width, height;
    const uint8_t *cfg;             /* CRM_CFG_BYTES */
    struct crm_rate rate;
    uint32_t qt_time;               /* seconds since 1904-01-01, 0 = unknown */
    uint32_t iso;                   /* 0 = unknown: the template's value stays */
    const char *date19;             /* "YYYY:MM:DD HH:MM:SS" or NULL */
};

/* Bytes one table entry adds, and the count of entries (cnt[0] frames, cnt[1] sound chunks,
 * cnt[2] sound stsc runs). */
static uint32_t crm_ins_bytes(uint32_t kind) { return kind == CRMI_VSIZE ? 4u : kind == CRMI_SSC ? 12u : 8u; }
static uint32_t crm_ins_count(uint32_t kind, const uint32_t cnt[3])
{
    return kind == CRMI_SCO ? cnt[1] : kind == CRMI_SSC ? cnt[2] : cnt[0];
}
/* Template offset a lies in the sound track, which a take without sound leaves out. */
static int crm_cut(uint32_t a, const uint32_t cnt[3]) { return !cnt[1] && a >= CRM_SOUN_AT && a < CRM_SOUN_END; }
/* Output position of template offset a: tables inserted at or before a move it, a left-out
 * sound track moves it back. */
static uint32_t crm_moved(uint32_t a, const uint32_t cnt[3])
{
    uint32_t s = a;
    for (uint32_t k = 0; k < sizeof(crm_ins) / sizeof(crm_ins[0]); k++)
        if (crm_ins[k][0] <= a) s += crm_ins_bytes(crm_ins[k][1]) * crm_ins_count(crm_ins[k][1], cnt);
    if (!cnt[1] && a >= CRM_SOUN_END) s -= CRM_SOUN_END - CRM_SOUN_AT;
    return s;
}
/* Copies template bytes a..b to out + o, around a left-out sound track; returns the new o. */
static uint32_t crm_copy(uint8_t *out, uint32_t o, uint32_t a, uint32_t b, const uint32_t cnt[3])
{
    if (!cnt[1] && a < CRM_SOUN_END && b > CRM_SOUN_AT)
    {
        if (a < CRM_SOUN_AT) { memcpy(out + o, crm_head + a, CRM_SOUN_AT - a); o += CRM_SOUN_AT - a; }
        if (b > CRM_SOUN_END) { memcpy(out + o, crm_head + CRM_SOUN_END, b - CRM_SOUN_END); o += b - CRM_SOUN_END; }
        return o;
    }
    memcpy(out + o, crm_head + a, b - a);
    return o + (b - a);
}

/* Writes CRM_REGION bytes to out for the first n frames. sizes[i]: CRX bytes of frame i;
 * snd: sound samples after each frame, or NULL (no sound). file_bytes: the file length, at
 * least the end of frame n (bytes after it, e.g. a partly written frame, stay inside mdat).
 * Returns 0 if the tables do not fit or a value is out of range. */
static __attribute__((noinline)) int crm_header(uint8_t *out, uint32_t n, const uint32_t *sizes, const uint32_t *snd,
                                                const struct crm_movie *mv, uint64_t file_bytes)
{
    if (!n || !mv || !mv->cfg || !mv->rate.scale) return 0;
    uint64_t end = CRM_REGION, samples = 0;
    uint32_t cnt[3] = { n, 0, 0 }, prev = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        uint32_t a = snd ? snd[i] : 0u;
        if (a > CRM_SND_MAX_PER_FRAME) return 0;
        end += crm_region_bytes(sizes[i], a);
        if (a) { cnt[1]++; samples += a; if (a != prev) cnt[2]++; prev = a; }
    }
    if (end > file_bytes || samples > 0xFFFFFFFFu) return 0;
    if ((uint64_t)sizeof(crm_head) + (uint64_t)CRM_PER_FRAME * n + 8ull * cnt[1] + 12ull * cnt[2] + 24u > CRM_REGION) return 0;

    /* template pieces with the frame tables inserted between them */
    uint32_t o = 0, last = 0;
    for (uint32_t k = 0; k < sizeof(crm_ins) / sizeof(crm_ins[0]); k++)
    {
        uint32_t at = crm_ins[k][0], kind = crm_ins[k][1], chunk = 0;
        uint64_t base = CRM_REGION;
        o = crm_copy(out, o, last, at, cnt);
        last = at;
        prev = 0;
        for (uint32_t i = 0; i < n; i++)
        {
            uint32_t a = snd ? snd[i] : 0u, f = crm_frame_bytes(sizes[i]);
            switch (kind)
            {
                case CRMI_VSIZE:
                    crm_be32(out + o, sizes[i]); o += 4;
                    break;
                case CRMI_SCO:
                    if (a) { crm_be64(out + o, base + f); o += 8; }
                    break;
                case CRMI_SSC:
                    if (a && ++chunk && a != prev)
                    {
                        crm_be32(out + o, chunk); crm_be32(out + o + 4, a); crm_be32(out + o + 8, 1);
                        o += 12; prev = a;
                    }
                    break;
                default:    /* chunk offsets of the video (CRX), timecode and CTMD tracks */
                    crm_be64(out + o, base + (kind == CRMI_VCO ? CRM_CRX_AT : kind == CRMI_MCO ? 8u : 0u)); o += 8;
                    break;
            }
            base += f + crm_snd_bytes(a);
        }
    }
    o = crm_copy(out, o, last, sizeof(crm_head), cnt);

    /* box sizes that grow with the tables */
    for (uint32_t k = 0; k < sizeof(crm_grow) / sizeof(crm_grow[0]); k++)
    {
        if (crm_cut(crm_grow[k][0], cnt)) continue;
        uint8_t *p = out + crm_moved(crm_grow[k][0], cnt);
        crm_be32(p, crm_rd_be32(p) + crm_grow[k][1] * cnt[crm_grow[k][2]]);
    }
    if (!cnt[1])
    {
        uint8_t *p = out + crm_moved(CRM_MOOV_AT, cnt);
        crm_be32(p, crm_rd_be32(p) - (CRM_SOUN_END - CRM_SOUN_AT));
    }

    /* per-take values */
    const uint32_t w = mv->width, h = mv->height, scale = mv->rate.scale, delta = mv->rate.delta, iso = mv->iso;
    for (uint32_t k = 0; k < sizeof(crm_patch) / sizeof(crm_patch[0]); k++)
    {
        if (crm_cut(crm_patch[k][0], cnt)) continue;
        uint8_t *p = out + crm_moved(crm_patch[k][0], cnt);
        switch (crm_patch[k][1])
        {
            case CRMK_N:         crm_be32(p, n); break;
            case CRMK_DUR:       crm_be32(p, n * delta); break;
            case CRMK_QT:        crm_be32(p, mv->qt_time); break;
            case CRMK_SCALE:     crm_be32(p, scale); break;
            case CRMK_DELTA:     crm_be32(p, delta); break;
            case CRMK_W16:       crm_be16(p, w); break;
            case CRMK_H16:       crm_be16(p, h); break;
            case CRMK_WM1:       crm_be16(p, w - 1); break;
            case CRMK_HM1:       crm_be16(p, h - 1); break;
            case CRMK_W1616:     crm_be32(p, w << 16); break;
            case CRMK_H1616:     crm_be32(p, h << 16); break;
            case CRMK_FPS8:      p[0] = (uint8_t)mv->rate.fps; break;
            case CRMK_CTBO_OFF:  crm_be64(p, CRM_REGION - 16u); break;
            case CRMK_CTBO_SIZE: crm_be64(p, file_bytes - (CRM_REGION - 16u)); break;
            case CRMK_CFG:       memcpy(p, mv->cfg, CRM_CFG_BYTES); break;
            /* Exif ISO / RecommendedExposureIndex, dates: the template's when not known */
            case CRMK_ISO16:     if (iso) crm_le16(p, iso < 65535u ? iso : 65535u); break;
            case CRMK_ISO32:     if (iso) crm_le32(p, iso); break;
            case CRMK_DATE19:    if (mv->date19) memcpy(p, mv->date19, 19); break;
            case CRMK_BASEISO16: if (iso) crm_le16(p, (uint32_t)crm_base_iso(iso)); break;
            /* sound: samples, track duration in the movie time scale, chunks, stsc runs */
            case CRMK_SN:        crm_be32(p, (uint32_t)samples); break;
            case CRMK_SDUR:      crm_be32(p, (uint32_t)crm_udiv64(samples * scale + CRM_SND_RATE / 2u, CRM_SND_RATE)); break;
            case CRMK_SCO_N:     crm_be32(p, cnt[1]); break;
            case CRMK_SSC_N:     crm_be32(p, cnt[2]); break;
            default:             return 0;
        }
    }

    /* the makernote model id (see CRM_CMT3_MODEL_ID) */
    crm_le32(out + crm_moved(CRM_CMT3_MODEL_AT, cnt), CRM_CMT3_MODEL_ID);

#ifndef CRM_NO_PLAYBACK_BOXES
    /* CNOP {CNMI: model id} at the end of the moov's Canon uuid (85c0b687, where CNCV and THMB
     * are): Canon's CRM reader takes the model id from it (GetCnopAtomInfo E0441558) and the
     * player plays a CRM only with the camera's own id (E04EC30A). CMT3 keeps the R5 id, which
     * Resolve reads. The boxes after the uuid move 20 bytes on: nothing in the header points
     * into the header (sample offsets point past the region, CTBO's XMP and PRVW follow). */
    static const uint8_t canon_uuid[16] = { 0x85, 0xc0, 0xb6, 0x87, 0x82, 0x0f, 0x11, 0xe0, 0x81, 0x11, 0xf4, 0xce, 0x46, 0x2b, 0x6a, 0x48 };
    const uint32_t u = CRM_MOOV_AT + 8u, cnop = 20u;
    if (!memcmp(out + CRM_MOOV_AT + 4, "moov", 4) && !memcmp(out + u + 4, "uuid", 4) && !memcmp(out + u + 8, canon_uuid, 16)
        && u + crm_rd_be32(out + u) <= o && CRM_REGION - 16u - o >= cnop + 8u)
    {
        uint32_t end = u + crm_rd_be32(out + u);
        memmove(out + end + cnop, out + end, o - end);
        uint8_t *c = out + end;
        crm_be32(c, cnop); memcpy(c + 4, "CNOP", 4);
        crm_be32(c + 8, 12); memcpy(c + 12, "CNMI", 4);
        crm_be32(c + 16, CRM_MODEL_R6);
        crm_be32(out + u, crm_rd_be32(out + u) + cnop);
        crm_be32(out + CRM_MOOV_AT, crm_rd_be32(out + CRM_MOOV_AT) + cnop);
        o += cnop;
    }

    /* XMP and preview after the moov; CTBO (in the moov's first uuid, before the tables that
     * grow) entries 1 and 2 point at them: {index, offset, size}, big-endian, 20 bytes each */
    uint8_t *ctbo = 0;
    for (uint32_t i = CRM_MOOV_AT; i + 4u <= 0x200u; i++)
        if (!memcmp(out + i, "CTBO", 4)) { ctbo = out + i + 4; break; }
    if (ctbo && crm_rd_be32(ctbo) >= 2u && crm_rd_be32(ctbo + 4) == 1u && crm_rd_be32(ctbo + 24) == 2u
        && CRM_REGION - 16u - o >= CRM_XMP_BOX + CRM_PRVW_BOX + 8u)
    {
        uint8_t *x = out + o;
        crm_be32(x, CRM_XMP_BOX); memcpy(x + 4, "uuid", 4); memcpy(x + 8, crm_uuid_xmp, 16);
        memcpy(x + 24, crm_xmp, sizeof(crm_xmp));
        crm_be64(ctbo + 8, o); crm_be64(ctbo + 16, CRM_XMP_BOX);
        o += CRM_XMP_BOX;
        uint8_t *p = out + o;
        memset(p, 0, 0x38);
        crm_be32(p, CRM_PRVW_BOX); memcpy(p + 4, "uuid", 4); memcpy(p + 8, crm_uuid_prvw, 16);
        crm_be32(p + 0x1C, 1);
        crm_be32(p + 0x20, CRM_PRVW_BOX - 0x20u); memcpy(p + 0x24, "PRVW", 4);
        crm_be16(p + 0x2C, 1); crm_be16(p + 0x2E, CRM_PREVIEW_W);
        crm_be16(p + 0x30, CRM_PREVIEW_H); crm_be16(p + 0x32, 1);
        crm_be32(p + 0x34, (uint32_t)sizeof(crm_preview_jpeg));
        memcpy(p + 0x38, crm_preview_jpeg, sizeof(crm_preview_jpeg));
        crm_be64(ctbo + 28, o); crm_be64(ctbo + 36, CRM_PRVW_BOX);
        o += CRM_PRVW_BOX;
    }
#endif

    /* free box up to the mdat header in the last 16 bytes of the region */
    uint32_t free_bytes = CRM_REGION - 16u - o;
    crm_be32(out + o, free_bytes); memcpy(out + o + 4, "free", 4); memset(out + o + 8, 0, free_bytes - 8);
    uint8_t *m = out + CRM_REGION - 16u;
    crm_be32(m, 1); memcpy(m + 4, "mdat", 4); crm_be64(m + 8, file_bytes - (CRM_REGION - 16u));
    return 1;
}

#endif
