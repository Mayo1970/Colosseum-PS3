// The game's cooperative threads (GSthread) on native stacks: src/game/gs_thread_exact_800F0030.c is Gekko assembly,
// and its 8-16 KB stacks in movable GSmem do not hold PPC64 frames. Scheduling stays the game's.
#include <malloc.h>
#include <setjmp.h>
#include <stdint.h>

#include <dolphin/os.h>

#include "../../include/game/gs_thread.h"
#include "../os/diag.h"

#define STACK_SIZE (128u << 10)
#define STACK_MAGIC 0xDEADBABEu
#define MAX_THREADS 20

extern u32 lbl_8047AC00;       // current thread
extern u32 lbl_8047AC20;       // the thread's register block
extern GSThread* lbl_8047AC28; // thread array

extern void _GSthreadExitTrampoline(u32 result);
extern void ps3_call_on_stack(void* sp, void (*fn)(void));

typedef u32 (*Entry)(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32);

typedef struct Native {
    jmp_buf regs;
    u32* stack;
} Native;

static Native threads[MAX_THREADS];
static jmp_buf dispatcher;
static GSThreadCtx* starting;

static Native* current_native(void)
{
    return &threads[(GSThread*) (uintptr_t) lbl_8047AC00 - lbl_8047AC28];
}

// The register block holds the first eight arguments; the others are 8 bytes above its stack pointer.
static void run(void)
{
    GSThreadCtx* c = starting;
    const u32* a = &c->gpr[3];
    const u32* s = (const u32*) (uintptr_t) (c->gpr[1] + 8);
    u32 more[8] = { 0 };
    u32 base = c->gpr[1];
    u32 count = 0;
    Entry entry = (Entry) (uintptr_t) c->lr;

    // GSthreadCreate leaves the pointer 8 bytes below a 32-byte aligned end; GSthreadSetArgs lowers it per argument.
    while (count < 8 && ((base + count * 4 + 8) & 31) != 0) {
        more[count] = s[count];
        count++;
    }
    _GSthreadExitTrampoline(entry(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], more[0], more[1], more[2], more[3],
                                  more[4], more[5], more[6], more[7]));
}

// Called by the dispatcher: runs the current thread until it calls _threadSwitch. A set ctr marks a new thread.
void threadExecute(void)
{
    GSThreadCtx* c = (GSThreadCtx*) (uintptr_t) lbl_8047AC20;
    Native* t = current_native();

    if (setjmp(dispatcher) == 0) {
        if (c->ctr == 0) {
            ps3_diag.game_stack = (u8*) t->stack + STACK_SIZE;
            longjmp(t->regs, 1);
        }
        c->ctr = 0;
        if (t->stack == NULL && (t->stack = memalign(128, STACK_SIZE)) == NULL) {
            OSPanic(__FILE__, __LINE__, "no memory for a thread stack\n");
        }
        t->stack[0] = STACK_MAGIC;
        starting = c;
        ps3_diag.game_stack = (u8*) t->stack + STACK_SIZE;
        ps3_call_on_stack((u8*) t->stack + STACK_SIZE - 128, run);
    }
    ps3_diag.game_stack = NULL;
    if (t->stack[0] != STACK_MAGIC) {
        OSPanic(__FILE__, __LINE__, "stack overflow in thread %d\n", (int) (t - threads));
    }
}

void _threadSwitch(void)
{
    if (setjmp(current_native()->regs) == 0) {
        longjmp(dispatcher, 1);
    }
}

// The dispatcher's return point on the GameCube; threadExecute returns by itself.
void GSthreadGetArg(void) {}

// GSthreadCreate seeds the register block with these before it sets the start values.
void threadSaveGPRRegisters(void) {}

void threadSaveFPRRegisters(void) {}
