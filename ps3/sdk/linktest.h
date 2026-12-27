// The delay test for a Game Boy Advance link over Wi-Fi: the PS3 (linktest_cell.c) sends the calls of the game's
// link code to a PSP (tools/linktest) and times the answers. Only in builds with LINKTEST=1.
#ifndef PS3_SDK_LINKTEST_H
#define PS3_SDK_LINKTEST_H

#include <stdint.h>

#define LINKTEST_PORT 18195
#define LINKTEST_MAGIC 0x504B4C54u

// The first four are the calls of the SDK's GBA library. LT_HELLO comes from the PSP, by broadcast.
enum { LT_RESET, LT_STATUS, LT_READ, LT_WRITE, LT_KEYS, LT_BLOCK, LT_LOAD, LT_TEXT, LT_HELLO };

// Big-endian words: magic, type, number of the request, value. Data follows (LT_BLOCK, LT_TEXT).
// The answer has the same type and number, then the words taken so far and their checksum.
#define LT_HEAD 16
#define LT_ANSWER 20
#define LT_BLOCK_WORDS 256
#define LT_MAX (LT_HEAD + LT_BLOCK_WORDS * 4)

static inline uint32_t lt_get(const uint8_t* p)
{
    return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3];
}

static inline void lt_put(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t) (v >> 24);
    p[1] = (uint8_t) (v >> 16);
    p[2] = (uint8_t) (v >> 8);
    p[3] = (uint8_t) v;
}

static inline uint32_t lt_sum(uint32_t sum, uint32_t word)
{
    return sum * 31 + word;
}

void ps3_linktest_start(void);

#endif
