// The controller ports below PAD: GameCube controllers, and a Game Boy Advance on a link cable (game/gba.c).
#include <stdbool.h>

#include <dolphin/os.h>
#include <dolphin/pad.h>

#include "../pad/pad.h"

#define SI_GC_CONTROLLER 0x09000000
#define SI_NO_RESPONSE 0x0008
#define SI_GBA 0x40000

bool ps3_gba_connected(s32 chan);

static void (*sampling_callback)(void);

u32 SIProbe(s32 chan)
{
    if (ps3_gba_connected(chan)) {
        return SI_GBA;
    }
    return ps3_pad_connected(chan) ? SI_GC_CONTROLLER : SI_NO_RESPONSE;
}

u32 SISetSamplingRate(u32 msec)
{
    return 0;
}

// The game steps its rumble timers in it, once per poll.
void* PADSetSamplingCallback(void (*callback)(void))
{
    void* old = sampling_callback;

    sampling_callback = callback;
    return old;
}

void ps3_pad_sampled(void)
{
    if (sampling_callback != NULL) {
        sampling_callback();
    }
}

void PADSetAnalogMode(u32 mode) {}

void PADControlAllMotors(const u32* commands)
{
    int i;

    for (i = 0; i < 4; i++) {
        PADControlMotor(i, commands[i]);
    }
}
