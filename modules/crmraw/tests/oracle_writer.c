/* The original recorder's header writer (Lucian Paraian, GPL), built in its own unit
 * because it uses the same names as crm_writer.h. ORACLE_DIR (tests/Makefile) points to
 * its platform/R6.190 directory. */
#include <stdint.h>
#include "r6_crm_writer.h"

int oracle_header(uint8_t *out, uint32_t n, const uint32_t *sizes, const uint32_t *snd, uint32_t w, uint32_t h,
                  const uint8_t *cfg, uint32_t scale, uint32_t delta, uint32_t fps,
                  uint32_t qt, uint32_t iso, const char *date19, uint64_t file_bytes)
{
    return crm_header(out, n, sizes, snd, w, h, cfg, scale, delta, fps, qt, iso, date19, file_bytes);
}

int oracle_base_iso(uint32_t iso) { return crm_base_iso(iso); }
