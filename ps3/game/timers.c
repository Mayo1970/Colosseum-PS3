// Times the game's particle, model and distortion work on the main thread for the heartbeat log. The linker sends the
// calls from other files here (--wrap in the Makefile).
#include <stdbool.h>

#include <dolphin/os.h>

#include "../os/prof.h"

// A distortion or environment map pass draws the scene again: its time counts once, for the effect.
static int in_effect;

#define TIMED(phase, name, params, args)                                                                             \
    void __real_##name params;                                                                                       \
    void __wrap_##name params                                                                                        \
    {                                                                                                                \
        uint64_t t = ps3_prof_now();                                                                                 \
                                                                                                                     \
        __real_##name args;                                                                                          \
        if (!in_effect) {                                                                                            \
            ps3_prof_lap(phase, &t);                                                                                 \
        }                                                                                                            \
    }

TIMED(PROF_GAME_PARTICLE_MOVE, gsParticleUpdateAll, (void), ())
TIMED(PROF_GAME_PARTICLE_MOVE, gsParticleUpdate, (u32 frames), (frames))
TIMED(PROF_GAME_PARTICLE_DRAW, gsParticleDraw, (u32 layer, u32 pass), (layer, pass))
TIMED(PROF_GAME_MODEL_MOVE, GSmodelAdvanceAll, (u32 frames, u32 phase), (frames, phase))
TIMED(PROF_GAME_MODEL_MOVE, GSmodelApplyAll, (u32 frames), (frames))
TIMED(PROF_GAME_MODEL_DRAW, GSmodelDrawAll, (s32 flags, u32 slot), (flags, slot))

void ps3_capture_pass(bool begin);
u32 __real__distortionRender(void* effect);
u32 __wrap__distortionRender(void* effect)
{
    uint64_t t = ps3_prof_now();
    u32 r;

    in_effect++;
    ps3_capture_pass(true);
    r = __real__distortionRender(effect);
    ps3_capture_pass(false);
    in_effect--;
    ps3_prof.distortions++;
    ps3_prof_lap(PROF_GAME_DISTORTION, &t);
    return r;
}

void ps3_screen_envmap(bool begin);
u32 __real__envMapUpdate(void* effect, u32 frames);
u32 __wrap__envMapUpdate(void* effect, u32 frames)
{
    uint64_t t = ps3_prof_now();
    u32 r;

    in_effect++;
    ps3_screen_envmap(true);
    r = __real__envMapUpdate(effect, frames);
    ps3_screen_envmap(false);
    in_effect--;
    ps3_prof.envmaps++;
    ps3_prof_lap(PROF_GAME_ENVMAP, &t);
    return r;
}
