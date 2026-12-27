// The menu's window, letters and marks. See look.h. Colours and edges are those of the game's sheet menu_009.
#include "look.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <dolphin/os.h>

#include "../gx/icons.h"
#include "../gx/shapes.h"

#define COUNT(a) ((int) (sizeof(a) / sizeof((a)[0])))
#define FONTS 3
#define FIRST ' '
#define LAST '~'
#define TEXT_END 424
#define KEYS_Y 330

typedef struct Panel {
    float x, y, w, h, round;
} Panel;

// The name tab, the window, the tab of the buttons; they are one piece.
static const Panel metal[] = { { 4, 3, 220, 60, 11 }, { 4, 32, 440, 288, 11 }, { 176, 290, 252, 51, 9 } };
// The openings with dark glass. The last one is only a groove.
static const Panel glass[] = { { 17, 8, 194, 24, 4 }, { 17, 44, 414, 224, 4 }, { 17, 274, 414, 40, 4 },
                               { 17, 36, 400, 4, 0 } };
// Between these the window does not change from left to right.
static const struct {
    int from, to;
} flat[] = { { 24, 170 }, { 230, 414 } };

// The game's fonts (src/game/gs_msg.c), one after the other: each has its number first, and at byte 4 the distance to the
// next, 0 in the last.
extern const u8 lbl_8027A500[];

typedef struct Letter {
    u8* cover; // how much of each pixel it covers, 0 to 255; NULL until it is needed, or without memory
    s16 w, h, advance, top; // w, h: of cover, in pixels with the margins; advance, top: in units
} Letter;

static u32* px;
static float scale;
static int width, height;
static Letter letters[FONTS][LAST - FIRST + 1];
static int letters_half;

// The distance to a panel, below 0 inside; *up is -1 at an edge that faces up, 1 at one that faces down, 0 at a side.
static float panel(const Panel* b, float x, float y, float* up)
{
    const float hx = 0.5f * b->w, hy = 0.5f * b->h, dy = y - b->y - hy, sign = dy < 0 ? -1 : 1;
    const float qx = fabsf(x - b->x - hx) - hx + b->round, qy = fabsf(dy) - hy + b->round;

    if (qx > 0 && qy > 0) {
        const float l = sqrtf(qx * qx + qy * qy);

        *up = sign * qy / l;
        return l - b->round;
    }
    *up = qy > qx ? sign : 0;
    return fmaxf(qx, qy) - b->round;
}

static bool near_panel(const Panel* b, float y)
{
    return y > b->y - 4 && y < b->y + b->h + 4;
}

static u32 metal_color(float t)
{
    static const struct {
        float at;
        u32 rgb;
    } steps[] = { { 0, 0x9AAAB1 },     { 0.2f, 0x8B9AA1 }, { 0.45f, 0x707A7F },
                  { 0.62f, 0x666B78 }, { 0.8f, 0x545B5E }, { 1, 0x484D4E } };
    int i;

    for (i = 0; i < COUNT(steps) - 2 && t > steps[i + 1].at; i++) {
    }
    return mix(steps[i].rgb, steps[i + 1].rgb, unit((t - steps[i].at) / (steps[i + 1].at - steps[i].at)));
}

static u32 edge_color(u32 rgb, float up, u32 above, u32 below)
{
    return up < -0.3f ? mix(rgb, above, 0.8f * -up) : up > 0.3f ? mix(rgb, below, 0.8f * up) : mix(rgb, 0, 0.22f);
}

