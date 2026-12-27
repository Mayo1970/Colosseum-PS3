// Shows the PlayStation's button in the four menu messages that name a GameCube button. No story text names one.
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include <dolphin/types.h>

#include "../gx/icons.h"
#include "../os/options.h"
#include "names.h"

// The game's font record (src/game/gs_msg.c).
typedef struct Glyph {
    u16 code;
    u8 width, height;
    u32 place; // top byte: the empty lines above the glyph; the rest: the offset of its pixels
} Glyph;

// Private Unicode codes, which the game's fonts do not have.
enum { CODE_A = 0xE7A0, CODE_B, CODE_R };
#define CONTROL_SIZE 7
#define FONT_MAX 64

MessageGroup* __real_GSmsgOpen(MessageGroup* group);
s32 __real_GSmsgClose(MessageGroup* group);
void ps3_storage_text(u8* text); // storage.c

// Gives the letter in "the A Button" and the like its own code. Texts have 16-bit codes and end with 0. After a code
// 0xFFFF comes a byte (a line's end), or two for a size, so the rest of the text can be at odd addresses.
static void mark(u8* text)
{
    static const char before[] = "\0t\0h\0e\0 ", after[] = "\0 \0B\0u\0t\0t\0o\0n", r[] = "\0R\0 \0B\0U\0T\0T\0O\0N";
    u8* p = text;

    while (p[0] != 0 || p[1] != 0) {
        u16 code = 0;

        if (p[0] == 0xFF && p[1] == 0xFF) {
            p += p[2] == CONTROL_SIZE ? 4 : 3;
            continue;
        }
        if (memcmp(p, r, 16) == 0) {
            code = CODE_R;
        } else if (p[0] == 0 && (p[1] == 'A' || p[1] == 'B') && p - text >= 8 && memcmp(p - 8, before, 8) == 0 &&
                   memcmp(p + 2, after, 14) == 0)
        {
            code = p[1] == 'A' ? CODE_A : CODE_B;
        }
        if (code != 0) {
            p[0] = (u8) (code >> 8);
            p[1] = (u8) code;
        }
        p += 2;
    }
}

MessageGroup* __wrap_GSmsgOpen(MessageGroup* group)
{
    static const u32 keys[] = { 0x2EF5, 0x3B7F, 0x3B8E, 0x3D8E };
    MessageGroup* names;
    int i, k;

    for (i = 0; group != NULL && i < group->count; i++) {
        ps3_storage_text((u8*) group + group->entries[i].offset);
        for (k = 0; k < 4; k++) {
            if (group->entries[i].key == keys[k]) {
                mark((u8*) group + group->entries[i].offset);
            }
        }
    }
    if (group != NULL && (names = ps3_names_open(group)) != NULL) {
        __real_GSmsgOpen(names);
    }
    return __real_GSmsgOpen(group);
}

s32 __wrap_GSmsgClose(MessageGroup* group)
{
    MessageGroup* names = ps3_names_close(group);

    if (names != NULL) {
        __real_GSmsgClose(names);
        free(names);
    }
    return __real_GSmsgClose(group);
}

// The glyph of a button's code, valid until the next call; *bank (if not NULL) gets its font. NULL for the other codes,
// and with the GameCube's buttons, where *code becomes the letter.
u16* ps3_button_glyph(const u8* work, u16* code, void** bank)
{
    static struct {
        u16 count;
        u8 pad_02[2];
        u32 pixels; // from the start of the bank
        u32 links[2];
        Glyph glyph;
        u8 data[2 * FONT_MAX * FONT_MAX / 2];
    } font;
    static const u8 icons[] = { ICON_CROSS, ICON_SQUARE, ICON_R2 };
    static int drawn;
    const int line = work[0x23]; // the font's height
    const int size = (line < FONT_MAX ? line : FONT_MAX) & ~1;

    if (*code < CODE_A || *code > CODE_R) {
        return NULL;
    }
    if (ps3_option(OPT_ICONS) == ICONS_GAMECUBE || size == 0) {
        *code = (u16) "ABR"[*code - CODE_A];
        return NULL;
    }
    if (drawn != (*code << 8 | size)) {
        const int width = *code == CODE_R ? size * 3 / 4 * 2 : size;

        drawn = *code << 8 | size;
        font.count = 1;
        font.pixels = offsetof(__typeof__(font), data);
        font.glyph.code = *code;
        font.glyph.width = (u8) width;
        font.glyph.height = (u8) size;
        font.glyph.place = (u32) ((line - size) / 2) << 24;
        icons_glyph(font.data, icons[*code - CODE_A], width, size);
    }
    if (bank != NULL) {
        *bank = &font;
    }
    return &font.glyph.code;
}
