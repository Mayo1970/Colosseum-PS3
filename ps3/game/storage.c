// "Memory Card in Slot A" becomes "system storage", which is where the port saves. The disc image does not change.
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "text.h"

void ps3_storage_text(u8* text);

#define SLOT (CONTROL | 0x31)
#define SIZE_BYTE 7

// The first rule that fits is used. In from, a space also stands for a line's end, and $ for the slot's name; in to, |
// ends a line. A text cannot grow, so the new words are shorter: "Memory Card" alone becomes only "storage".
static const struct {
    const char *from, *to;
} rules[] = {
    { "the Nintendo GameCube Memory Card Screen", "the card folder in USRDIR" },
    { "a Memory Card was not loaded from Slot A at", "the|system storage was not loaded|at" },
    { "Memory Card is properly inserted in $", "storage has free space" },
    { "a Memory Card into Slot A", "the system storage" },
    { "a Memory Card from Slot A", "the system storage" },
    { "a Memory Card", "the storage" },
    { "Memory Card in Slot A", "system storage" },
    { "Memory Card in $", "system storage" },
    { "device in Slot A", "system storage" },
    { "device in $", "storage" },
    { "Memory Card", "storage" },
};

static bool letter(u16 c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool line_end(u16 c)
{
    return c == 0 || c == LINE || c == END || c == PAGE;
}

// How many codes from covers at p, 0 when it does not fit. *lines gets the number of line ends among them.
static int match(const u16* p, const char* from, int* lines)
{
    int n;

    *lines = 0;
    for (n = 0; from[n] != '\0'; n++) {
        if (from[n] == ' ' && p[n] == LINE) {
            ++*lines;
        } else if (p[n] != (from[n] == '$' ? SLOT : (u8) from[n])) {
            return 0;
        }
    }
    return letter(p[n]) ? 0 : n;
}

// Where to put the line end that was in from, so that the longer line is as short as possible: -1 for before to, the
// index of a space in to, or to's length for behind it and the punctuation that follows.
static int line_place(const char* to, int before, const u16* rest)
{
    int size, marks = 0, after = 0, best, best_long, i;

    for (size = 0; to[size] != '\0'; size++) {
    }
    while (!line_end(rest[after])) {
        after++;
    }
    while (rest[marks] == '.' || rest[marks] == ',' || rest[marks] == '!' || rest[marks] == '?') {
        marks++;
    }
    best = size;
    best_long = before + size + marks > after - marks - 1 ? before + size + marks : after - marks - 1;
    for (i = -1; i < size; i++) {
        const int first = before + i, second = size - i - 1 + after;

        if ((i < 0 ? before > 0 : to[i] == ' ') && (first > second ? first : second) < best_long) {
            best = i;
            best_long = first > second ? first : second;
        }
    }
    return best;
}

int text_read(const u8* text, u16* codes, int* bytes)
{
    const u8* p = text;
    int n = 0;

    while (p[0] != 0 || p[1] != 0) {
        if (n == TEXT_MAX) {
            return -1;
        }
        if (p[0] == 0xFF && p[1] == 0xFF) {
            codes[n++] = p[2] == SIZE_BYTE ? SIZE | p[3] : CONTROL | p[2];
            p += p[2] == SIZE_BYTE ? 4 : 3;
        } else {
            codes[n++] = (u16) (p[0] << 8 | p[1]);
            p += 2;
        }
    }
    codes[n] = 0;
    *bytes = (int) (p - text);
    return n;
}

int text_size(const u16* codes, int n)
{
    int bytes = 0, i;

    for (i = 0; i < n; i++) {
        bytes += codes[i] < CONTROL || codes[i] >= SIZE + 0x100 ? 2 : (codes[i] & 0xFF00) == SIZE ? 4 : 3;
    }
    return bytes;
}

void text_write(u8* w, const u16* codes, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        if (codes[i] >= CONTROL && codes[i] < SIZE + 0x100) {
            *w++ = 0xFF;
            *w++ = 0xFF;
            if ((codes[i] & 0xFF00) == SIZE) {
                *w++ = SIZE_BYTE;
            }
            *w++ = (u8) codes[i];
        } else {
            *w++ = (u8) (codes[i] >> 8);
            *w++ = (u8) codes[i];
        }
    }
    w[0] = w[1] = 0;
}

void ps3_storage_text(u8* text)
{
    static u16 in[TEXT_MAX + 1], out[TEXT_MAX + 64];
    int bytes, m = 0, line = 0, i = 0;
    const int n = text_read(text, in, &bytes);
    bool changed = false;

    while (i < n && m < TEXT_MAX) {
        const char* to = NULL;
        int took = 0, lines = 0, place, k;
        u32 r;

        if ((in[i] == 'M' || in[i] == 'a' || in[i] == 'd' || in[i] == 't') && (i == 0 || !letter(in[i - 1]))) {
            for (r = 0; r < sizeof(rules) / sizeof(rules[0]) && took == 0; r++) {
                took = match(in + i, rules[r].from, &lines);
                to = rules[r].to;
            }
        }
        if (took == 0) {
            line = line_end(in[i]) ? 0 : line + ((in[i] & 0xFF00) != SIZE);
            out[m++] = in[i++];
            continue;
        }
        changed = true;
        i += took;
        place = lines != 0 && strchr(to, '|') == NULL ? line_place(to, line, in + i) : -2;
        if (place == -1) {
            out[m - 1] = LINE;
            line = 0;
        }
        for (k = 0; to[k] != '\0'; k++) {
            out[m] = to[k] == '|' || k == place ? LINE : (u8) to[k];
            line = out[m++] == LINE ? 0 : line + 1;
        }
        if (k == place) {
            while (in[i] == '.' || in[i] == ',' || in[i] == '!' || in[i] == '?') {
                out[m++] = in[i++];
            }
            if (in[i] == ' ') {
                out[m++] = LINE;
                line = 0;
                i++;
            }
        }
    }
    // Codes that are left did not fit in out.
    if (changed && i >= n && text_size(out, m) <= bytes) {
        text_write(text, out, m);
    }
}
