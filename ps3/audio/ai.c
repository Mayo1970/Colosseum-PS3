// The audio interface: the game's 32 kHz DMA blocks, resampled to the PS3's 48 kHz; and the DSP, whose tasks start and
// answer at once. A command list runs as its address arrives (dsp.c).
#include <stdbool.h>
#include <string.h>

#include <dolphin/os.h>

#include "../os/diag.h"
#include "../os/intr.h"
#include "aiout.h"
#include "dsp.h"

#define CHANNELS 2
#define BLOCK_FRAMES 160 // 5 ms, the only size MusyX uses
#define RING_BLOCKS 4
#define DSP_LIST 0xBABE // MusyX's mail: the size of the command list whose address follows

typedef void (*AIDCallback)(void);

static AIDCallback dma_callback;
static volatile u32 dma_addr, dma_length;
static volatile bool running;
// Blocks on their way to the audio thread; each side writes one of the counts.
static s16 ring[RING_BLOCKS][BLOCK_FRAMES * CHANNELS];
static volatile u32 ring_written, ring_read;

static void ai_interrupt(void);

void AIInit(u8* stack)
{
    static bool done;

    if (!done) {
        done = true;
        ps3_intr_set_handler(PS3_INTR_AI, ai_interrupt);
        ps3_ai_out_start();
    }
}

AIDCallback AIRegisterDMACallback(AIDCallback callback)
{
    AIDCallback old = dma_callback;

    dma_callback = callback;
    return old;
}

// The callers pass a physical address: the pointer less 0x80000000.
void AIInitDMA(u32 addr, u32 length)
{
    dma_addr = addr + 0x80000000u;
    dma_length = length;
}

void AIStartDMA(void)
{
    running = true;
}

void AIStopDMA(void)
{
    running = false;
}

static u32 ring_count(void)
{
    return ring_written - ring_read;
}

// As the hardware, a block starts and the interrupt then asks for the next one. It runs ahead of the audio port, which
// can need two blocks within microseconds. MusyX enables interrupts in its callback, so this can nest.
static void ai_interrupt(void)
{
    static bool busy;

    if (busy) {
        return;
    }
    busy = true;
    while (running && dma_length == sizeof(ring[0]) && ring_count() < RING_BLOCKS) {
        memcpy(ring[ring_written % RING_BLOCKS], (const void*) (__UINTPTR_TYPE__) dma_addr, sizeof(ring[0]));
        __sync_synchronize();
        ring_written++;
        if (dma_callback != NULL) {
            dma_callback();
            OSDisableInterrupts();
        }
    }
    busy = false;
}

// The audio thread. Two input frames make three output frames; the DMA holds the right channel first.
void ps3_ai_mix(float* out)
{
    static s16 prev[CHANNELS], cur[CHANNELS];
    static u32 at, phase;
    int i;

    for (i = 0; i < PS3_AI_BLOCK; i++) {
        float t = phase / 3.0f;

        out[i * 2] = (prev[1] + (cur[1] - prev[1]) * t) / 32768.0f;
        out[i * 2 + 1] = (prev[0] + (cur[0] - prev[0]) * t) / 32768.0f;
        phase += 2;
        if (phase >= 3) {
            phase -= 3;
            prev[0] = cur[0];
            prev[1] = cur[1];
            if (ring_count() == 0) {
                cur[0] = cur[1] = 0;
                ps3_diag.ai_missed += running;
                continue;
            }
            __sync_synchronize();
            cur[0] = ring[ring_read % RING_BLOCKS][at * 2];
            cur[1] = ring[ring_read % RING_BLOCKS][at * 2 + 1];
            if (++at == BLOCK_FRAMES) {
                at = 0;
                __sync_synchronize();
                ring_read++;
            }
        }
    }
    if (running) {
        ps3_intr_raise(PS3_INTR_AI);
    }
}

typedef struct DSPTask {
    u32 state, priority, flags;
    u16* iram;
    u32 iram_length, iram_addr;
    u16* dram;
    u32 dram_length, dram_addr;
    u16 init_vector, resume_vector;
    void (*init)(void* task);
    void (*resume)(void* task);
} DSPTask;

static DSPTask* task;
static bool starting, resuming, list_follows;

static void dsp_interrupt(void)
{
    if (starting && task != NULL && task->init != NULL) {
        starting = false;
        task->init(task);
    }
    if (resuming && task != NULL && task->resume != NULL) {
        resuming = false;
        task->resume(task);
    }
}

void DSPInit(void)
{
    ps3_intr_set_handler(PS3_INTR_DSP, dsp_interrupt);
}

void* DSPAddTask(DSPTask* t)
{
    task = t;
    starting = true;
    ps3_intr_raise(PS3_INTR_DSP);
    return t;
}

void DSPSendMailToDSP(u32 mail)
{
    if (list_follows) {
        list_follows = false;
        ps3_dsp_run((const u16*) (__UINTPTR_TYPE__) mail);
        resuming = true;
        ps3_intr_raise(PS3_INTR_DSP);
    } else {
        list_follows = mail >> 16 == DSP_LIST;
    }
}

u32 DSPCheckMailToDSP(void)
{
    return 0;
}

u32 DSPCheckMailFromDSPFlag(void)
{
    return 0;
}

u32 DSPGetDMAStatus(void)
{
    return 0;
}

void DSPHalt(void) {}

void DSPReset(void)
{
    task = NULL;
}
