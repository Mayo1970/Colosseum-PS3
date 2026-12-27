// The sprites' camera at less cost. A menu sets it twice for each item, hidden ones too, and the game plays its
// recorded commands four times a picture: 1400 cameras and more on the Pokemon choice, 10 ms of the main thread.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <dolphin/types.h>

#include "../os/prof.h"

// The game's graphics state (GSgfxState in src/game/gs_gfx_exact_800D4F98.c).
extern u32 lbl_8047AA80;
#define RECORDING (*(const s32*) (uintptr_t) lbl_8047AA80 == 1)
#define RECORD_POS (*(u32*) (uintptr_t) (lbl_8047AA80 + 0x494))

// All that spriteSetEnv reads: the origin and the screen's scale.
extern s16 lbl_8047AC70, lbl_8047AC72;
extern f32 lbl_80478B10, lbl_80478B14;

// The words of gfxSetBlendMode and gfxSetAlphaCompare. The camera sets both again.
enum { CMD_BLEND = 0x2B, BLEND_WORDS = 4, CMD_ALPHA = 0x30, ALPHA_WORDS = 7 };
#define ENV_WORDS 42
#define ENVS 64

void __real_spriteSetEnv(void);
void __real_GSgfxDrawScene(u32 flags, u32 setup_camera, u32 reset_queue);

typedef struct Env {
    s16 x, y;
    f32 sx, sy;
    bool valid;
    u32 words[ENV_WORDS];
} Env;

static Env envs[ENVS];
// The last camera in the record, 0: none.
static u32 last;

// True when the words from at to end only set what a camera sets again.
static bool overwritten(u32 at, u32 end)
{
    while (at < end) {
        u32 cmd = *(const u32*) (uintptr_t) at;

        if (cmd != CMD_BLEND && cmd != CMD_ALPHA) {
            return false;
        }
        at += 4 * (cmd == CMD_BLEND ? BLEND_WORDS : ALPHA_WORDS);
    }
    return at == end;
}

void __wrap_spriteSetEnv(void)
{
    Env* e;
    u32 pos;

    if (!RECORDING) {
        __real_spriteSetEnv();
        return;
    }
    ps3_prof.cameras++;
    pos = RECORD_POS;
    // Nothing used the camera before: this one takes its place.
    if (last != 0 && pos >= last + 4 * ENV_WORDS && overwritten(last + 4 * ENV_WORDS, pos)) {
        ps3_prof.cameras_dropped++;
        pos = RECORD_POS = last;
    }
    e = &envs[((u32) lbl_8047AC70 * 31 + (u32) lbl_8047AC72) % ENVS];
    if (e->valid && e->x == lbl_8047AC70 && e->y == lbl_8047AC72 && e->sx == lbl_80478B10 && e->sy == lbl_80478B14) {
        memcpy((void*) (uintptr_t) pos, e->words, sizeof(e->words));
        RECORD_POS = pos + sizeof(e->words);
        last = pos;
        return;
    }
    __real_spriteSetEnv();
    if (RECORD_POS - pos != sizeof(e->words)) {
        last = 0;
        return;
    }
    e->x = lbl_8047AC70;
    e->y = lbl_8047AC72;
    e->sx = lbl_80478B10;
    e->sy = lbl_80478B14;
    memcpy(e->words, (const void*) (uintptr_t) pos, sizeof(e->words));
    e->valid = true;
    last = pos;
}

// Plays the record, and starts a new one when reset_queue is set.
void __wrap_GSgfxDrawScene(u32 flags, u32 setup_camera, u32 reset_queue)
{
    last = 0;
    __real_GSgfxDrawScene(flags, setup_camera, reset_queue);
}
