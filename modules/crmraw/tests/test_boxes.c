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
    struct crm_movie mv = { 4352, 2448, cfg, { 0, 0, 0 }, 0, 400, "2026:12:09 20:00:00" };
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

    /* XMP: the packet, after the 24-byte uuid header (CrmBody: offset + 24, size - 24) */
    CHECK(!memcmp(out + xmp + 24, "<?xpacket begin=", 16));
    CHECK(!memcmp(out + xmp + crm_rd_be32(out + xmp) - 19, "<?xpacket end='w'?>", 19));

    free(out); free(sizes); free(snd);
}

int main(void)
{
    one(1, 0);
    one(266, 0);
    one(249, 1);
    one(5000, 1);
    printf("test_boxes: %d failures\n", failures);
    return failures != 0;
}
