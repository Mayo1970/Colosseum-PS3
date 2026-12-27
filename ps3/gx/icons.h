// PlayStation buttons, the PS3 with its pad and the PSP in place of Nintendo's, painted on the decoded menu sheets.
#ifndef PS3_GX_ICONS_H
#define PS3_GX_ICONS_H

#include <stdbool.h>

#include <dolphin/types.h>

enum {
    ICON_CROSS, ICON_SQUARE, ICON_CIRCLE, ICON_TRIANGLE, ICON_L2, ICON_R2, ICON_LSTICK, ICON_RSTICK, ICON_START,
    ICON_UP, ICON_RIGHT, ICON_DOWN, ICON_LEFT, ICON_LEFT_RIGHT
};

// The sheet with this format and size, or -1. A texture is that sheet only when icons_match is true for the hash of its
// GX data (tex_hash). icons_match does not take -1.
int icons_sheet(u32 fmt, u32 width, u32 height);
bool icons_match(int sheet, u32 hash);
// px: 0xAARRGGBB texels, pitch bytes a row.
void icons_paint(int sheet, u32* px, u32 pitch);
// Draws one texel of a face button of radius r over *px. x, y is the texel's place from the button's middle.
void icons_face(u32* px, int icon, float x, float y, float r);
// The same for the directional pad, with one arm lit (ICON_UP to ICON_LEFT) or two (ICON_LEFT_RIGHT). r is half its
// width.
void icons_arrows(u32* px, int icon, float x, float y, float r);
// A face button or a trigger as a font glyph: 4 bits a pixel, the left one high; width is even.
void icons_glyph(u8* out, int icon, int width, int height);

#endif
