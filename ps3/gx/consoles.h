// The PSP and the PS3 in place of the Game Boy Advance and the GameCube on the menu sheets (icons.c).
#ifndef PS3_GX_CONSOLES_H
#define PS3_GX_CONSOLES_H

#include <dolphin/types.h>

enum { CONSOLE_PSP, CONSOLE_PS3 };

// Draws one with its shadow over w x h texels at px: its corner is at left, top, and width scales it, up to its stored
// width (PSP 121, PS3 120). See icons_paint for px.
void console_draw(u32* px, u32 pitch, int w, int h, int console, int left, int top, int width);

#endif
