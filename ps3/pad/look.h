// The look of the options' menu: the game's battle window, with the game's own letters. One thread at a time.
#ifndef PS3_PAD_LOOK_H
#define PS3_PAD_LOOK_H

#include <stdbool.h>

#include <dolphin/types.h>

// The picture's size in units; each place and length below is in units too.
#define LOOK_W 448
#define LOOK_H 344

// The game's numbers of its fonts: the one of "FIGHT", and a small one.
enum { LOOK_LARGE = 1, LOOK_SMALL = 2 };
// The buttons that look_key draws: left and right in one, SELECT, Cross and Circle (the game's A and B), and the
// GameCube's A and B.
enum { KEY_TURN, KEY_SELECT, KEY_CROSS, KEY_CIRCLE, KEY_A, KEY_B };

#define LOOK_WHITE 0xFFFFFFu
#define LOOK_YELLOW 0xFFE860u

// Starts a picture with the empty window. half: the pixels of two units. pixels has room for LOOK_W * half / 2 by
// LOOK_H * half / 2 of them, 0xAARRGGBB, and the calls below draw into it.
void look_begin(u32* pixels, int half);
// y is the top of the font's box. A text that is too long for the window is cut. Returns where the text ends.
float look_text(int font, float x, float y, const char* s, u32 rgb);
bool look_fits(int font, float x, const char* s);
void look_text_middle(int font, float x, float y, const char* s, u32 rgb);
// Draws the cursor on the row whose text is at y.
void look_cursor(float y);
// The arrow beside a value whose text is at y. x is the arrow's middle; dir is -1 for left, 1 for right.
void look_arrow(float x, float y, int dir);
// White text on a coloured label, as the game shows the types.
void look_label(float x, float y, float w, u32 rgb, const char* s);
// A button and its text in the tab at the bottom. Returns the place of the next one.
float look_key(float x, int key, const char* s);

#endif
