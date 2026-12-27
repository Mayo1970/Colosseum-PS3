// Puts a Pokemon from a file in USRDIR/pkm in Box 1, slot 1, in place of the one there. The game keeps it once the
// player saves.
#ifndef PS3_GAME_IMPORT_H
#define PS3_GAME_IMPORT_H

#include <stdbool.h>

enum { IMPORT_LISTING, IMPORT_LIST, IMPORT_CHECKING, IMPORT_DONE, IMPORT_REFUSED };

// Starts a thread that reads the folder again. Does nothing while the last read or check is not finished.
void ps3_import_open(void);
// Call on the game's thread: puts a checked Pokemon in the box, if the game allows it. Returns the state; *changed says
// whether a read or a check just ended.
int ps3_import_poll(bool* changed);
int ps3_import_state(void);
int ps3_import_count(void);
const char* ps3_import_name(int file);
void ps3_import_pick(int file);
// Line 0 or 1 of the message about the last pick, or about a thread that did not start.
const char* ps3_import_text(int line);

#endif
