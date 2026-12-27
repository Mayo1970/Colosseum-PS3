// The texture program on an SPU: hashes the tile rows of a GX texture, or decodes them for the RSX (texjob.h).
#include <stddef.h>

#include "texdec.h"
#include "tx_shared.h"
#include "vxspu_io.h"

static uint8_t line[128] __attribute__((aligned(128)));
static TxJob job;
static uint32_t hashes[TX_ROWS] __attribute__((aligned(16)));
static uint8_t in[TX_MAX_IN] __attribute__((aligned(128)));
static uint8_t out[TX_MAX_OUT] __attribute__((aligned(128)));

static void scan(void)
{
    uint32_t per = TX_MAX_IN / job.row_bytes, r, i;

    for (r = 0; r < job.rows; r += per) {
        uint32_t n = job.rows - r < per ? job.rows - r : per;

        vxio_get(in, job.src + r * job.row_bytes, n * job.row_bytes);
        for (i = 0; i < n; i++) {
            hashes[r + i] = tx_row_hash(in + i * job.row_bytes, job.row_bytes);
        }
    }
    vxio_put(hashes, job.out, (job.rows * 4 + 15) & ~15u);
}

static void decode(void)
{
    uint32_t bytes = job.pitch * job.lines, r;

    for (r = 0; r < job.rows; r++) {
        vxio_get(in, job.src + r * job.row_bytes, job.row_bytes);
        tex_decode((u32*) (void*) out, job.pitch, in, job.fmt, job.width, job.lines, NULL, 0, 0);
        vxio_put(out, job.out + r * bytes, bytes);
    }
}

// Runs under vxspu_cell.c's main; shared_ea is the TxShared block.
void vx_spu_main(uint32_t shared_ea)
{
    uint32_t tail = 0;

    for (;;) {
        vxio_get(line, shared_ea, sizeof(line));
        if (*(const uint32_t*) (const void*) line == tail) {
            vxio_wait_us(2);
            continue;
        }
        vxio_get(&job, shared_ea + offsetof(TxShared, job) + tail % TX_JOBS * sizeof(TxJob), sizeof(TxJob));
        if (job.op == TX_SCAN) {
            scan();
        } else {
            decode();
        }
        // After the output: each transfer above is done before the next one starts.
        *(uint32_t*) (void*) line = ++tail;
        vxio_put(line, shared_ea + offsetof(TxShared, tail), 16);
    }
}
