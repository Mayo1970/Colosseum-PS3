// The Generation 3 legality rules of PKHeX, for a file of a Pokemon.
#ifndef PS3_GAME_LEGAL_H
#define PS3_GAME_LEGAL_H

#include <stdbool.h>

#define LEGAL_TEXT 48

// Takes a .pk3, .ck3 or .xk3 file. True: record is the Pokemon as Colosseum keeps it. False: why, in two lines.
bool legal_check(const unsigned char* file, unsigned size, unsigned char record[0x138], char why[2][LEGAL_TEXT]);

#endif