// Adds the window at x, y to sum: alpha, then red, green and blue times alpha. Returns the distance to the nearest line
// of an edge.
static float window_at(float x, float y, float sum[4])
{
    float d = 1e9f, up = 0, line, n, a;
    u32 rgb = 0;
    int i;

    for (i = 0; i < COUNT(metal); i++) {
        const float e = near_panel(&metal[i], y) ? panel(&metal[i], x, y, &n) : 1e9f;

        if (e < d) {
            d = e;
            up = n;
        }
    }
    line = fminf(fabsf(d), fabsf(d + 1));
    if (d >= 0) {
        float shadow = 1e9f;

        for (i = 0; i < COUNT(metal); i++) {
            if (near_panel(&metal[i], y)) {
                shadow = fminf(shadow, panel(&metal[i], x - 0.5f, y - 1.2f, &n));
            }
        }
        a = unit(1 - shadow / 2.6f);
        a = 0.5f * a * a;
    } else {
        a = 1;
        rgb = metal_color(y / 320);
        if (d > -1) {
            rgb = edge_color(rgb, up, 0xF0F4F6, 0x0C0E0F);
        }
        for (i = 0; i < COUNT(glass); i++) {
            const float e = near_panel(&glass[i], y) ? panel(&glass[i], x, y, &n) : 1e9f;

            line = fminf(line, fminf(fabsf(e), fabsf(e - 1)));
            if (e < 0) {
                const float s = unit(1 + e / 4);

                rgb = mix(mix(0x122020, 0x2A4646, unit((y - 8) / 300)), 0, 0.45f * s);
                a = 0.87f + 0.08f * s;
            } else if (e < 1) {
                rgb = edge_color(rgb, n, 0x0A0D0E, 0xF4F6F7);
            }
        }
    }
    sum[0] += a;
    for (i = 0; i < 3; i++) {
        sum[1 + i] += a * (float) ((rgb >> (16 - 8 * i)) & 0xFF);
    }
    return line;
}

static u32 window_pixel(int x, int y)
{
    float s[4] = { 0, 0, 0, 0 };
    float n = 1;
    int i;

    // Away from the lines one sample is enough.
    if (window_at(((float) x + 0.5f) / scale, ((float) y + 0.5f) / scale, s) < 1 / scale) {
        n = 4;
        memset(s, 0, sizeof(s));
        for (i = 0; i < 4; i++) {
            window_at(((float) x + 0.25f + 0.5f * (float) (i & 1)) / scale,
                      ((float) y + 0.25f + 0.5f * (float) (i >> 1)) / scale, s);
        }
    }
    return s[0] <= 0 ? 0
                     : (u32) (s[0] / n * 255.0f + 0.5f) << 24 | (u32) (s[1] / s[0] + 0.5f) << 16 |
                           (u32) (s[2] / s[0] + 0.5f) << 8 | (u32) (s[3] / s[0] + 0.5f);
}

static void window(u32* out)
{
    int x, y, i;

    for (y = 0; y < height; y++, out += width) {
        for (x = 0; x < width; x++) {
            bool same = false;

            for (i = 0; i < COUNT(flat); i++) {
                same |= (float) x > (float) flat[i].from * scale && (float) x < (float) flat[i].to * scale;
            }
            out[x] = same ? out[x - 1] : window_pixel(x, y);
        }
    }
}

void look_begin(u32* pixels, int half)
{
    // The empty window is kept until half changes: its shapes take much longer than a copy.
    static u32* empty;
    static int empty_half;

    px = pixels;
    scale = 0.5f * (float) half;
    width = LOOK_W * half / 2;
    height = LOOK_H * half / 2;
    if (letters_half != half) {
        int f, c;

        for (f = 0; f < FONTS; f++) {
            for (c = 0; c < COUNT(letters[f]); c++) {
                free(letters[f][c].cover);
            }
        }
        memset(letters, 0, sizeof(letters));
        letters_half = half;
    }
    if (empty_half != half) {
        free(empty);
        empty = malloc((size_t) (width * height) * 4);
        empty_half = half;
        if (empty != NULL) {
            window(empty);
        } else {
            OSReport("menu: no memory for the window, each picture draws it again\n");
        }
    }
    if (empty != NULL) {
        memcpy(px, empty, (size_t) (width * height) * 4);
    } else {
        window(px);
    }
}

