/* Before anything is changed in Canon's program: is it the known one, and our copy of its lists of memory users. See cine_waveform.h */
#include "cine_waveform_inside.h"

/* The CRC-32 of some bytes, to compare them with the ones that we know.
 * get: reads one byte. from: the first one. bytes: how many. */
static uint32_t region_crc32(uint32_t (*get)(uint32_t), uint32_t from, uint32_t bytes)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < bytes; i++)
        crc = cine_crc32_byte_add(crc, get(from + i));
    return ~crc;
}

/* Which part of Canon's program is not the known one? Returns where the first one begins, for the log. 0: all of CINE_REGIONS are as expected. */
uint32_t cine_program_difference(void)
{
    static const struct region { uint32_t address, bytes, crc; } regions[] = CINE_REGIONS;
    for (uint32_t i = 0; i < LENGTH(regions); i++)
        if (region_crc32(byte, regions[i].address, regions[i].bytes) != regions[i].crc)
            return regions[i].address;
    return 0;
}

/* Is Canon's program the one for which this module was written? Without a yes nothing is changed. It reads some kilobytes, so
 * cine_canon_is_known() keeps the answer. */
uint32_t cine_program_is_known(void)
{
    return !cine_program_difference();
}

/* Canon has one list for each memory window: the numbers of the parts of the camera that may use it, two in a word, by priority. The
 * writer of the waveform unit is in none of them, and Canon stops the camera when it writes all the same. In our copy it stands in
 * window 2. The numbers behind it move one place, up to the first free one, so none is lost. The copy is made in the camera. */
uint32_t cine_lists[CINE_LISTS_WORDS];
#define WINDOW_2_FIRST 100u
#define WINDOW_2_END   200u
#define BEFORE 0x8Du
#define WRITER 0x46u
#define AFTER  0x48u
#define FREE   0x17Fu

/* Byte n of our copy of Canon's lists, for region_crc32(). */
static uint32_t read_list_byte(uint32_t n)
{
    return cine_lists[n / 4u] >> 8u * (n % 4u) & 0xFFu;
}

/* Entry n of our copy of Canon's lists: the number of a part of the chip that may use this memory. */
static uint32_t read_entry(uint32_t n)
{
    return cine_lists[n / 2u] >> 16u * (n % 2u) & 0xFFFFu;
}

/* Writes entry n of our copy of Canon's lists. number: the part of the chip that may use this memory. */
static void write_entry(uint32_t n, uint32_t number)
{
    const uint32_t shift = 16u * (n % 2u);
    cine_lists[n / 2u] = (cine_lists[n / 2u] & ~(0xFFFFu << shift)) | number << shift;
}

/* Makes our copy of Canon's lists of memory users, with the right for the waveform unit to write into the memory of the maps. Canon still reads
 * its own lists until cine_hooks_driver.c gives it the address of this copy.
 * Returns 1: cine_lists is ready. 0: Canon's lists are not the known ones, or have no free place. Then nothing may be changed. */
uint32_t cine_lists_make(void)
{
    const uint32_t canon = word(CINE_LIST_WORD);
    if ((canon & 3u) || canon < 0xE0000000u || canon > 0xF0000000u)
        return 0;
    for (uint32_t i = 0; i < CINE_LISTS_WORDS; i++)
        cine_lists[i] = word(canon + 4u * i);
    if (region_crc32(read_list_byte, 0, 4u * CINE_LISTS_WORDS) != CINE_LIST_CRC)
        return 0;
    uint32_t at = 0, empty = 0;
    for (uint32_t n = WINDOW_2_FIRST; n < WINDOW_2_END; n++)
    {
        const uint32_t number = read_entry(n);
        if (number == WRITER || (number == AFTER && at))
            return 0;
        if (number == AFTER)
            at = n;
        if (number == FREE && at && !empty)
            empty = n;
    }
    if (at <= WINDOW_2_FIRST || !empty || read_entry(at - 1u) != BEFORE)
        return 0;
    for (uint32_t n = empty; n > at; n--)
        write_entry(n, read_entry(n - 1u));
    write_entry(at, WRITER);
    return 1;
}
