// Plays the game's 2D record at less cost. The game plays it four times a picture, and each item shows in one of them
// at most: the vertices of an item that this pass does not draw are left out.
#include <stdbool.h>
#include <stdint.h>

#include <dolphin/os.h>

// The game's graphics state (GSgfxLayerState in include/game/gs_gfx_layer.h).
extern u32 lbl_8047AA80;
#define STATE(type, offset) (*(volatile type*) (uintptr_t) (lbl_8047AA80 + (offset)))
#define DRAW_MASK STATE(u32, 0x004)
#define DRAW_ENABLE STATE(u32, 0x008)
#define PRIM_TYPE STATE(s32, 0x014)
#define LAYER_CUR STATE(u8, 0x01A)
#define LAYER_DRAW STATE(u8, 0x01B)
#define CAPTURE_ACTIVE STATE(u8, 0x47E)
#define RECORD_END STATE(u32, 0x494)
#define VTX_PENDING STATE(u8, 0x49F)

extern u32* gfxPlayCommands(u32* command);

// Commands of gfxPlayCommands. From gfxVtxPos (CMD_POS) to gfxVtxMtxIdx (CMD_MTX) they are for a vertex: vertex_words has
// how many words follow each. CMD_NORMAL, CMD_COLOR and CMD_TEX are the first of their kind.
enum { CMD_BEGIN = 2, CMD_END = 3, CMD_POS = 5, CMD_POS_LAST = 16, CMD_NORMAL = 17, CMD_COLOR = 22, CMD_TEX = 28,
       CMD_MTX = 35 };
enum { PRIM_SPRITE = 7 };
static const u8 vertex_words[CMD_MTX + 1] = { [5] = 3, 3, 3, 3, 3, 2, 2, 2, 2, 2, 1, 1, 3, 3, 3, 1, 1,
                                              5, 4, 2, 2, 2, 2, 3, 3, 3, 3, 3, 2, 2, 1 };

// The last command left out for each attribute: a later item may use the value without setting it.
enum { SLOT_MTX, SLOT_NORMAL, SLOT_COLOR, SLOT_TEX = SLOT_COLOR + 2, SLOTS = SLOT_TEX + 8 };
static u32* left_out[SLOTS];
static bool any_left_out;

static void apply_left_out(void)
{
    int i;

    if (!any_left_out) {
        return;
    }
    for (i = 0; i < SLOTS; i++) {
        if (left_out[i] != NULL) {
            gfxPlayCommands(left_out[i]);
            left_out[i] = NULL;
        }
    }
    any_left_out = false;
}

// Leaves out the item whose first vertex command is p and returns its gfxEnd, or NULL when the item has to be played.
static u32* item_end(u32* p, u32* end)
{
    u32* last[SLOTS] = { NULL };
    u32 positions = 0;
    int i;

    for (; p < end && *p != CMD_END; p += 1 + vertex_words[*p]) {
        const u32 cmd = *p;

        if (cmd < CMD_POS || cmd > CMD_MTX) {
            return NULL;
        }
        if (cmd <= CMD_POS_LAST) {
            positions++;
        } else if (cmd < CMD_COLOR) {
            last[SLOT_NORMAL] = p;
        } else if (cmd == CMD_MTX) {
            last[SLOT_MTX] = p;
        } else {
            const u32 slot = p[1] + (cmd < CMD_TEX ? SLOT_COLOR : SLOT_TEX);

            if (slot >= (cmd < CMD_TEX ? SLOT_TEX : SLOTS)) {
                return NULL;
            }
            last[slot] = p;
        }
    }
    // A sprite is two vertices: an odd one would wait for the next item.
    if (p >= end || (PRIM_TYPE == PRIM_SPRITE && (positions & 1) != 0)) {
        return NULL;
    }
    for (i = 0; i < SLOTS; i++) {
        if (last[i] != NULL) {
            left_out[i] = last[i];
            any_left_out = true;
        }
    }
    return p;
}

static void play(u32 at)
{
    u32* p = (u32*) (uintptr_t) at;

    while (p < (u32*) (uintptr_t) RECORD_END) {
        const u32 cmd = *p;

        if (cmd == CMD_BEGIN) {
            const bool hidden = LAYER_DRAW != LAYER_CUR || (DRAW_MASK & DRAW_ENABLE) == 0;
            u32* e = NULL;

            if (hidden && !CAPTURE_ACTIVE && !VTX_PENDING) {
                e = item_end(p + 2, (u32*) (uintptr_t) RECORD_END);
            }
            if (e != NULL) {
                p = e;
            } else {
                apply_left_out();
            }
        } else if (cmd >= CMD_POS && cmd <= CMD_MTX) {
            apply_left_out();
        }
        p = gfxPlayCommands(p);
    }
    apply_left_out();
}

#ifdef RECORD_CHECK
// For RECORD_CHECK builds, set through the emulator's memory: 0 plays the record this file's way, 2 the game's way, 1
// both ways and compares what reaches the GP.
volatile u32 ps3_record_check;
u64 gp_fifo_hash_take(void);

static void play_all(u32 at)
{
    u32* p = (u32*) (uintptr_t) at;

    while (p < (u32*) (uintptr_t) RECORD_END) {
        p = gfxPlayCommands(p);
    }
}

static bool check(u32 at)
{
    static u32 same, differ, unstable;
    u64 a, b, c;

    if (ps3_record_check == 0) {
        return false;
    }
    play_all(at);
    if (ps3_record_check == 1) {
        gp_fifo_hash_take();
        play_all(at);
        a = gp_fifo_hash_take();
        play(at);
        b = gp_fifo_hash_take();
        play_all(at);
        c = gp_fifo_hash_take();
        same += a == b && a == c;
        unstable += a != c;
        differ += a == c && a != b;
        if ((same + differ + unstable) % 40 == 0) {
            OSReport("record check: %u plays the same, %u differ, %u unstable\n", same, differ, unstable);
        }
    }
    return true;
}
#else
#define check(at) false
#endif

void ps3_play_record(u32 at)
{
    if (!check(at)) {
        play(at);
    }
}
