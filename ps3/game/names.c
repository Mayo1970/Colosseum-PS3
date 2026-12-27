// Gives the PS3's and the PSP's names to the GameCube and the Game Boy Advance in the game's messages. The new consoles
// are wireless, so cables become the LAN and controller sockets players. See names.h.
#include "names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "../os/options.h"
#include "text.h"

// No message has this group in its key.
#define HIDDEN 0xFFFF
#define GROUPS 16
#define OUT_MAX (TEXT_MAX + 128)
// wrap breaks a line that is wider than this. The game's own lines go up to 485.
#define LINE_WIDTH 440
// A space where no line ends, from ~ in a rule.
#define FIXED_SPACE 0xE7FF

// The first rule that fits is used. In from, a space also stands for a line's end, and # for a socket's number, which #
// in to repeats.
static const struct {
    const char *from, *to;
    bool wrap; // the page gets new line breaks; else a line's end in from stays at the space in to
} rules[] = {
    { "to the Nintendo GameCube's Controller Socket # with a Nintendo GameCube Game Boy Advance cable",
      "to the PlayStation~3 as Player~# over LAN", true },
    { " and unplug the GCN-GBA cable from the Controller Socket", "", true },
    { " and unplug the GCN-GBA cable from Controller Socket #", "", true },
    { " and remove the GCN-GBA cable from the Controller Socket", "", true },
    // GBAdhoc is the emulator on the PSP that holds the game. \xE9 is the accented e of Pokemon.
    { "Insert the Game Pak in the Game Boy Advance system", "Load your game from GBAdhoc", true },
    { "the GBA POK\xE9MON Game Pak is properly inserted in the Game Boy Advance system",
      "GBAdhoc is properly connected on the PlayStation Portable system", true },
    { "the GCN-GBA cable is properly connected", "Wi-Fi is turned on", true },
    { "using a GCN-GBA cable and turn on the power", "over LAN and boot GBAdhoc", true },
    { "using a GCN-GBA cable", "over LAN", true },
    { "Controller connected to Controller Socket #", "Controller for Player~#", true },
    { "connected to Controller Socket #", "of Player~#", true },
    { "connected through Controller Socket #", "of Player~#", true },
    { "Connected through Controller Socket #", "Connected as Player~#", true },
    { "Controller to Controller Socket #", "Controller for Player~#", true },
    { "connection to Controller Socket #", "connection to Player~#", true },
    { "to Controller Socket #", "as Player~#", true },
    // The e-Reader's own menu shows these words: this rule keeps them from the next one.
    { "\"To Nintendo GameCube.\"", "\"To Nintendo GameCube.\"", false },
    { "Nintendo GameCube", "PlayStation~3", true },
    { "Game Boy Advance", "PlayStation Portable", false },
    { "GAME BOY ADVANCE", "PLAYSTATION PORTABLE", false },
    { "GBA", "PSP", false },
    { "Game Pak", "game", true },
    { "GAME PAK", "GAME", true },
    { "Controller Rumble Feature", "Dualshock~Rumble", true },
};

static struct {
    MessageGroup *group, *names;
    u16 id;
} opened[GROUPS];

// Where the game's menu data has the y of the GameCube (0x8030C76C): the connection screen of MENU_051 has it at the top
// edge.
#define CONSOLE_Y ((0x8030C76C - 0x802EF0A8) / sizeof(s16))
#define PS3_Y 12
extern s16 lbl_802EF0A8[];

extern u16* _msgGetCodeInfo__FP13MSG_TASK_WORKUsPP12tagFONT_INFO(u8* work, u16 code, void** bank);

