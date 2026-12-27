// The queue between the GP thread and the texture program on an SPU (texjob.c, txspu.c), as vx_shared.h's.
#ifndef PS3_GX_TX_SHARED_H
#define PS3_GX_TX_SHARED_H

#include <stdint.h>

#define TX_JOBS 64
// Tile rows of the tallest texture: 1024 lines of 4-line tiles.
#define TX_ROWS 256
// The largest tile row in GX memory (1024 texels of RGBA8), and decoded (1024 texels, 8 lines).
#define TX_MAX_IN (16u << 10)
#define TX_MAX_OUT (32u << 10)

enum { TX_SCAN, TX_DECODE };

// src and out are 16-byte aligned, row_bytes and pitch multiples of 16 (GX tiles are 32 bytes or more).
typedef struct TxJob {
    uint32_t op;
    uint32_t src, row_bytes, rows; // tile rows in GX memory
    uint32_t out;                  // TX_SCAN: a hash per row; TX_DECODE: the A8R8G8B8 lines
    uint32_t pitch;
    uint16_t width, fmt;
    uint32_t lines; // per tile row
} __attribute__((aligned(16))) TxJob;

// The PPU writes the first line and the jobs, the SPU the second line.
typedef struct TxShared {
    uint32_t head; // jobs queued
    uint32_t ppu_pad[31];
    uint32_t tail; // jobs finished
    uint32_t spu_pad[31];
    TxJob job[TX_JOBS];
} __attribute__((aligned(128))) TxShared;

typedef uint32_t TxLanes __attribute__((vector_size(16)));

// The hash of one tile row, the same on the PPU and the SPU. Each step is reversible, so one changed word always
// changes it.
static inline uint32_t tx_row_hash(const void* row, uint32_t bytes)
{
    const TxLanes* w = row;
    union {
        TxLanes v;
        uint32_t u[4];
    } h = { { 0x811C9DC5, 0x01000193, 0x9E3779B1, 0x85EBCA77 } };
    uint32_t i, r = 0;

    for (i = 0; i < bytes / 16; i++) {
        TxLanes v = h.v ^ w[i];

        v += v << 3;
        h.v = v << 13 | v >> 19;
    }
    for (i = 0; i < 4; i++) {
        r = (r ^ h.u[i]) * 16777619u;
        r = r << 13 | r >> 19;
    }
    return r;
}

#endif
