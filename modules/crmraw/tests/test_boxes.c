/* PC test of the XMP and preview boxes crm_writer.h puts after the moov for Canon's playback:
 * CTBO entries 1 and 2 point at them, the boxes read as Canon's CrmBody (E0440DE8) reads them,
 * and the free box and the mdat header still close the header region. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "../crm_writer.h"

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint64_t rd64(const uint8_t *p) { return (uint64_t)crm_rd_be32(p) << 32 | crm_rd_be32(p + 4); }

/* the CMT3 TIFF of a buffer: its start and length, 0 if none */
static const uint8_t *cmt3_of(const uint8_t *b, uint32_t len, uint32_t *tiff)
{
    for (uint32_t i = 0; i + 8 <= len && i < 0x8000; i++)
        if (!memcmp(b + i + 4, "CMT3", 4)) { *tiff = crm_rd_be32(b + i) - 8u; return b + i + 8; }
    return 0;
}
static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }

/* entry of tag in the IFD (count n at t+ifd), 0 if none */
static const uint8_t *tiff_entry(const uint8_t *t, uint32_t tag)
{
    uint32_t ifd = crm_rd_le32(t + 4), n = le16(t + ifd);
    for (uint32_t i = 0; i < n; i++) if (le16(t + ifd + 2 + 12 * i) == tag) return t + ifd + 2 + 12 * i;
    return 0;
}
static const uint8_t *tiff_data(const uint8_t *t, const uint8_t *e, uint32_t *len)
{
    uint32_t sz = crm_tiff_size(le16(e + 2)), cnt = crm_rd_le32(e + 4);
    *len = sz * cnt;
    return *len > 4 ? t + crm_rd_le32(e + 8) : e + 8;
}

/* SHORT arrays of CMT3 the writer fills from the shot: 1 for a patched index, 0 for one kept
 * from the template, -1 for a tag it leaves alone */
static int shot_patched(uint32_t tag, uint32_t i)
{
    switch (tag)
    {
    case 0x0001: return i >= 22 && i <= 27;                     /* CameraSettings: lens */
    case 0x0002: return i == 1;                                 /* FocalLength */
    case 0x0004: return i == 2 || i == 4 || i == 5 || i == 21 || i == 22;  /* ShotInfo */
    case 0x0093: return i == 61;                                /* FileInfo RFLensType */
    default: return -1;
    }
}

/* CMT3 after the writer: entries sorted and in bounds, every template tag with the same data,
 * MovieDescEx with the file size */
static void check_cmt3(const uint8_t *out, uint64_t file_bytes)
{
    uint32_t tl = 0, ol = 0;
    const uint8_t *tt = cmt3_of(crm_head, sizeof(crm_head), &tl), *ot = cmt3_of(out, 0x10000, &ol);
    CHECK(tt && ot);
    if (!tt || !ot) return;
    uint32_t ifd = crm_rd_le32(ot + 4), n = le16(ot + ifd), prev = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t *e = ot + ifd + 2 + 12 * i;
        uint32_t tag = le16(e), len;
        const uint8_t *d = tiff_data(ot, e, &len);
        CHECK(i == 0 || tag > prev);
        CHECK(d >= ot && d + len <= ot + ol);
        prev = tag;
    }
    uint32_t tn = le16(tt + crm_rd_le32(tt + 4));
    CHECK(n == tn + 1);
    for (uint32_t i = 0; i < tn; i++)
    {
        const uint8_t *te = tt + crm_rd_le32(tt + 4) + 2 + 12 * i, *oe = tiff_entry(ot, le16(te));
        uint32_t a, b;
        CHECK(oe != 0);
        if (!oe) continue;
        const uint8_t *td = tiff_data(tt, te, &a), *od = tiff_data(ot, oe, &b);
        if (le16(te) == 0x0010) continue;       /* the model id: written by the writer */
        if (le16(te) == 0x0004 && a >= 6) CHECK(le16(od + 4) == (uint32_t)crm_base_iso(400));
        if (a == b && le16(te + 2) == 3 && shot_patched(le16(te), 0) >= 0)
        {   /* the shot's own values (and ShotInfo's BaseISO): the rest as in the template */
            for (uint32_t k = 0; k < a / 2; k++)
                if (!shot_patched(le16(te), k) && le16(td + 2 * k) != le16(od + 2 * k))
                { printf("  tag 0x%04x [%u] differs from the template\n", le16(te), k); failures++; }
            continue;
        }
        if (le16(te) == 0x0095 || le16(te) == 0x0035) continue;     /* LensModel, TimeInfo: the shot's */
        if (a != b || memcmp(td, od, a))
        {
            uint32_t k = 0;
            while (k < a && k < b && td[k] == od[k]) k++;
            printf("  tag 0x%04x differs from the template at +%u (len %u/%u)\n", le16(te), k, a, b);
            failures++;
        }
    }
    const uint8_t *m = tiff_entry(ot, 0x0034);
    CHECK(m && le16(m + 2) == 4 && crm_rd_le32(m + 4) == 47);
    if (m)
    {
        uint32_t len;
        const uint8_t *d = tiff_data(ot, m, &len);
        CHECK(len == 188 && crm_rd_le32(d) == 188 && crm_rd_le32(d + 0x94) == 0x43524157u);
        CHECK(file_bytes < 0x100000000ull ? crm_rd_le32(d + 0x70) == (uint32_t)file_bytes
                                          : crm_rd_le32(d + 0x70) == 0 && (crm_rd_le32(d + 0xA0) | (uint64_t)crm_rd_le32(d + 0xA4) << 32) == file_bytes);
        CHECK(crm_rd_le32(d + 0xB8) == 131072u);
    }
}