static u32 word(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

static const u8* font_at(int font)
{
    const u8* f = lbl_8027A500;

    while ((f[0] << 8 | f[1]) != font && word(f + 4) != 0) {
        f += word(f + 4);
    }
    return f;
}

// The record of character c, or NULL.
static const u8* record(const u8* bank, int c)
{
    const u8 *at = bank + 16, *end = at + 8 * (bank[0] << 8 | bank[1]);

    while (at < end && (at[0] << 8 | at[1]) != c) {
        at += 8;
    }
    return at < end ? at : NULL;
}

static float texel(const u8* from, int w, int h, int x, int y)
{
    if (x < 0 || y < 0 || x >= w || y >= h) {
        return 0;
    }
    from += y * ((w + 1) / 2) + x / 2;
    return (float) ((x & 1) ? *from & 15 : *from >> 4) / 15.0f;
}

static float cubic(const float v[4], float t)
{
    return v[1] + 0.5f * t * (v[2] - v[0] + t * (2 * v[0] - 5 * v[1] + 4 * v[2] - v[3] +
                                                 t * (3 * (v[1] - v[2]) + v[3] - v[0])));
}

// The space around a letter's own box, in pixels.
static int margin(void)
{
    return (int) scale + 1;
}

// Enlarges the letter with cubic interpolation and then a steeper edge, so it is neither blocky nor blurred.
static void letter_make(int font, int c)
{
    const u8 *bank = font_at(font) + 8, *entry = record(bank, c);
    const int m = margin();
    const float steep = scale > 1 ? 1.7f : 1;
    Letter* l = &letters[font][c - FIRST];
    const u8* from;
    int i, j, x, y;

    entry = entry != NULL ? entry : record(bank, '?');
    from = bank + word(bank + 4) + (word(entry + 4) & 0xFFFFFF);
    l->advance = entry[2];
    l->top = (s8) entry[4];
    l->w = (s16) ((float) entry[2] * scale + 0.5f) + 2 * m;
    l->h = (s16) ((float) entry[3] * scale + 0.5f) + 2 * m;
    l->cover = malloc((size_t) (l->w * l->h));
    for (y = 0; l->cover != NULL && y < l->h; y++) {
        for (x = 0; x < l->w; x++) {
            const float u = ((float) (x - m) + 0.5f) / scale - 0.5f, v = ((float) (y - m) + 0.5f) / scale - 0.5f;
            const int iu = (int) floorf(u), iv = (int) floorf(v);
            float rows[4], row[4];

            for (j = 0; j < 4; j++) {
                for (i = 0; i < 4; i++) {
                    row[i] = texel(from, entry[2], entry[3], iu + i - 1, iv + j - 1);
                }
                rows[j] = cubic(row, u - (float) iu);
            }
            l->cover[y * l->w + x] =
                (u8) (unit((cubic(rows, v - (float) iv) - 0.5f) * steep + 0.5f) * 255.0f + 0.5f);
        }
    }
}

static const Letter* letter(int font, char c)
{
    const int at = c >= FIRST && c <= LAST ? c : '?';

    if (letters[font][at - FIRST].cover == NULL) {
        letter_make(font, at);
    }
    return &letters[font][at - FIRST];
}

// As over(), but only for a texel that is nearly opaque already, as its alpha does not weigh the colours. It uses whole
// numbers, and one multiplication for red and blue. a: 0 to 256.
static void blend(u32* at, u32 rgb, u32 a)
{
    const u32 under = *at, b = 256 - a;

    *at = ((under >> 24) * b + 255 * a) >> 8 << 24 |
          ((((under & 0xFF00FF) * b + (rgb & 0xFF00FF) * a) >> 8) & 0xFF00FF) |
          ((((under & 0xFF00) * b + (rgb & 0xFF00) * a) >> 8) & 0xFF00);
}

// alpha: 0 to 256.
static void letter_draw(const Letter* l, int x0, int y0, u32 rgb, u32 alpha)
{
    const u8* from = l->cover;
    int x, y;

    for (y = y0; from != NULL && y < y0 + l->h; y++) {
        for (x = x0; x < x0 + l->w; x++, from++) {
            if (*from != 0 && x >= 0 && y >= 0 && x < width && y < height) {
                blend(&px[y * width + x], rgb, (*from + (*from >> 7)) * alpha >> 8);
            }
        }
    }
}

static float space(int font)
{
    return (float) (font_at(font)[2] / 2);
}

static float text_width(int font, const char* s)
{
    float w = 0;

    for (; *s != '\0'; s++) {
        w += *s == ' ' ? space(font) : (float) letter(font, *s)->advance;
    }
    return w;
}

static int pixels(float units)
{
    return (int) floorf(units * scale + 0.5f);
}

// Draws s with a shadow as the game's text, or with an outline as on its labels. Stops before a letter that would pass
// TEXT_END. Returns where it stopped.
static float draw_text(int font, float x, float y, const char* s, u32 rgb, bool outline)
{
    const int m = margin(), one = pixels(1);
    int i;

    for (; *s != '\0'; s++) {
        const Letter* l;
        int x0, y0;

        if (*s == ' ') {
            x += space(font);
            continue;
        }
        l = letter(font, *s);
        if (x + (float) l->advance > TEXT_END) {
            break;
        }
        x0 = pixels(x) - m;
        y0 = pixels(y + (float) l->top - 2) - m;
        if (outline) {
            for (i = 0; i < 9; i++) {
                if (i != 4) {
                    letter_draw(l, x0 + (i % 3 - 1) * one, y0 + (i / 3 - 1) * one, 0x10181C, 205);
                }
            }
        } else {
            letter_draw(l, x0 + one, y0 + one, 0, 192);
        }
        letter_draw(l, x0, y0, rgb, 256);
        x += (float) l->advance;
    }
    return x;
}

float look_text(int font, float x, float y, const char* s, u32 rgb)
{
    return draw_text(font, x, y, s, rgb, false);
}

bool look_fits(int font, float x, const char* s)
{
    return x + text_width(font, s) <= TEXT_END;
}

void look_text_middle(int font, float x, float y, const char* s, u32 rgb)
{
    draw_text(font, x - 0.5f * text_width(font, s), y, s, rgb, false);
}

// Paints one pixel. p is its place from the middle that paint got, in pixels.
typedef void (*Paint)(u32* at, Point p, const void* arg);

// Calls fn for each pixel up to w beside the middle and h above or below it, all in units.
static void paint(float cx, float cy, float w, float h, Paint fn, const void* arg)
{
    const int x1 = pixels(cx + w), y1 = pixels(cy + h);
    int x, y;

    for (y = pixels(cy - h); y < y1; y++) {
        for (x = pixels(cx - w); x < x1; x++) {
            if (x >= 0 && y >= 0 && x < width && y < height) {
                fn(&px[y * width + x], (Point) { (float) x + 0.5f - cx * scale, (float) y + 0.5f - cy * scale }, arg);
            }
        }
    }
}

static void paint_band(u32* at, Point p, const void* arg)
{
    blend(at, 0x9CC4C4, (u32) (77 * (0.6f - 0.4f * p.x / (206 * scale))));
}

// The distance in pixels to the two red marks of the battle menu's cursor, below 0 inside.
static float cursor(Point p)
{
    static const Point tip = { 6, 0 }, end = { 0, 6.5f };
    float back;

    p.x /= scale;
    p.y = fabsf(p.y / scale);
    back = fmaxf(-7 - p.x, (p.x + 2.2f + p.y * 1.07f) * 0.68f);
    return fminf(segment(p, tip, end) - 0.8f, back) * scale;
}

static void paint_cursor(u32* at, Point p, const void* arg)
{
    over(at, 0, 0.7f * inside(cursor((Point) { p.x - scale, p.y - scale })));
    over(at, 0xC80A0A, inside(cursor(p)));
}

void look_cursor(float y)
{
    paint(224, y + 9, 206, 10, paint_band, NULL);
    paint(31, y + 9, 10, 10, paint_cursor, NULL);
}

static float arrow(Point p, int dir)
{
    p.x *= (float) dir / scale;
    p.y = fabsf(p.y / scale);
    return fmaxf(-3.4f - p.x, (p.x - 3.4f + p.y * 1.36f) * 0.6f) * scale;
}

static void paint_arrow(u32* at, Point p, const void* arg)
{
    const int dir = *(const int*) arg;

    over(at, 0, 0.7f * inside(arrow((Point) { p.x - scale, p.y - scale }, dir)));
    over(at, mix(0xFFF060, 0xC8A000, unit(0.5f + p.y / (9 * scale))), inside(arrow(p, dir)));
}

void look_arrow(float x, float y, int dir)
{
    paint(x, y + 9, 8, 8, paint_arrow, &dir);
}

typedef struct Label {
    float w, h;
    u32 rgb;
} Label;

static void paint_label(u32* at, Point p, const void* arg)
{
    const Label* l = arg;
    const float w = l->w * scale, h = l->h * scale, d = box(p, w, h, h), t = p.y / h;

    over(at, 0, 0.6f * inside(box((Point) { p.x - scale, p.y - scale }, w, h, h)));
    over(at, t < 0 ? mix(l->rgb, 0xFFFFFF, 0.45f * unit(-t)) : mix(l->rgb, 0, 0.35f * unit(t)), inside(d));
    over(at, mix(l->rgb, 0, 0.6f), 0.7f * inside(fabsf(d + 0.5f * scale) - 0.5f * scale));
}

void look_label(float x, float y, float w, u32 rgb, const char* s)
{
    const Label l = { 0.5f * w, 8.5f, rgb };

    paint(x + l.w, y + 9, l.w + 2, l.h + 2, paint_label, &l);
    draw_text(LOOK_LARGE, x + l.w - 0.5f * text_width(LOOK_LARGE, s), y, s, LOOK_WHITE, true);
}

static void paint_key(u32* at, Point p, const void* arg)
{
    const int key = *(const int*) arg;
    float d;

    if (key == KEY_CROSS || key == KEY_CIRCLE) {
        icons_face(at, key == KEY_CROSS ? ICON_CROSS : ICON_CIRCLE, p.x, p.y, 7.6f * scale);
    } else if (key == KEY_TURN) {
        icons_arrows(at, ICON_LEFT_RIGHT, p.x, p.y, 8.5f * scale);
    } else if (key == KEY_SELECT) {
        d = box(p, 8.5f * scale, 5 * scale, 1.2f * scale);
        over(at, mix(0x50545E, 0x1C1E26, unit(0.5f + p.y / (10 * scale))), inside(d));
        over(at, 0xA8AEBA, inside(fabsf(d + 0.4f * scale) - 0.4f * scale));
    } else {
        const u32 rgb = key == KEY_A ? 0x169078 : 0xB82818;

        d = sqrtf(p.x * p.x + p.y * p.y) - 7.6f * scale;
        over(at, mix(mix(rgb, 0xFFFFFF, 0.3f), mix(rgb, 0, 0.4f), unit(0.5f + p.y / (15 * scale))), inside(d));
        over(at, 0x14181A, 0.7f * inside(fabsf(d + 0.4f * scale) - 0.4f * scale));
    }
}

float look_key(float x, int key, const char* s)
{
    paint(x + 9, KEYS_Y, 10, 10, paint_key, &key);
    if (key == KEY_A || key == KEY_B) {
        const char name[2] = { key == KEY_A ? 'A' : 'B', '\0' };

        draw_text(LOOK_SMALL, x + 9 - 0.5f * text_width(LOOK_SMALL, name), KEYS_Y - 5, name, LOOK_WHITE, true);
    }
    return draw_text(LOOK_LARGE, x + 22, KEYS_Y - 8, s, LOOK_WHITE, true) + 14;
}