static bool alphanumeric(u16 c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

// How many codes from covers at p, 0 when it does not fit. *line: one of its spaces met a line's end. *number: the code
// that # met.
static int match(const u16* p, const char* from, u16* number, bool* line)
{
    int n;

    *line = false;
    for (n = 0; from[n] != '\0'; n++) {
        if (from[n] == '#' && ((p[n] >= '1' && p[n] <= '4') || p[n] == (CONTROL | 0x2F) || p[n] == (CONTROL | 0x30))) {
            *number = p[n];
        } else if (from[n] == ' ' && p[n] == LINE) {
            *line = true;
        } else if (p[n] != (u8) from[n]) {
            return 0;
        }
    }
    return alphanumeric(p[n]) ? 0 : n;
}

static int code_width(u16 code, int font)
{
    static u8 work[0x68] __attribute__((aligned(8)));
    const u8* glyph;

    if ((code & 0xFF00) == SIZE) {
        return 0;
    }
    code = code == FIXED_SPACE ? ' ' : (code & 0xFF00) == CONTROL ? '0' : code;
    *(u16*) (void*) (work + 0x20) = (u16) font;
    glyph = (const u8*) _msgGetCodeInfo__FP13MSG_TASK_WORKUsPP12tagFONT_INFO(work, code, NULL);
    return glyph != NULL ? glyph[2] : 12;
}

// Breaks the lines of a page of n codes again, at its spaces. A break right after '.', '!' or '?' stays.
static void wrap(u16* p, int n, int font)
{
    int space = -1, width = 0, word = 0, i;

    for (i = 0; i < n; i++) {
        const bool sentence = i > 0 && (p[i - 1] == '.' || p[i - 1] == '!' || p[i - 1] == '?');

        if (p[i] == LINE && sentence) {
            space = -1;
            width = word = 0;
            continue;
        }
        if (p[i] == LINE || p[i] == ' ') {
            p[i] = ' ';
            space = i;
            word = 0;
        } else {
            word += code_width(p[i], font);
        }
        width += code_width(p[i], font);
        if (width > LINE_WIDTH && space >= 0) {
            p[space] = LINE;
            space = -1;
            width = word;
        }
    }
}

// Writes the n codes of in to out with the new words. Returns how many they are now, or 0 when nothing changes or out is
// too small.
static int rename_codes(const u16* in, int n, u16* out, int font)
{
    bool changed = false, page_wraps = false, line = false;
    int m = 0, page = 0, i = 0, k;
    u16 number = 0;
    u32 r;

    while (i <= n) {
        const bool start = i == 0 || !alphanumeric(in[i - 1]) || in[i] == ' ' || in[i] == LINE;
        int took = 0;

        if (m > OUT_MAX - 64) {
            return 0;
        }
        for (r = 0; r < sizeof(rules) / sizeof(rules[0]) && start && took == 0; r++) {
            took = match(in + i, rules[r].from, &number, &line);
        }
        if (took != 0) {
            const char* to = rules[r - 1].to;
            const u16 space = line && !rules[r - 1].wrap ? LINE : ' ';

            for (k = 0; to[k] != '\0'; k++) {
                out[m++] = to[k] == '#' ? number : to[k] == '~' ? FIXED_SPACE : to[k] == ' ' ? space : (u8) to[k];
            }
            i += took;
            changed = true;
            page_wraps |= rules[r - 1].wrap;
            continue;
        }
        if (i == n || in[i] == PAGE || in[i] == END) {
            if (page_wraps) {
                wrap(out + page, m - page, font);
            }
            page_wraps = false;
            page = m + 1;
        }
        out[m++] = in[i++];
    }
    for (i = 0; i < m; i++) {
        out[i] = out[i] == FIXED_SPACE ? ' ' : out[i];
    }
    return changed ? m - 1 : 0;
}

// Writes the text with the new words to out, or only counts when out is NULL. Returns its bytes with the end, or 0 when
// the text stays as it is.
static int rename_text(const u8* text, u8* out, int font)
{
    static u16 in[TEXT_MAX + 1], codes[OUT_MAX + 1];
    int bytes;
    const int n = text_read(text, in, &bytes);
    int m, i;

    // Some lines of the game have a space before their end. It would split a phrase, and wrap would make two of it.
    for (i = m = 0; i < n; i++) {
        if (in[i] != ' ' || in[i + 1] != LINE) {
            in[m++] = in[i];
        }
    }
    in[m] = 0;
    m = rename_codes(in, m, codes, font);
    if (m == 0) {
        return 0;
    }
    if (out != NULL) {
        text_write(out, codes, m);
    }
    return text_size(codes, m) + 2;
}

static int find(const MessageGroup* group)
{
    int i;

    for (i = 0; i < GROUPS && opened[i].group != group; i++) {
    }
    return i;
}

MessageGroup* ps3_names_open(MessageGroup* group)
{
    const int slot = find(NULL);
    u32 size, at;
    int i, n = 0, bytes = 0;
    MessageGroup* out;

    if (slot == GROUPS || find(group) != GROUPS) {
        return NULL;
    }
    for (i = 0; i < group->count; i++) {
        const int text = rename_text((const u8*) group + group->entries[i].offset, NULL, group->font);

        n += text != 0;
        bytes += (text + 1) & ~1;
    }
    size = offsetof(MessageGroup, entries) + (u32) n * sizeof(group->entries[0]);
    if (n == 0 || (out = malloc(size + (u32) bytes)) == NULL) {
        return NULL;
    }
    memcpy(out, group, offsetof(MessageGroup, entries));
    out->count = (u16) n;
    out->next = out->previous = NULL;
    for (i = 0, n = 0, at = size; i < group->count; i++) {
        const u8* text = (const u8*) group + group->entries[i].offset;
        const int length = rename_text(text, NULL, group->font);

        if (length != 0) {
            rename_text(text, (u8*) out + at, group->font);
            out->entries[n].key = group->entries[i].key;
            out->entries[n++].offset = at;
            at += (u32) (length + 1) & ~1u;
        }
    }
    opened[slot].group = group;
    opened[slot].names = out;
    opened[slot].id = group->id;
    ps3_names_update();
    return out;
}

MessageGroup* ps3_names_close(MessageGroup* group)
{
    const int slot = group != NULL ? find(group) : GROUPS;
    MessageGroup* out;

    if (slot == GROUPS) {
        return NULL;
    }
    out = opened[slot].names;
    opened[slot].group = opened[slot].names = NULL;
    return out;
}

void ps3_names_update(void)
{
    const bool playstation = ps3_option(OPT_ICONS) == ICONS_PLAYSTATION;
    int i;

    lbl_802EF0A8[CONSOLE_Y] = playstation ? PS3_Y : 0;
    for (i = 0; i < GROUPS; i++) {
        if (opened[i].group != NULL) {
            opened[i].names->id = playstation ? opened[i].id : HIDDEN;
        }
    }
}
