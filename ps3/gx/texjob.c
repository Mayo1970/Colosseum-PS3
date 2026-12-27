// See texjob.h.
#include "texjob.h"

#include <malloc.h>
#include <stdint.h>
#include <string.h>

#include "../os/prof.h"
#include "../os/sync.h"
#include "../os/udplog.h"

// A wait that lasts longer means the SPU is gone: the work goes back to the PPE.
#define WAIT_LIMIT_US 500000u

static TxShared* sh;
static u32 head;
static bool running;
static u32 hashes[TX_ROWS] __attribute__((aligned(128)));

void tx_init(void)
{
    sh = memalign(128, sizeof(TxShared));
    if (sh != NULL && ((uintptr_t) sh >> 32) == 0) {
        memset(sh, 0, sizeof(*sh));
        running = tx_start(sh);
    }
    ps3_log("tx: texture updates on %s\n", running ? "an SPU" : "the PPE");
}

// Waits until at most left jobs are unfinished. False when the SPU stopped.
static bool wait_jobs(u32 left)
{
    static PsMutex m = PS_MUTEX_INIT;
    static PsCond c = PS_COND_INIT;
    u32 spins = 0, slept = 0;
    uint64_t t;

    if (head - __atomic_load_n(&sh->tail, __ATOMIC_ACQUIRE) <= left) {
        return true;
    }
    t = ps3_prof_now();
    while (head - __atomic_load_n(&sh->tail, __ATOMIC_ACQUIRE) > left) {
        if (++spins < 4000) {
            // Low, then medium SMT priority: the main thread gets the core's issue slots meanwhile.
            __asm__ volatile("or 1,1,1\n\tor 2,2,2");
            continue;
        }
        if (slept >= WAIT_LIMIT_US) {
            ps3_log("tx: the SPU left %u jobs for 0.5 s; texture updates go back to the PPE\n", head - sh->tail);
            running = false;
            return false;
        }
        ps_mutex_lock(&m);
        ps_cond_timedwait(&c, &m, 20);
        ps_mutex_unlock(&m);
        slept += 20;
    }
    ps3_prof.tx_wait_ticks += ps3_prof_now() - t;
    return true;
}

static bool submit(const TxJob* j)
{
    if (!running || !wait_jobs(TX_JOBS - 1)) {
        return false;
    }
    sh->job[head % TX_JOBS] = *j;
    // The job's stores before the new head.
    __atomic_store_n(&sh->head, ++head, __ATOMIC_RELEASE);
    return true;
}

void tx_drain(void)
{
    if (running) {
        wait_jobs(0);
    }
}

static void scan_ppe(const u8* src, u32 row_bytes, u32 rows, u32* out)
{
    u32 r;

    for (r = 0; r < rows; r++) {
        out[r] = tx_row_hash(src + r * row_bytes, row_bytes);
    }
}

const u32* tx_scan(const u8* src, u32 row_bytes, u32 rows)
{
    TxJob j = { TX_SCAN, (u32) (uintptr_t) src, row_bytes, rows, (u32) (uintptr_t) hashes };

    if (!submit(&j) || !wait_jobs(0)) {
        scan_ppe(src, row_bytes, rows, hashes);
    }
#ifdef GX_TX_CHECK
    {
        static u32 ref[TX_ROWS], n, bad;

        scan_ppe(src, row_bytes, rows, ref);
        bad += memcmp(ref, hashes, rows * 4) != 0;
        if (++n % 256 == 1) {
            ps3_log("tx check: %u scans, %u differ from the PPE's\n", n, bad);
        }
    }
#endif
    return hashes;
}

void tx_decode(u32* out, u32 pitch, const u8* src, u32 fmt, u32 width, u32 row_bytes, u32 lines, u32 rows)
{
    TxJob j = { TX_DECODE, (u32) (uintptr_t) src, row_bytes,  rows, (u32) (uintptr_t) out,
                pitch,     (u16) width,           (u16) fmt, lines };

    if (!submit(&j)) {
        tex_decode(out, pitch, src, fmt, width, lines * rows, NULL, 0, 0);
    }
}
