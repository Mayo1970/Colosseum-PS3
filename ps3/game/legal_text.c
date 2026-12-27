// The names of a Pokemon and its trainer: the characters of each format, the names of species and the word filter.
#include <string.h>

#include "legal_data.h"

enum { QUOTE_LEFT = 0xB1, QUOTE_RIGHT = 0xB2, UNKNOWN = 0xB7, END_GBA = 0xFF, NOT_NEXT = 0xFFFF };

static u16 quote(u8 c, int language)
{
    switch (language) {
    case LANG_EN:
    case LANG_IT:
    case LANG_ES:
        return c == QUOTE_LEFT ? 0x201C : 0x201D;
    case LANG_FR:
        return c == QUOTE_LEFT ? 0xAB : 0xBB;
    case LANG_DE:
        return c == QUOTE_LEFT ? 0x201E : 0x201C;
    }
    return c == QUOTE_LEFT ? 0x300E : 0x300F;
}

int legal_load_gba(const u8* raw, int size, int language, u16* out)
{
    int i;

    for (i = 0; i < size; i++) {
        const u16 c = raw[i] == QUOTE_LEFT || raw[i] == QUOTE_RIGHT ? quote(raw[i], language)
                                                                   : legal_chars[language == LANG_JP][raw[i]];

        if (c == 0) {
            break;
        }
        out[i] = c;
    }
    return i;
}

// StringConverter3GC.RemapGlyphs3GBA.
void legal_gc_to_gba(const u8* raw, int region, int language, u8* out, int size)
{
    const u16* table = legal_chars_gc[region == REGION_J || language == LANG_JP];
    const bool quotes = region == REGION_PAL && (language == LANG_FR || language == LANG_DE);
    int i, b;

    memset(out, 0, (size_t) size);
    for (i = 0; i < size; i++) {
        const u16 c = (u16) (raw[i * 2] << 8 | raw[i * 2 + 1]);

        if (c == 0) {
            out[i] = END_GBA;
            return;
        }
        for (b = 0; b < 256 && table[b] != c; b++) {
        }
        if (b == 256) {
            b = UNKNOWN;
        }
        if (quotes && (c == 0xAB || c == 0x201E)) {
            b = QUOTE_LEFT;
        } else if (quotes && (c == 0xBB || c == 0x201C)) {
            b = QUOTE_RIGHT;
        }
        out[i] = (u8) b;
    }
}

// StringConverter3GC.RemapGlyphs3GC, for a region other than Europe.
void legal_gba_to_gc(const u8* raw, int size, int region, int language, u8* out)
{
    const u16* table = legal_chars_gc[region == REGION_J || language == LANG_JP];
    int i;

    memset(out, 0, (size_t) size * 2);
    for (i = 0; i < size && table[raw[i]] != 0; i++) {
        out[i * 2] = (u8) (table[raw[i]] >> 8);
        out[i * 2 + 1] = (u8) table[raw[i]];
    }
}

int legal_load_gc(const u8* raw, int region, int language, u16* out)
{
    u8 gba[NAME_GC / 2], gc[NAME_GC];
    int i;

    if (region != 0 && (region == REGION_J) != (language == LANG_JP)) {
        legal_gc_to_gba(raw, region, language, gba, NAME_GC / 2);
        legal_gba_to_gc(gba, NAME_GC / 2, language == LANG_JP ? REGION_J : REGION_U, language, gc);
        raw = gc;
    }
    for (i = 0; i < NAME_GC / 2; i++) {
        const u16 c = (u16) (raw[i * 2] << 8 | raw[i * 2 + 1]);

        if (c == 0) {
            break;
        }
        out[i] = c;
    }
    return i;
}

static bool is_text(const u16* s, int len, u16 at)
{
    const u16* t = &legal_text[at];
    int i;

    for (i = 0; i < len && s[i] == t[i]; i++) {
    }
    return i == len && t[len] == 0;
}

bool legal_is_species(const u16* s, int len, u16 species, int language)
{
    return language > 0 && language < LEGAL_LANGUAGES && language != LANG_6
           && is_text(s, len, legal_species_names[language][species]);
}

bool legal_is_species_any(const u16* s, int len, u16 species)
{
    int l;

    for (l = LANG_JP; l < LEGAL_LANGUAGES; l++) {
        if (legal_is_species(s, len, species, l)) {
            return true;
        }
    }
    return false;
}

bool legal_is_listed(const u16* s, int len)
{
    int l, n;

    for (l = LANG_JP; l < LEGAL_LANGUAGES; l++) {
        for (n = 1; n <= MAX_SPECIES && l != LANG_6; n++) {
            if (is_text(s, len, legal_species_list[l][n])) {
                return true;
            }
        }
    }
    return false;
}

static u16 lower(u16 c)
{
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0xFF21 && c <= 0xFF3A)) {
        return (u16) (c + 0x20);
    }
    return c == 0x152 ? 0x153 : c;
}

// TextNormalizer.Normalize; the halfwidth katakana that it also changes are in no character table of these games.
static int normalize(const u16* s, int len, u16* out)
{
    // The small kana that go to the big one after them.
    static const u16 small[] = { 0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE };
    int i, n = 0;
    unsigned k;

    for (i = 0; i < len; i++) {
        u16 c = s[i];

        if (c == ' ' || c == 0x3000) {
            continue;
        }
        c = lower(c);
        if (c >= 0x3041 && c <= 0x3096) {
            c = (u16) (c + 0x60);
        } else if ((c >= 0xFF10 && c <= 0xFF19) || (c >= 0xFF41 && c <= 0xFF5A)) {
            c = (u16) (c - 0xFEE0);
        }
        for (k = 0; k < sizeof(small) / sizeof(small[0]) && small[k] != c; k++) {
        }
        if (k < sizeof(small) / sizeof(small[0])) {
            c++;
        } else if (c == 0x30F5) {
            c = 0x30AB;
        } else if (c == 0x30F6) {
            c = 0x30B1;
        }
        out[n++] = c;
    }
    return n;
}

static bool pattern_at(const u16* p, int size, const u16* s, int len, bool to_end)
{
    int i, at = 0;

    for (i = 0; i < size; i++, at++) {
        if (at == len) {
            return false;
        }
        if (p[i] == NOT_NEXT) {
            if (s[at] == p[++i]) {
                return false;
            }
        } else if (s[at] != p[i]) {
            return false;
        }
    }
    return !to_end || at == len;
}

bool legal_word_filtered(const u16* name, int len)
{
    u16 s[MAX_CHARS], low[MAX_CHARS];
    const u16* p = legal_words;
    int free = 0, list, i, n;

    for (i = 0; i < len && (name[i] == ' ' || name[i] == 0x3000); i++) {
    }
    if (len <= 1 || i == len) {
        return false;
    }
    for (i = 0; i < len; i++) {
        low[i] = lower(name[i]);
    }
    for (i = 0; i < legal_free_count; i++) {
        if (is_text(low, len, legal_free[i].name)) {
            free = legal_free[i].lists;
        }
    }
    n = normalize(name, len, s);
    for (list = 1; list <= 2; list++, p++) {
        for (; *p != 0xFFFF; p += 1 + (*p >> 2)) {
            const int size = *p >> 2;

            for (i = 0; i <= n && !(free & list) && (i == 0 || !(*p & 1)); i++) {
                if (pattern_at(p + 1, size, s + i, n - i, (*p & 2) != 0)) {
                    return true;
                }
            }
        }
    }
    return false;
}