static void one(uint32_t n, int sound)
{
    static uint8_t cfg[CRM_CFG_BYTES];
    uint32_t *sizes = malloc(n * 4), *snd = malloc(n * 4);
    uint64_t file_bytes = CRM_REGION;
    for (uint32_t i = 0; i < n; i++)
    {
        sizes[i] = 2000000u + i * 17u;
        snd[i] = sound ? 1920u : 0u;
        file_bytes += crm_region_bytes(sizes[i], snd[i]);
    }
    uint8_t *out = calloc(1, CRM_REGION);
    /* EF 24mm f/2.8 at f/4.5, 1/60 s: ML's raw 103 (Tv 47/8) and 43 (Av 35/8); f/2.8-f/22 */
    /* with sound a name longer than the template's Exif LensModel: the text moves to the TIFF's end */
    const char *lens = sound ? "24-70mm F2.8 DG OS HSM | Art 01 and some more text" : "EF24mm f/2.8 IS USM";
    /* the time zone: with sound Canon's Paris with daylight saving, else unknown */
    const struct crm_shot shot = { 1, 60, 47, 35, 45, 24, 71, 28, 24, 24, 24, 0x0094, lens, sound, sound ? 60 : 0, sound, sound ? 19 : 0 };
    struct crm_movie mv = { 4352, 2448, cfg, { 0, 0, 0 }, 3850000000u, 400, "2026:12:09 20:00:00", 131072u, &shot };
    CHECK(crm_rate_for_period(40000, &mv.rate));
    CHECK(crm_header(out, n, sizes, sound ? snd : 0, &mv, file_bytes));

    /* top level: ftyp, moov, uuid XMP, uuid PRVW, free up to the mdat header */
    uint32_t at = 0;
    CHECK(!memcmp(out + 4, "ftyp", 4)); at += crm_rd_be32(out);
    CHECK(!memcmp(out + at + 4, "moov", 4)); at += crm_rd_be32(out + at);
    uint32_t xmp = at;
    CHECK(!memcmp(out + at + 4, "uuid", 4) && !memcmp(out + at + 8, crm_uuid_xmp, 16));
    at += crm_rd_be32(out + at);
    uint32_t prvw = at;
    CHECK(!memcmp(out + at + 4, "uuid", 4) && !memcmp(out + at + 8, crm_uuid_prvw, 16));
    at += crm_rd_be32(out + at);
    CHECK(!memcmp(out + at + 4, "free", 4) && at + crm_rd_be32(out + at) == CRM_REGION - 16u);
    CHECK(!memcmp(out + CRM_REGION - 12u, "mdat", 4));

    /* CTBO: 1 XMP, 2 PRVW, 3 mdat */
    const uint8_t *c = 0;
    for (uint32_t i = 0; i + 4 <= 0x200; i++) if (!memcmp(out + i, "CTBO", 4)) { c = out + i + 4; break; }
    CHECK(c != 0);
    if (c)
    {
        CHECK(crm_rd_be32(c + 4) == 1 && rd64(c + 8) == xmp && rd64(c + 16) == crm_rd_be32(out + xmp));
        CHECK(crm_rd_be32(c + 24) == 2 && rd64(c + 28) == prvw && rd64(c + 36) == crm_rd_be32(out + prvw));
        CHECK(crm_rd_be32(c + 44) == 3 && rd64(c + 48) == CRM_REGION - 16u);
    }

    /* the preview as CrmBody reads its first 0x38 bytes */
    const uint8_t *p = out + prvw;
    CHECK(p[0x18] == 0 && p[0x28] == 0);
    CHECK(!memcmp(p + 0x24, "PRVW", 4) && crm_rd_be32(p + 0x20) == crm_rd_be32(p) - 0x20u);
    uint32_t jl = crm_rd_be32(p + 0x34);
    CHECK(jl == sizeof(crm_preview_jpeg) && 0x38u + jl == crm_rd_be32(p));
    CHECK(p[0x38] == 0xFF && p[0x39] == 0xD8 && p[0x38 + jl - 2] == 0xFF && p[0x38 + jl - 1] == 0xD9);
    CHECK(crm_rd_be32(p + 0x2C) == (1u << 16 | CRM_PREVIEW_W) && crm_rd_be32(p + 0x30) == (CRM_PREVIEW_H << 16 | 1u));

    /* the moov's Canon uuid: its children end exactly at its end, the last one CNOP{CNMI = R6} */
    const uint32_t u = CRM_MOOV_AT + 8u, usz = crm_rd_be32(out + u);
    CHECK(!memcmp(out + u + 4, "uuid", 4) && u + usz <= xmp);
    uint32_t ch = u + 24u, last = 0;
    while (ch + 8u <= u + usz && crm_rd_be32(out + ch) >= 8u) { last = ch; ch += crm_rd_be32(out + ch); }
    CHECK(ch == u + usz);
    CHECK(last && !memcmp(out + last + 4, "CNOP", 4) && crm_rd_be32(out + last) == 20u);
    CHECK(last && !memcmp(out + last + 12, "CNMI", 4) && crm_rd_be32(out + last + 8) == 12u && crm_rd_be32(out + last + 16) == CRM_MODEL_R6);
    /* CMT3 keeps the R5 id (Resolve) */
    int cmt3 = 0;
    for (uint32_t i = u; i + 4 <= u + usz; i++) if (!memcmp(out + i, "CMT3", 4)) { cmt3 = 1; break; }
    CHECK(cmt3);

    check_cmt3(out, file_bytes);

    /* exposure and lens */
    uint32_t len;
    uint8_t *t = crm_cmt_tiff(out, CRM_REGION, "CMT2", &len), *q;
    CHECK(t != 0);
    if (t)
    {
        CHECK((q = crm_tiff_tag(t, len, 0x829A, 5, 1)) && crm_rd_le32(q) == 1 && crm_rd_le32(q + 4) == 60);
        CHECK((q = crm_tiff_tag(t, len, 0x829D, 5, 1)) && crm_rd_le32(q) == 45 && crm_rd_le32(q + 4) == 10);
        CHECK((q = crm_tiff_tag(t, len, 0x9201, 10, 1)) && crm_rd_le32(q) == 47 && crm_rd_le32(q + 4) == 8);
        CHECK((q = crm_tiff_tag(t, len, 0x920A, 5, 1)) && crm_rd_le32(q) == 24 && crm_rd_le32(q + 4) == 1);
        CHECK((q = crm_tiff_tag(t, len, 0xA432, 5, 4)) && crm_rd_le32(q + 8) == 24 && crm_rd_le32(q + 16) == 28 && crm_rd_le32(q + 20) == 10);
        CHECK((q = crm_tiff_tag(t, len, 0xA434, 2, 1)) && !strcmp((const char *)q, lens) && !((q - t) & 1));
        CHECK((q = crm_tiff_tag(t, len, 0x829A, 5, 1)) && crm_rd_le32(q) == 1);    /* the rest still in place */
        for (uint32_t tag = 0x9010; tag <= 0x9012; tag++)
            CHECK((q = crm_tiff_tag(t, len, tag, 2, 7)) && !strcmp((const char *)q, sound ? "+02:00" : "   :  ") && !((q - t) & 1));
        for (uint32_t tag = 0x9290; tag <= 0x9292; tag++)
            CHECK((q = crm_tiff_tag(t, len, tag, 2, 3)) && !strcmp((const char *)q, "00"));
    }
    t = crm_cmt_tiff(out, CRM_REGION, "CMT3", &len);
    CHECK(t != 0);
    if (t)
    {
        CHECK((q = crm_tiff_tag(t, len, 0x0095, 2, 1)) && !strcmp((const char *)q, lens));
        /* TimeInfo: Paris with daylight saving, or the template's London */
        CHECK((q = crm_tiff_tag(t, len, 0x0035, 4, 4)) && crm_rd_le32(q) == 16 && crm_rd_le32(q + 4) == (sound ? 60u : 0u)
              && crm_rd_le32(q + 8) == (sound ? 19u : 20u) && crm_rd_le32(q + 12) == (sound ? 60u : 0u));
        CHECK((q = crm_tiff_tag(t, len, 0x0004, 3, 23)) && le16(q + 2 * 22) == 47 * 4 && le16(q + 2 * 21) == 35 * 4);
        CHECK((q = crm_tiff_tag(t, len, 0x0001, 3, 28)) && le16(q + 2 * 22) == 0x0094 && le16(q + 2 * 23) == 24
              && le16(q + 2 * 26) == 24 * 4 && le16(q + 2 * 27) == 71 * 4);
        CHECK((q = crm_tiff_tag(t, len, 0x0093, 3, 62)) && le16(q + 2 * 61) == 0);
        CHECK(crm_tiff_tag(t, len, 0x0010, 4, 1) && crm_rd_le32(crm_tiff_tag(t, len, 0x0010, 4, 1)) == CRM_MODEL_R5);
    }
    /* the header region for a look with exiftool: CRM_DUMP=path ./test_boxes */
    if (n == 249 && getenv("CRM_DUMP"))
    {
        FILE *f = fopen(getenv("CRM_DUMP"), "wb");
        if (f) { fwrite(out, 1, CRM_REGION, f); fclose(f); }
    }

    /* XMP: the packet, after the 24-byte uuid header (CrmBody: offset + 24, size - 24) */
    CHECK(!memcmp(out + xmp + 24, "<?xpacket begin=", 16));
    CHECK(!memcmp(out + xmp + crm_rd_be32(out + xmp) - 19, "<?xpacket end='w'?>", 19));

    free(out); free(sizes); free(snd);
}

