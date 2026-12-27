// Names the sounds that last long, as one of them may never end, for the heartbeat log. The linker sends the game's
// calls of soundStartFX here.
#include <stdbool.h>
#include <stdio.h>

#include <dolphin/os.h>

#include "../../include/musyx/runtime/synth_voice.h"

_Static_assert(sizeof(SYNTH_VOICE) == 0x404, "MusyX's voice");

#define VOICES 64
#define LONG_BEATS 10

typedef struct Slot {
    u8 flags, priority, pan, pad, depth, stack[3];
    u32 handle;
} Slot;
typedef struct Sound {
    u8 flags, unk1, reverb, wave;
    u16 fx, unk6;
    Slot* slot;
} Sound;

extern SYNTH_VOICE* lbl_8047AF48;
extern u8 lbl_80434C50[]; // MusyX's setup; its voice count is byte 528
u32 hwIsActive(u32 voice);
u32 sndFXCheck(u32 handle);
u32 vidGetInternalId(u32 handle);

static struct {
    u32 id, sound;
} started[VOICES];

u32 __real_soundStartFX(Sound* s, u32 id, u32 arg);
u32 __wrap_soundStartFX(Sound* s, u32 id, u32 arg)
{
    const u32 old = s->slot != NULL ? s->slot->handle : ~0u;
    const bool on = old != ~0u && sndFXCheck(old) != ~0u;
    const u32 r = __real_soundStartFX(s, id, arg);
    u32 voice;

    if (r == 0 || s->slot == NULL || (voice = vidGetInternalId(s->slot->handle)) == ~0u) {
        return r;
    }
    if ((voice & 0xFF) < VOICES) {
        started[voice & 0xFF].id = voice;
        started[voice & 0xFF].sound = id;
    }
    // The game keeps one handle a sound: it cannot stop the first one any more.
    if (on) {
        OSReport("sound: %u starts again before its end, voice %x\n", id, voice);
    }
    return r;
}

// Logs each voice that has had one owner for LONG_BEATS seconds, with its game sound (0: a note, or a part of another
// sound).
void ps3_sounds_log(u32 n)
{
    static u32 last[VOICES];
    static u8 beats[VOICES];
    const u32 count = lbl_80434C50[528] < VOICES ? lbl_80434C50[528] : VOICES;
    char line[400];
    int at = 0;
    u32 i;

    for (i = 0; lbl_8047AF48 != NULL && i < count; i++) {
        const SYNTH_VOICE* v = &lbl_8047AF48[i];
        const bool on = hwIsActive(i);
        // MusyX sets a freed voice's id to ~0 while its sample plays on; this gives the id that it had.
        const u32 id = v->id != ~0u ? v->id : (u32) v->macroId << 16 | (u32) v->orgNote << 8 | i;

        beats[i] = !on || id != last[i] ? 0 : beats[i] < 255 ? beats[i] + 1 : 255;
        last[i] = id;
        if (beats[i] < LONG_BEATS) {
            continue;
        }
        if (at > (int) sizeof(line) - 96) {
            OSReport("heartbeat %u: long voices:%s\n", n, line);
            at = 0;
        }
        at += snprintf(line + at, sizeof(line) - at, " %u: sound %u macro %u parent %x flags %x%s midi %x, %u s;", i,
                       started[i].id == id ? started[i].sound : 0, v->macroId, v->parent, (u32) v->cFlags,
                       v->addr != NULL ? "" : " no macro", v->midi, beats[i]);
    }
    if (at != 0) {
        OSReport("heartbeat %u: long voices:%s\n", n, line);
    }
}
