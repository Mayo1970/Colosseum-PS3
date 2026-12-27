// The distortion effect's picture of the scene at less cost: no wait for its end, and one a frame for all the effects,
// which share its texture. Called from fixes.txt.
#include <stdbool.h>
#include <stddef.h>

#include <dolphin/gx.h>
#include <dolphin/os.h>

// The effect's pass is running.
static bool inside;
// The GP may still draw a pass, and the thread that queued it.
static OSThread* pending;
// This frame's picture: 0 none, 1 without and 2 with the particles.
static u32 taken;

void ps3_capture_frame(void)
{
    taken = 0;
}

// True when the frame's picture is already the one the effect wants.
bool ps3_capture_shared(u32 particles)
{
    u32 want = particles != 0 ? 2 : 1;

    if (taken == want) {
        return true;
    }
    taken = want;
    return false;
}

void ps3_capture_pass(bool begin)
{
    inside = begin;
}

// GSgfxRenderEnd: true when it has to wait for the draws. The copy that follows is behind them in the GP's order.
bool ps3_render_end_waits(void)
{
    pending = inside ? OSGetCurrentThread() : NULL;
    return !inside;
}

// Memory that the pass may still read is not free before the pass is drawn.
s32 __real_GSmemFree(u16 handle);
s32 __wrap_GSmemFree(u16 handle)
{
    if (pending != NULL && pending == OSGetCurrentThread()) {
        pending = NULL;
        GXDrawDone();
    }
    return __real_GSmemFree(handle);
}
