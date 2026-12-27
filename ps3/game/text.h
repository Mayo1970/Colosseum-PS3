// The game's message texts as codes, for the port's changes to them (storage.c, names.c).
#ifndef PS3_GAME_TEXT_H
#define PS3_GAME_TEXT_H

#include <dolphin/types.h>

// A character is its own code. A control is 0xFFFF and a byte in the text, or two bytes for a size; as a code it is
// CONTROL | byte, or SIZE | size.
enum { CONTROL = 0xF000, SIZE = 0xF700, LINE = CONTROL, END = CONTROL | 2, PAGE = CONTROL | 3 };
#define TEXT_MAX 512

// Reads a text into codes, which has room for TEXT_MAX + 1. Returns how many they are without the end, or -1 when more
// than TEXT_MAX. *bytes gets the text's length.
int text_read(const u8* text, u16* codes, int* bytes);
// The bytes that n codes take in a text, without the 0 that ends it.
int text_size(const u16* codes, int n);
void text_write(u8* text, const u16* codes, int n);

#endif
