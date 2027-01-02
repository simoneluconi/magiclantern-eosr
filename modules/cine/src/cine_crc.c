/* CRC-32 as zlib counts it, four bits at a time: for the parts of Canon's program that the module changes or calls, and for the memory of the maps. It
 * finds each change of up to 32 bits in a row, and misses another one in 4 billion cases once. Begins with 0xFFFFFFFF, zlib's number is ~crc */
#include "cine_waveform.h"

/* Adds bits to the sum, four at a time. crc: the sum so far with the new bits already in it. times: how many times four. */
static uint32_t add_nibbles(uint32_t crc, uint32_t times)
{
    static const uint32_t part[16] =
    {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
    };
    for (uint32_t i = 0; i < times; i++)
        crc = crc >> 4 ^ part[crc & 15u];
    return crc;
}

/* Adds a word of 32 bits to the sum, its lowest byte first. Returns the new sum. */
uint32_t cine_crc32_word_add(uint32_t crc, uint32_t word) { return add_nibbles(crc ^ word, 8); }

/* Adds one byte to the sum. Returns the new sum. */
uint32_t cine_crc32_byte_add(uint32_t crc, uint32_t byte) { return add_nibbles(crc ^ byte, 2); }
