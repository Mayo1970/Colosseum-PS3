// The pictures are scaled copies of two drawings from Wikimedia Commons, see CREDITS.md.
#include "consoles.h"

#include <math.h>

#include "shapes.h"

// consoles.bin: 256 colours as 0xAARRGGBB with the alpha multiplied in, then the texels of each picture, a byte each
// that is the number of its colour.
extern const u8 consoles_bin[];
#define COLORS 256

static const struct {
    s16 w, h;
    int at;
} pictures[] = { [CONSOLE_PSP] = { 121, 51, 0 }, [CONSOLE_PS3] = { 120, 167, 121 * 51 } };

#define SHADOW_ALPHA 0.6f

// The mean of the picture from x0, y0 to x1, y1 in its texels, which is clear outside its edges. out is a, r, g, b from 0
// to 255, with the alpha multiplied in.
static void mean(int console, float x0, float y0, float x1, float y1, float out[4])
{
    const u32* colors = (const u32*) (const void*) consoles_bin;
    const u8* texels = consoles_bin + COLORS * 4 + pictures[console].at;
    const int w = pictures[console].w, h = pictures[console].h;
    const float area = (x1 - x0) * (y1 - y0);
    int x, y, i;

    out[0] = out[1] = out[2] = out[3] = 0;
    for (y = (int) fmaxf(y0, 0); y < h && (float) y < y1; y++) {
        const float high = fminf(y1, (float) (y + 1)) - fmaxf(y0, (float) y);

        for (x = (int) fmaxf(x0, 0); x < w && (float) x < x1; x++) {
            const float part = high * (fminf(x1, (float) (x + 1)) - fmaxf(x0, (float) x)) / area;
            const u32 c = colors[texels[y * w + x]];

            for (i = 0; i < 4 && c != 0; i++) {
                out[i] += part * (float) (c >> (24 - 8 * i) & 0xFF);
            }
        }
    }
}

void console_draw(u32* px, u32 pitch, int w, int h, int console, int left, int top, int width)
{
    const float k = (float) pictures[console].w / (float) width;
    int x, y;

    for (y = 0; y < h; y++, px += pitch / 4) {
        for (x = 0; x < w; x++) {
            const float sx = (float) (x - left) * k, sy = (float) (y - top) * k;
            float c[4];

            // The shadow lies 1 to the right and 2 down, and is soft over 3 texels.
            mean(console, sx - 2 * k, sy - 3 * k, sx + k, sy, c);
            over(&px[x], 0, SHADOW_ALPHA * c[0] / 255);
            mean(console, sx, sy, sx + k, sy + k, c);
            if (c[0] > 0) {
                const float a = 255 / c[0];

                over(&px[x],
                     (u32) fminf(c[1] * a + 0.5f, 255) << 16 | (u32) fminf(c[2] * a + 0.5f, 255) << 8 |
                         (u32) fminf(c[3] * a + 0.5f, 255),
                     fminf(c[0] / 255, 1));
            }
        }
    }
}