/* the per-frame CTMD: focal length, FNumber, ExposureTime and the makernotes' lens */
static void ctmd_shot(void)
{
    static uint8_t c[CRM_CTMD_BYTES];
    memcpy(c, crm_ctmd, sizeof(c));
    /* New York, no daylight saving: a negative offset */
    const struct crm_shot shot = { 1, 60, 48, 35, 45, 24, 72, 28, 24, 24, 70, 0x0470, "24-70mm F2.8 DG OS HSM | Art 01", 1, -300, 0, 27 };
    crm_ctmd_shot(c, sizeof(c), &shot);
    int focal = 0, expo = 0, notes = 0;
    for (uint32_t o = 0; o + 12u <= sizeof(c); o += crm_rd_le32(c + o))
    {
        const uint32_t sz = crm_rd_le32(c + o), type = le16(c + o + 4);
        if (sz < 12u) break;
        const uint8_t *d = c + o + 12;
        if (type == 4) { focal = 1; CHECK(le16(d) == 24 && le16(d + 2) == 1); }
        if (type == 5) { expo = 1; CHECK(le16(d) == 45 && le16(d + 2) == 10 && le16(d + 4) == 1 && le16(d + 6) == 60); }
        if (type >= 7 && type <= 9)
            for (uint32_t b = 0; b + 16u <= sz - 12u && crm_rd_le32(d + b) >= 8u; b += crm_rd_le32(d + b))
            {
                if (crm_rd_le32(d + b + 4) != 0x927Cu) continue;
                uint8_t *t = (uint8_t *)d + b + 8, *q;
                const uint32_t len = crm_rd_le32(d + b) - 8u;
                notes++;
                if ((q = crm_tiff_tag(t, len, 0x0001, 3, 28))) CHECK(le16(q + 2 * 22) == 0x0470 && le16(q + 2 * 23) == 70);
                if ((q = crm_tiff_tag(t, len, 0x0004, 3, 23))) CHECK(le16(q + 2 * 21) == 35 * 4 && le16(q + 2 * 22) == 48 * 4);
                if ((q = crm_tiff_tag(t, len, 0x0093, 3, 62))) CHECK(le16(q + 2 * 61) == 0);
                if ((q = crm_tiff_tag(t, len, 0x0095, 2, 1))) CHECK(!strcmp((const char *)q, shot.lens));
                if ((q = crm_tiff_tag(t, len, 0x0035, 4, 4)))
                    CHECK((int32_t)crm_rd_le32(q + 4) == -300 && crm_rd_le32(q + 8) == 27 && crm_rd_le32(q + 12) == 0);
            }
    }
    CHECK(focal && expo && notes == 3);
    /* the ISO and the time CRM_CTMD_EXPO_AT and CRM_CTMD_TIME_AT point at stay where they were */
    CHECK(!memcmp(c + CRM_CTMD_EXPO_AT + 8, crm_ctmd + CRM_CTMD_EXPO_AT + 8, 4));
    CHECK(!memcmp(c, crm_ctmd, 56) && le16(c + CRM_CTMD_BASEISO_AT) == le16(crm_ctmd + CRM_CTMD_BASEISO_AT));
}

int main(void)
{
    ctmd_shot();
    one(1, 0);
    one(266, 0);
    one(249, 1);
    one(5000, 1);
    printf("test_boxes: %d failures\n", failures);
    return failures != 0;
}
