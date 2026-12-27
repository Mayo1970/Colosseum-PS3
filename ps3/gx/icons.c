// The buttons and the pad are drawn from distances to their shapes: no picture of them is stored. See icons.h.
#include "icons.h"

#include <math.h>
#include <stddef.h>

#include "consoles.h"
#include "shapes.h"
#include "texdec.h"

extern const u8 title_bin[];

typedef struct Sheet {
    u32 fmt, width, height, hash;
} Sheet;

enum {
    MENU_003, MENU_013, MENU_014, MENU_023, MENU_029, MENU_031, MENU_033, MENU_036, MENU_037, MENU_038, MENU_043,
    MENU_046, MENU_047, MENU_048, MENU_051, MENU_052, MENU_056, MENU_057, MENU_059, MENU_061, MENU_070, SHEETS
};

// By the names on the disc. The hash is tex_hash of the GX data, not of the decoded texels.
static const Sheet sheets[SHEETS] = {
    [MENU_013] = { TF_RGB5A3, 512, 512, 0x4C59EBE9 }, [MENU_014] = { TF_RGBA8, 371, 240, 0xE533714B },
    [MENU_023] = { TF_RGB5A3, 546, 336, 0xE86C33C1 }, [MENU_029] = { TF_RGBA8, 451, 370, 0xC27977CF },
    [MENU_037] = { TF_RGBA8, 558, 601, 0xAC44BDBF },  [MENU_038] = { TF_RGBA8, 94, 114, 0xC2ECC05E },
    [MENU_043] = { TF_RGB5A3, 640, 176, 0xBC6DD314 }, [MENU_047] = { TF_RGBA8, 650, 314, 0xA0D2E3C8 },
    [MENU_048] = { TF_RGBA8, 520, 190, 0xE929F676 },  [MENU_051] = { TF_RGBA8, 640, 347, 0x66A05055 },
    [MENU_052] = { TF_RGBA8, 230, 100, 0x2D25939F },  [MENU_056] = { TF_RGBA8, 650, 254, 0x67A55E7E },
    [MENU_057] = { TF_RGBA8, 329, 486, 0x92F627A6 },  [MENU_059] = { TF_RGBA8, 616, 62, 0x4F6FF2D2 },
    [MENU_061] = { TF_RGBA8, 111, 215, 0x3461B97F },  [MENU_031] = { TF_RGBA8, 640, 256, 0x1B60DDF2 },
    [MENU_033] = { TF_RGBA8, 276, 574, 0x60E81150 },  [MENU_036] = { TF_RGBA8, 443, 115, 0x935EC5AE },
    [MENU_046] = { TF_RGB5A3, 181, 234, 0x86169F8A }, [MENU_070] = { TF_RGB5A3, 372, 216, 0x3EDC9563 },
    [MENU_003] = { TF_RGB5A3, 256, 239, 0x04F693B4 },
};

// What becomes of the old picture: cleared, covered by the new one, or filled from the pixels at its left and right.
// UMBREON and MUDKIP are for MENU_036, where they stand behind the GameCube and the Game Boy Advance.
enum { CLEAR, COVER, FILL, UMBREON, MUDKIP };

static const struct {
    u8 sheet, icon, under;
    s16 x, y, w, h;
} places[] = {
    { MENU_013, ICON_CROSS, CLEAR, 295, 116, 29, 29 },   { MENU_013, ICON_SQUARE, CLEAR, 328, 117, 27, 27 },
    { MENU_014, ICON_CIRCLE, CLEAR, 110, 131, 33, 42 },  { MENU_014, ICON_SQUARE, CLEAR, 3, 173, 36, 35 },
    { MENU_023, ICON_CROSS, CLEAR, 173, 240, 34, 34 },   { MENU_029, ICON_L2, CLEAR, 384, 3, 67, 44 },
    { MENU_029, ICON_R2, CLEAR, 351, 51, 66, 44 },       { MENU_029, ICON_RSTICK, CLEAR, 351, 98, 53, 53 },
    { MENU_029, ICON_CROSS, COVER, 294, 309, 41, 41 },   { MENU_037, ICON_SQUARE, CLEAR, 264, 428, 30, 30 },
    { MENU_037, ICON_L2, CLEAR, 411, 554, 56, 37 },      { MENU_037, ICON_R2, CLEAR, 472, 553, 56, 37 },
    { MENU_038, ICON_SQUARE, CLEAR, 62, 1, 27, 27 },     { MENU_038, ICON_CROSS, CLEAR, 63, 28, 29, 29 },
    { MENU_043, ICON_SQUARE, CLEAR, 395, 104, 30, 30 },  { MENU_043, ICON_CIRCLE, CLEAR, 429, 101, 30, 34 },
    { MENU_047, ICON_L2, FILL, 69, 137, 38, 25 },        { MENU_047, ICON_R2, FILL, 180, 137, 38, 25 },
    { MENU_047, ICON_TRIANGLE, CLEAR, 587, 196, 32, 27 }, { MENU_047, ICON_CIRCLE, CLEAR, 624, 196, 24, 30 },
    { MENU_048, ICON_R2, CLEAR, 266, 31, 56, 37 },       { MENU_048, ICON_L2, CLEAR, 332, 31, 56, 37 },
    { MENU_048, ICON_TRIANGLE, CLEAR, 265, 79, 34, 29 }, { MENU_048, ICON_CIRCLE, CLEAR, 309, 79, 27, 31 },
    { MENU_048, ICON_RSTICK, CLEAR, 344, 69, 51, 50 },   { MENU_048, ICON_LSTICK, CLEAR, 328, 121, 36, 36 },
    { MENU_048, ICON_CROSS, COVER, 87, 122, 31, 31 },    { MENU_048, ICON_SQUARE, COVER, 208, 122, 31, 31 },
    { MENU_051, ICON_SQUARE, CLEAR, 306, 4, 29, 30 },    { MENU_052, ICON_SQUARE, CLEAR, 120, 71, 27, 27 },
    { MENU_052, ICON_CROSS, CLEAR, 149, 69, 29, 29 },    { MENU_056, ICON_SQUARE, CLEAR, 5, 147, 30, 29 },
    { MENU_056, ICON_CROSS, CLEAR, 4, 176, 30, 30 },     { MENU_057, ICON_CROSS, CLEAR, 129, 456, 29, 29 },
    { MENU_057, ICON_SQUARE, CLEAR, 170, 454, 27, 27 },  { MENU_059, ICON_CROSS, CLEAR, 140, 17, 29, 29 },
    { MENU_061, ICON_R2, CLEAR, 56, 166, 49, 32 },       { MENU_014, ICON_START, CLEAR, 49, 187, 32, 21 },
    { MENU_056, ICON_START, CLEAR, 53, 146, 32, 19 },
    { MENU_047, ICON_UP, CLEAR, 540, 250, 26, 26 },      { MENU_047, ICON_LEFT, CLEAR, 566, 250, 26, 26 },
    { MENU_047, ICON_RIGHT, CLEAR, 592, 250, 26, 26 },   { MENU_047, ICON_DOWN, CLEAR, 618, 250, 26, 26 },
    { MENU_003, ICON_LEFT, CLEAR, 218, 4, 36, 36 },      { MENU_003, ICON_RIGHT, CLEAR, 218, 54, 36, 36 },
    { MENU_003, ICON_UP, CLEAR, 218, 92, 36, 36 },
};

// The new things. NOTHING only removes the old one. WORD is "PSP" in the letters of MENU_070, TITLE that of MENU_051,
// PLAYER "Player 1" to "Player 4" for "Socket1" to "Socket4" (number in left), START_BAR the bar of MENU_048.
enum { NOTHING, PAD, PSP, PS3, WORD, TITLE, PLAYER, START_BAR };
// x, y, w, h: the place of the old thing on the sheet. left, top, width: where the new one goes inside it.
static const struct {
    u8 sheet, thing, under;
    s16 x, y, w, h, left, top, width;
} things[] = {
    { MENU_031, PAD, CLEAR, 0, 0, 122, 89, 4, 10, 114 },
    { MENU_033, PAD, FILL, 24, 508, 61, 50, 1, 7, 58 },
    { MENU_036, PS3, UMBREON, 150, 36, 71, 79, 28, 2, 40 },
    { MENU_036, PAD, COVER, 150, 66, 70, 49, 2, 3, 66 },
    { MENU_036, PSP, MUDKIP, 355, 66, 86, 49, 14, 1, 71 },
    { MENU_046, PAD, CLEAR, 80, 182, 73, 49, 1, 1, 66 },
    { MENU_046, PSP, CLEAR, 3, 187, 71, 43, 1, 5, 66 },
    { MENU_048, START_BAR, COVER, 86, 154, 92, 34 },
    { MENU_051, PAD, CLEAR, 149, 66, 122, 88, 1, 4, 113 },
    { MENU_051, PSP, CLEAR, 2, 90, 130, 77, 1, 9, 121 },
    { MENU_051, PS3, CLEAR, 226, 166, 139, 177, 7, 1, 120 },
    // The PSP and the PS3 are wireless: the plug of the Game Boy Advance, the three cables and the two plugs of the
    // GameCube go.
    { MENU_051, NOTHING, CLEAR, 38, 58, 53, 30 },
    { MENU_051, NOTHING, CLEAR, 279, 109, 69, 53 },
    { MENU_051, NOTHING, CLEAR, 370, 205, 190, 44 },
    { MENU_051, NOTHING, CLEAR, 5, 238, 190, 72 },
    { MENU_051, NOTHING, CLEAR, 498, 3, 12, 26 },
    { MENU_051, NOTHING, CLEAR, 514, 3, 13, 26 },
    // The six sparks along those cables.
    { MENU_051, NOTHING, CLEAR, 278, 51, 84, 55 },
    { MENU_051, NOTHING, CLEAR, 373, 48, 101, 66 },
    { MENU_051, NOTHING, CLEAR, 489, 49, 86, 59 },
    { MENU_051, NOTHING, CLEAR, 6, 171, 204, 63 },
    { MENU_051, NOTHING, CLEAR, 367, 256, 214, 69 },
    { MENU_051, NOTHING, CLEAR, 369, 125, 204, 69 },
    // The old title goes in parts, between columns that show only what is behind it.
    { MENU_051, NOTHING, FILL, 25, 11, 55, 20 },
    { MENU_051, NOTHING, FILL, 81, 11, 38, 20 },
    { MENU_051, NOTHING, FILL, 120, 11, 81, 20 },
    { MENU_051, NOTHING, FILL, 61, 28, 104, 16 },
    { MENU_051, TITLE, COVER, 19, 11, 188, 36 },
    { MENU_056, PAD, CLEAR, 299, 112, 98, 67, 5, 1, 89 },
    { MENU_056, PSP, CLEAR, 182, 112, 108, 66, 5, 8, 98 },
    { MENU_056, PLAYER, CLEAR, 565, 111, 81, 33, 1 },
    { MENU_056, PLAYER, CLEAR, 565, 145, 81, 33, 2 },
    { MENU_056, PLAYER, CLEAR, 565, 179, 81, 33, 3 },
    { MENU_056, PLAYER, CLEAR, 565, 213, 81, 33, 4 },
    { MENU_057, PAD, CLEAR, 8, 432, 73, 49, 1, 1, 66 },
    { MENU_057, PSP, CLEAR, 124, 342, 74, 46, 2, 6, 65 },
    { MENU_070, WORD, CLEAR, 108, 0, 54, 24, 5, 5 },
    { MENU_070, WORD, CLEAR, 201, 80, 51, 24, 9, 4 },
};

#define SYMBOL_CROSS 0x8CB8FFu
#define SYMBOL_SQUARE 0xFF8CD2u
#define SYMBOL_CIRCLE 0xFF6458u
#define SYMBOL_TRIANGLE 0x48E0A8u
#define BODY_TOP 0x50545Eu
#define BODY_BOTTOM 0x1C1E26u
#define RIM 0xA8AEBAu
#define TRIGGER_NAME 0xF0F0F2u
#define ARM_LIT 0xB4C8D8u
#define ARM_BODY 0x14161Cu
#define ARM_RIM 0x7C828Eu
#define ARM_EDGE 0x1B1F2Bu
#define SHADOW_ALPHA 0.45f

// The bars behind A and B in MENU_048, green and red, which get the new buttons' colors.
static const struct {
    u8 sheet;
    s16 x, y, w, h;
    u32 rgb;
} bars[] = { { MENU_048, 84, 121, 122, 34, SYMBOL_CROSS }, { MENU_048, 206, 121, 121, 34, SYMBOL_SQUARE } };

// Letters as lines from point to point, in a box of 1 x 1.5.
static const Point letter_l[] = { { 0, 0 }, { 0, 1.5f }, { 0.95f, 1.5f } };
static const Point letter_r[] = { { 0, 1.5f }, { 0, 0 }, { 0.6f, 0 }, { 0.93f, 0.15f }, { 1, 0.42f }, { 0.93f, 0.68f },
                                  { 0.6f, 0.83f }, { 0, 0.83f }, { 0.55f, 0.83f }, { 1, 1.5f } };
static const Point digit_2[] = { { 0, 0.36f }, { 0.12f, 0.1f }, { 0.48f, 0 }, { 0.85f, 0.1f }, { 0.97f, 0.4f },
                                 { 0.85f, 0.7f }, { 0, 1.5f }, { 1, 1.5f } };
#define COUNT(a) ((int) (sizeof(a) / sizeof((a)[0])))

static float lines(Point p, const Point* at, int n, Point origin, float scale)
{
    float d = 1e9f;
    int i;

    p.x = (p.x - origin.x) / scale;
    p.y = (p.y - origin.y) / scale;
    for (i = 0; i + 1 < n; i++) {
        d = fminf(d, segment(p, at[i], at[i + 1]));
    }
    return d * scale;
}

// The distance to the middle of a face button's lines; r is the button's radius.
static float symbol(int icon, Point p, float r)
{
    static const Point triangle[] = { { 0, -0.62f }, { 0.55f, 0.33f }, { -0.55f, 0.33f }, { 0, -0.62f } };
    static const Point origin = { 0, 0 };
    const float s = 0.42f * r;

    switch (icon) {
    case ICON_CROSS:
        p.x = fabsf(p.x);
        p.y = fabsf(p.y);
        return segment(p, origin, (Point) { s, s });
    case ICON_SQUARE:
        return fabsf(box(p, s, s, 0));
    case ICON_CIRCLE:
        return fabsf(sqrtf(p.x * p.x + p.y * p.y) - 0.52f * r);
    default:
        return lines(p, triangle, COUNT(triangle), origin, r);
    }
}

static void face_button(u32* px, int icon, Point p, float r)
{
    static const u32 colors[] = { SYMBOL_CROSS, SYMBOL_SQUARE, SYMBOL_CIRCLE, SYMBOL_TRIANGLE };
    const float d = sqrtf(p.x * p.x + p.y * p.y) - r;
    const float half = fmaxf(0.8f, 0.095f * r);

    over(px, mix(BODY_TOP, BODY_BOTTOM, unit(0.5f + 0.5f * p.y / r)), inside(d));
    over(px, RIM, inside(fabsf(d + 0.8f) - 0.6f) * unit(0.75f - 0.45f * p.y / r));
    over(px, colors[icon], inside(symbol(icon, p, r) - half));
}

void icons_face(u32* px, int icon, float x, float y, float r)
{
    face_button(px, icon, (Point) { x, y }, r);
}

// The distance to the middle of the lines of "L2" or "R2". h is half the trigger's height.
static float trigger_name(int icon, Point p, float h)
{
    const float size = 0.62f * h;
    const Point left = { -1.2f * size, -0.75f * size }, right = { 0.2f * size, -0.75f * size };
    const float letter = icon == ICON_L2 ? lines(p, letter_l, COUNT(letter_l), left, size)
                                         : lines(p, letter_r, COUNT(letter_r), left, size);

    return fminf(letter, lines(p, digit_2, COUNT(digit_2), right, size));
}

// The black body of L2, R2 and the START bar, h being half its height and d the distance to its edge.
static void black_body(u32* px, Point p, float h, float d)
{
    over(px, mix(BODY_TOP, BODY_BOTTOM, unit(0.5f + 0.5f * p.y / h)), inside(d));
    over(px, RIM, inside(fabsf(d + 0.8f) - 0.6f) * unit(0.75f - 0.45f * p.y / h));
}

static void trigger(u32* px, int icon, Point p, float w, float h)
{
    black_body(px, p, h, box(p, w, h, 0.45f * h));
    over(px, TRIGGER_NAME, inside(trigger_name(icon, p, h) - fmaxf(0.75f, 0.11f * h)));
}

static void stick(u32* px, int icon, Point p, float r)
{
    const float at = sqrtf(p.x * p.x + p.y * p.y), cap = 0.74f * r, size = 0.46f * r;
    const Point origin = { -0.5f * size, -0.75f * size };
    const float ink = icon == ICON_LSTICK ? lines(p, letter_l, COUNT(letter_l), origin, size)
                                          : lines(p, letter_r, COUNT(letter_r), origin, size);

    over(px, BODY_BOTTOM, inside(at - r));
    over(px, RIM, inside(fabsf(at - r + 0.8f) - 0.6f) * 0.6f);
    over(px, mix(0x8A8E98, BODY_TOP, unit(0.5f + 0.5f * p.y / cap)), inside(at - cap));
    over(px, RIM, inside(fabsf(at - cap + 0.6f) - 0.5f) * 0.7f);
    over(px, 0xFFFFFF, inside(ink - fmaxf(0.8f, 0.075f * r)));
}

// The distance to the edge of the START button, a wedge that points to the right; below 0 inside. h is half its height.
#define START_LENGTH 1.35f
static float start(Point p, float h)
{
    const float round = 0.24f * h, x = START_LENGTH * h - round, y = h - round;
    const Point back = { -x, y }, tip = { x, 0 };
    float d;

    p.y = fabsf(p.y);
    d = fminf(segment(p, back, tip), segment(p, (Point) { -x, 0 }, back));
    return (p.x > -x && p.y < y * (x - p.x) / (2 * x) ? -d : d) - round;
}

static void start_button(u32* px, Point p, float h)
{
    const float d = start(p, h);

    over(px, mix(BODY_TOP, BODY_BOTTOM, unit(0.5f + 0.5f * p.y / h)), inside(d));
    over(px, RIM, inside(fabsf(d + 1.0f) - 0.7f));
}

// The distance to the edge of the polygon with these n corners, below 0 inside.
static float polygon(Point p, const Point* at, int n)
{
    float d = 1e9f;
    bool in = false;
    int i, j;

    for (i = 0, j = n - 1; i < n; j = i++) {
        d = fminf(d, segment(p, at[j], at[i]));
        if ((at[i].y > p.y) != (at[j].y > p.y) &&
            p.x < at[i].x + (at[j].x - at[i].x) * (p.y - at[i].y) / (at[j].y - at[i].y)) {
            in = !in;
        }
    }
    return in ? -d : d;
}

void icons_arrows(u32* px, int icon, float x, float y, float r)
{
    // An arm to the right, before its corners become round, in units of which the pad's half width has 29.
    static const Point arm[] = { { 6.8f, 0 }, { 12.8f, 6 }, { 24, 6 }, { 24, -6 }, { 12.8f, -6 } };
    const float k = r / 29;
    const bool flat = fabsf(x) > fabsf(y);
    const Point p = { (flat ? fabsf(x) : fabsf(y)) / k, (flat ? y : x) / k };
    const float d = polygon(p, arm, COUNT(arm)) - 2;
    const int at = flat ? (x > 0 ? ICON_RIGHT : ICON_LEFT) : y > 0 ? ICON_DOWN : ICON_UP;
    const bool lit = icon == at || (icon == ICON_LEFT_RIGHT && flat);

    over(px, ARM_EDGE, inside((d - 2.5f) * k));
    over(px, lit ? ARM_LIT : ARM_BODY, inside(d * k));
    if (!lit) {
        over(px, ARM_RIM, inside((fabsf(d) - 0.9f) * k));
    }
}

static float circle(Point p, float x, float y, float r)
{
    p.x -= x;
    p.y -= y;
    return sqrtf(p.x * p.x + p.y * p.y) - r;
}

static float box_at(Point p, float x, float y, float w, float h, float round)
{
    return box((Point) { p.x - x, p.y - y }, w, h, round);
}

// The PS3 pad, after "PlayStation 3 gamepad.svg" and in its units. x is from the middle; both halves
// have the same outline, but not the same buttons.
#define PAD_WIDTH 242.4f
static const Point pad_grip[] = { { 108.6f, 46.6f }, { 113.5f, 76.7f }, { 117.3f, 103.6f }, { 120.3f, 123 },
                                  { 120.3f, 130.2f }, { 117.7f, 136.8f }, { 113.2f, 142.4f }, { 107.2f, 146.8f },
                                  { 100.2f, 149.6f }, { 92.8f, 150.5f }, { 85.6f, 149.1f }, { 79, 145.1f },
                                  { 73.5f, 138.2f }, { 58.2f, 108.8f }, { 50.8f, 94 } };
static const Point pad_l1[] = { { 50.9f, 29.9f }, { 52.9f, 17.1f }, { 54.2f, 9.4f }, { 55.4f, 7.2f }, { 57.9f, 5.5f },
                                { 61.5f, 4.2f }, { 66.2f, 3.5f }, { 71.8f, 3.2f }, { 77.3f, 3.5f }, { 82, 4.2f },
                                { 85.7f, 5.5f }, { 88.2f, 7.2f }, { 89.4f, 9.4f }, { 90.6f, 17.1f }, { 92.6f, 29.9f } };
static const Point pad_l2[] = { { 55.2f, 10 }, { 57.8f, 5.8f }, { 60.4f, 3.3f }, { 65, 1.5f }, { 71.8f, 0.9f },
                                { 78.5f, 1.5f }, { 83.1f, 3.3f }, { 85.8f, 5.8f }, { 88.3f, 10 } };
// An arm of the directional pad and its arrow, from the middle of the cross.
static const Point pad_arm[] = { { 5.9f, 0 }, { 9.4f, 4.45f }, { 17.5f, 4.45f }, { 17.5f, -4.45f }, { 9.4f, -4.45f } };
static const Point pad_arrow[] = { { 25.1f, 0 }, { 21.5f, 3.8f }, { 21.5f, -3.8f } };
static const Point pad_start[] = { { 25.7f, 59.9f }, { 17.2f, 63.2f }, { 15.6f, 61.7f }, { 15.6f, 58.1f },
                                   { 17.2f, 56.6f } };

// The distance to a part with many corners, which takes long: 1e6 where neither the part nor its shadow can be.
static float pad_grips(Point p)
{
    return p.x < 42 || p.y < 38 ? 1e6f : polygon(p, pad_grip, COUNT(pad_grip));
}

static float pad_shoulder(Point p, const Point* at, int n)
{
    return p.x < 42 || p.x > 101 || p.y > 38 ? 1e6f : polygon(p, at, n);
}

// A line one unit wide at distance 0, which can be thinner than a pixel. k is the pixels of a unit.
static void pad_line(u32* px, u32 rgb, float d, float k)
{
    over(px, rgb, inside((d - 0.5f) * k) - inside((d + 0.5f) * k));
}

static void pad_part(u32* px, u32 rgb, float alpha, u32 edge, float d, float k)
{
    over(px, rgb, alpha * inside(d * k));
    pad_line(px, edge, d, k);
}

static float pad_outline(Point p)
{
    p.x = fabsf(p.x);
    return fminf(fminf(pad_grips(p), pad_shoulder(p, pad_l1, COUNT(pad_l1))),
                 fminf(fminf(circle(p, 71.7f, 56, 37.9f), circle(p, 35.2f, 92.9f, 24)),
                       box_at(p, 0, 63.5f, 63.7f, 39.3f, 2.8f)));
}

static void pad_buttons(u32* px, Point p, bool right, float k)
{
    static const Point triangle[] = { { 0, -23.4f }, { 5.2f, -14.4f }, { -5.2f, -14.4f }, { 0, -23.4f } };
    const Point q = { p.x - 71.75f, p.y - 55.8f }, a = { fabsf(q.x), fabsf(q.y) };
    const Point arm = { fmaxf(a.x, a.y), fminf(a.x, a.y) };

    over(px, 0x262626, inside(fminf(box(q, 10.6f, 28, 2.8f), box(q, 28, 10.6f, 2.8f)) * k));
    if (!right) {
        over(px, 0x3F3F3F, inside(polygon(arm, pad_arrow, COUNT(pad_arrow)) * k));
        pad_part(px, 0x5A5A5A, 1, 0x454545, polygon(arm, pad_arm, COUNT(pad_arm)) - 1.2f, k);
        return;
    }
    pad_part(px, 0x5A5A5A, 1, 0x454545, circle(arm, 17.7f, 0, 8.2f), k);
    pad_line(px, 0x00FF83, lines(q, triangle, COUNT(triangle), (Point) { 0, 0 }, 1), k);
    pad_line(px, 0xFF01DB, box_at(q, -17.7f, 0, 4.7f, 4.7f, 0), k);
    pad_line(px, 0xFF0000, circle(q, 17.7f, 0, 5.6f), k);
    pad_line(px, 0x8243FB, segment((Point) { a.x, fabsf(q.y - 17.7f) }, (Point) { 0, 0 }, (Point) { 4.2f, 4.2f }), k);
}

static void pad_texel(u32* px, Point p, float k)
{
    const bool right = p.x > 0;
    const float x = p.x;
    int i;

    p.x = fabsf(x);
    pad_part(px, 0x3F3F3F, 1, 0, box_at(p, 0, 63.5f, 63.7f, 39.3f, 2.8f), k);
    over(px, 0x262626, inside(box_at(p, 0, 64.7f, 57.3f, 34.2f, 2.7f) * k));
    for (i = 0; i < 4; i++) {
        over(px, i == 3 ? 0xFF0000 : 0x1A1A1A, inside(box_at((Point) { x, p.y }, -37 + 5.9f * i, 26, 1, 1.3f, 0) * k));
    }
    pad_part(px, 0x262626, 1, 0, pad_grips(p), k);
    pad_part(px, 0x7A7A7A, 1, 0, pad_shoulder(p, pad_l2, COUNT(pad_l2)), k);
    pad_part(px, 0x262626, 1, 0, pad_shoulder(p, pad_l1, COUNT(pad_l1)), k);
    if (p.y < 20) {
        const Point at = { x, p.y };

        pad_line(px, 0, right ? lines(at, letter_r, COUNT(letter_r), (Point) { 69.4f, 8.2f }, 4.5f)
                              : lines(at, letter_l, COUNT(letter_l), (Point) { -73.5f, 8.2f }, 4.5f), k);
    }
    pad_part(px, 0x333333, 1, 0, circle(p, 71.7f, 56, 37.9f), k);
    pad_part(px, 0x333333, 1, 0, circle(p, 35.2f, 92.9f, 24), k);
    pad_part(px, 0, 0.52f, 0, circle(p, 35.2f, 92.9f, 18.6f), k);
    pad_part(px, 0x4D4D4D, 0.52f, 0, circle(p, 35.2f, 92.9f, 16.2f), k);
    if (circle(p, 71.75f, 55.8f, 34) < 0) {
        pad_buttons(px, p, right, k);
    }
    // SELECT and START: their names are too small to read, so each name is a faint bar.
    pad_part(px, 0x595959, 1, 0, right ? polygon(p, pad_start, COUNT(pad_start))
                                       : box_at(p, 22.2f, 59.9f, 5.8f, 3.3f, 1.6f), k);
    over(px, 0xE6E6E6, 0.25f * inside(box_at(p, right ? 19.8f : 21.6f, 52.4f, right ? 6.9f : 8.4f, 1.7f, 0) * k));
    pad_part(px, 0x595959, 1, 0, circle((Point) { x, p.y }, 1, 77.6f, 7.9f), k);
}

static void pad_draw(u32* px, u32 pitch, int w, int h, Point at, float width, bool shadow)
{
    const float k = width / PAD_WIDTH;
    int x, y;

    for (y = 0; y < h; y++, px += pitch / 4) {
        for (x = 0; x < w; x++) {
            const Point p = { ((float) x + 0.5f - at.x) / k - 0.5f * PAD_WIDTH, ((float) y + 0.5f - at.y) / k };

            if (shadow) {
                over(&px[x], 0, 0.6f * unit(0.5f - 0.3f * k * pad_outline((Point) { p.x - 1 / k, p.y - 2 / k })));
            }
            pad_texel(&px[x], p, k);
        }
    }
}

// Clears the GameCube and its pad from MENU_036. Umbreon's back, at the left of each row, stays.
static void clear_umbreon(u32* at, int row, int w, int h)
{
    int x, y;

    for (y = 0; y < h; y++, at += row) {
        for (x = y < 30 ? 24 : y < 40 ? 7 : y == 40 ? 6 : y < 44 ? 4 : y < 55 ? 3 : y < 57 ? 2 : 0; x < w; x++) {
            at[x] = 0;
        }
    }
}

// Clears the Game Boy Advance from MENU_036. A column of Mudkip's belly is repeated to the right, where the PSP's round
// corner shows it.
static void clear_mudkip(u32* at, int row, int w, int h)
{
    const int belly = 12, belly_top = 10, bottom = 26, right = 58;
    int x, y;

    for (y = 0; y < h; y++, at += row) {
        for (x = 0; x < w; x++) {
            if (y >= bottom || x >= right) {
                at[x] = 0;
            } else if (y >= belly_top && x > belly) {
                at[x] = at[belly] >> 24 > 250 ? at[belly] : 0;
            }
        }
    }
}

// The radius of a round button; the last lines of its place are the shadow's.
static float radius(int w, int h)
{
    return 0.5f * (float) (w < h ? w : h) - 1.5f;
}

static void icon_draw(u32* px, u32 pitch, int icon, int w, int h, float r)
{
    const float cx = 0.5f * (float) w, cy = 0.5f * (float) h - 0.5f;
    const float th = 0.5f * (float) h - 2.0f, tw = fminf(0.5f * (float) w - 1.0f, 1.55f * th);
    const float sh = fminf(0.5f * (float) h - 1.5f, (0.5f * (float) w - 0.5f) / START_LENGTH);
    const bool wide = icon == ICON_L2 || icon == ICON_R2;
    int x, y;

    for (y = 0; y < h; y++, px += pitch / 4) {
        for (x = 0; x < w; x++) {
            const Point p = { (float) x + 0.5f - cx, (float) y + 0.5f - cy }, s = { p.x, p.y - 1.2f };

            if (icon >= ICON_UP) {
                icons_arrows(&px[x], icon, p.x, (float) y + 0.5f - 0.5f * (float) h, 0.5f * (float) w);
                continue;
            }
            over(&px[x], 0, SHADOW_ALPHA * unit(0.5f - 0.6f * (wide ? box(s, tw, th, 0.45f * th)
                                                               : icon == ICON_START ? start(s, sh)
                                                                    : sqrtf(s.x * s.x + s.y * s.y) - r)));
            if (icon == ICON_START) {
                start_button(&px[x], p, sh);
            } else if (wide) {
                trigger(&px[x], icon, p, tw, th);
            } else if (icon == ICON_LSTICK || icon == ICON_RSTICK) {
                stick(&px[x], icon, p, r);
            } else {
                face_button(&px[x], icon, p, r);
            }
        }
    }
}

// Gives w x h texels the hue of rgb. Each keeps the values of its strongest and its weakest channel, so greys stay.
static void bar_color(u32* px, u32 pitch, int w, int h, u32 rgb)
{
    int x, y, s;

    for (y = 0; y < h; y++, px += pitch / 4) {
        for (x = 0; x < w; x++) {
            const int r = px[x] >> 16 & 0xFF, g = px[x] >> 8 & 0xFF, b = px[x] & 0xFF;
            const int high = r > g ? (r > b ? r : b) : g > b ? g : b, low = r < g ? (r < b ? r : b) : g < b ? g : b;
            const int weak = 0x8C; // the weakest channel of both colors in bars; the strongest is 0xFF
            u32 out = px[x] & 0xFF000000u;

            for (s = 0; s < 24; s += 8) {
                out |= (u32) (low + (high - low) * ((int) (rgb >> s & 0xFF) - weak) / (0xFF - weak)) << s;
            }
            px[x] = out;
        }
    }
}

// How much of a texel of MENU_070 is a letter's dark blue, not its white edge or the shadow.
static float letter_fill(u32 c)
{
    const int r = c >> 16 & 0xFF, b = c & 0xFF;

    return c >> 24 == 0xFF && b > r ? unit((230.0f - (float) r) / 222.0f) : 0;
}

// "PSP" from the P of "POKeMON" and the S of "COLOSSEUM" in the sheet's first line. Their white edge and shadow are drawn
// anew.
static void word_draw(u32* px, const u32* sheet, u32 pitch, int w, int h, int left, int top)
{
    enum { LETTER = 13, HIGH = 16, FAR = 6, P_X = 6, S_X = 237, LINE_Y = 5 };
    static const int from[] = { P_X, S_X, P_X };
    float fill[HIGH + 2][3 * LETTER];
    int x, y, u, v;

    for (y = 0; y < HIGH + 1; y++) {
        for (x = 0; x < 3 * LETTER; x++) {
            // The S lies one line lower there than the P.
            const int line = LINE_Y + y + (x / LETTER == 1);

            fill[y][x] = x % LETTER == LETTER - 1 || (x / LETTER != 1 && line > 20)
                             ? 0 : letter_fill(sheet[(u32) line * (pitch / 4) + from[x / LETTER] + x % LETTER]);
        }
    }
    for (y = 0; y < h; y++, px += pitch / 4) {
        for (x = 0; x < w; x++) {
            const int at_x = x - left, at_y = y - top;
            float d = FAR;

            for (v = at_y - FAR < 0 ? 0 : at_y - FAR; v <= at_y + FAR && v <= HIGH; v++) {
                for (u = at_x - FAR < 0 ? 0 : at_x - FAR; u <= at_x + FAR && u < 3 * LETTER; u++) {
                    if (fill[v][u] > 0) {
                        d = fminf(d, sqrtf((float) ((u - at_x) * (u - at_x) + (v - at_y) * (v - at_y))) + 1 - fill[v][u]);
                    }
                }
            }
            over(&px[x], 0, 0.62f * unit((5.6f - d) / 1.6f));
            over(&px[x], 0xE6E6E6, unit(3.1f - d));
            if (at_x >= 0 && at_x < 3 * LETTER && at_y >= 0 && at_y <= HIGH) {
                over(&px[x], 0x08004A, fill[at_y][at_x]);
            }
        }
    }
}

// "PlayStation Portable connection", white on a dark shadow. title.bin has the opacity of
// the white, a byte a texel in rows of w.
static void title_draw(u32* px, u32 pitch, int w, int h)
{
    int x, y, u, v;

    for (y = 0; y < h; y++, px += pitch / 4) {
        for (x = 0; x < w; x++) {
            float shadow = 0;

            for (v = y > 1 ? y - 2 : 0; v <= y; v++) {
                for (u = x > 1 ? x - 2 : 0; u <= x; u++) {
                    shadow += (float) title_bin[v * w + u] * (v == y - 1 && u == x - 1 ? 0.4f : 0.22f) / 255;
                }
            }
            over(&px[x], 0x07070A, 0.9f * unit(shadow));
            over(&px[x], 0xFFFFFF, (float) title_bin[y * w + x] / 255);
        }
    }
}

// The letters of "Player 1" to "Player 4", each from the left end of its base line, y down. With r 0 a stroke is a line
// from x, y to a, b, else an arc around x, y from the angle a to b, in degrees and clockwise from the right.
typedef struct Stroke {
    char letter;
    float x, y, r, a, b;
} Stroke;
static const Stroke strokes[] = {
    { 'P', 0, 0, 0, 0, -10.9f },          { 'P', 0, -10.9f, 0, 3.6f, -10.9f }, { 'P', 3.6f, -7.8f, 3.1f, -90, 90 },
    { 'P', 0, -4.7f, 0, 3.6f, -4.7f },    { 'l', 0, 0, 0, 0, -10.9f },         { 'a', 3.5f, -5.3f, 3.1f, 205, 360 },
    { 'a', 6.6f, -5.3f, 0, 6.6f, 0 },     { 'a', 2.5f, -4.9f, 0, 6.6f, -4.9f }, { 'a', 2.5f, -2.4f, 2.5f, 90, 270 },
    { 'a', 2.5f, 0.1f, 0, 3.6f, 0.1f },   { 'a', 3.6f, 0.1f, 0, 6.6f, -1.9f }, { 'y', 0, -8.2f, 0, 3.8f, -0.4f },
    { 'y', 7.6f, -8.2f, 0, 2.4f, 3.2f },  { 'e', 4.2f, -4.2f, 4.2f, 40, 360 }, { 'e', 0.2f, -4.4f, 0, 8.4f, -4.4f },
    { 'r', 0, 0, 0, 0, -8.2f },           { 'r', 3.8f, -4.4f, 3.8f, 180, 280 }, { '1', 3, 0, 0, 3, -10.9f },
    { '1', 3, -10.9f, 0, 0.2f, -9.2f },   { '2', 3.8f, -7.3f, 3.6f, 190, 390 }, { '2', 6.9f, -5.5f, 0, 0.1f, 0 },
    { '2', 0.1f, 0, 0, 7.6f, 0 },         { '3', 3.6f, -8.3f, 2.7f, 200, 450 }, { '3', 3.6f, -2.8f, 2.9f, -90, 155 },
    { '4', 5.6f, 0, 0, 5.6f, -10.9f },    { '4', 5.6f, -10.9f, 0, 0, -3.2f },  { '4', 0, -3.2f, 0, 8, -3.2f },
};

static float stroke(Point p, const Stroke* s)
{
    float angle;

    if (s->r == 0) {
        return segment(p, (Point) { s->x, s->y }, (Point) { s->a, s->b });
    }
    p.x -= s->x;
    p.y -= s->y;
    for (angle = atan2f(p.y, p.x) * 57.29578f; angle < s->a; angle += 360) {
    }
    if (angle <= s->b) {
        return fabsf(sqrtf(p.x * p.x + p.y * p.y) - s->r);
    }
    return fminf(circle(p, s->r * cosf(s->a / 57.29578f), s->r * sinf(s->a / 57.29578f), 0),
                 circle(p, s->r * cosf(s->b / 57.29578f), s->r * sinf(s->b / 57.29578f), 0));
}

// White with a black edge and a soft shadow, as the old text.
static void player_draw(u32* px, u32 pitch, int w, int h, int number)
{
    static const float at[] = { 7.2f, 17.8f, 21.3f, 30.7f, 40.9f, 53.2f, 65.2f };
    const char text[] = { 'P', 'l', 'a', 'y', 'e', 'r', (char) ('0' + number) };
    const float base = 18, far = 9;
    int x, y, i, k;

    for (y = 0; y < h; y++, px += pitch / 4) {
        for (x = 0; x < w; x++) {
            float d = far, shadow = far;

            for (i = 0; i < COUNT(text); i++) {
                const Point p = { (float) x + 0.5f - at[i], (float) y + 0.5f - base };

                for (k = 0; k < COUNT(strokes) && p.x > -far && p.x < 8 + far; k++) {
                    if (strokes[k].letter == text[i]) {
                        d = fminf(d, stroke(p, &strokes[k]));
                        shadow = fminf(shadow, stroke((Point) { p.x, p.y - 3.5f }, &strokes[k]));
                    }
                }
            }
            over(&px[x], 0, 0.28f * unit((6.1f - shadow) / 3.1f));
            over(&px[x], 0, unit((5.2f - d) / 1.6f));
            over(&px[x], 0xFFFFFF, inside(d - 1.17f));
        }
    }
}

// The bar's own grey, which is a little blue. The letters START and their dark edge are not.
static bool bar_grey(u32 c)
{
    const int r = c >> 16 & 0xFF, g = c >> 8 & 0xFF, b = c & 0xFF;

    return r + g + b > 3 * 95 && b - r > 5;
}

// The START bar in black, with its own white letters and a white wedge.
static void start_bar(u32* px, u32 pitch, int w, int h)
{
    enum { LEFT = 22, TOP = 9, WIDE = 60, HIGH = 19 }; // the place of the letters
    const int row = (int) (pitch / 4);
    const float cx = 45.75f, cy = 16.75f, half = 42.75f, r = 13.75f;
    float letters[HIGH][WIDE];
    int x, y, i;

    for (y = 0; y < HIGH; y++) {
        for (x = 0; x < WIDE; x++) {
            const u32* at = &px[(y + TOP) * row + x + LEFT];
            const float light = (float) ((*at >> 16 & 0xFF) + (*at >> 8 & 0xFF) + (*at & 0xFF)) / 3;

            letters[y][x] = unit((light - 62) / 175);
            for (i = 0; i < 9; i++) {
                if (bar_grey(at[(i / 3 - 1) * row + i % 3 - 1])) {
                    letters[y][x] = 0;
                }
            }
        }
    }
    for (y = 0; y < h; y++, px += row) {
        for (x = 0; x < w; x++) {
            const Point p = { (float) x + 0.5f - cx, (float) y + 0.5f - cy };
            const Point wedge = { (float) x + 0.5f - 15.3f, (float) y + 0.5f - 18 };

            black_body(&px[x], p, r, box(p, half, r, r));
            if (x >= LEFT && x < LEFT + WIDE && y >= TOP && y < TOP + HIGH) {
                over(&px[x], 0xFFFFFF, letters[y - TOP][x - LEFT]);
            }
            over(&px[x], TRIGGER_NAME, inside(start(wedge, 5.55f)));
        }
    }
}

int icons_sheet(u32 fmt, u32 width, u32 height)
{
    int i;

    for (i = 0; i < SHEETS; i++) {
        if (sheets[i].width == width && sheets[i].height == height && sheets[i].fmt == fmt) {
            return i;
        }
    }
    return -1;
}

bool icons_match(int sheet, u32 hash)
{
    return sheets[sheet].hash == hash;
}

static void clear_under(u32* at, u32 pitch, int under, int w, int h)
{
    int x, y;

    if (under == UMBREON) {
        clear_umbreon(at, (int) (pitch / 4), w, h);
        return;
    }
    if (under == MUDKIP) {
        clear_mudkip(at, (int) (pitch / 4), w, h);
        return;
    }
    for (y = 0; y < h && under != COVER; y++) {
        u32* row = at + (u32) y * (pitch / 4);

        for (x = 0; x < w; x++) {
            row[x] = under == CLEAR ? 0 : 0xFF000000u | mix(row[-1] & 0xFFFFFF, row[w] & 0xFFFFFF,
                                                            (float) (x + 1) / (float) (w + 1));
        }
    }
}

static bool one_size(int place)
{
    return places[place].icon <= ICON_TRIANGLE && places[place].under != COVER;
}

void icons_paint(int sheet, u32* px, u32 pitch)
{
    float face = 1e6f;
    int i;

    // The face buttons of a sheet have one size, that of the smallest place. One that covers the old button (COVER) has
    // the size of its own place.
    for (i = 0; i < COUNT(places); i++) {
        if (places[i].sheet == sheet && one_size(i)) {
            face = fminf(face, radius(places[i].w, places[i].h));
        }
    }
    for (i = 0; i < COUNT(bars); i++) {
        if (bars[i].sheet == sheet) {
            bar_color(px + (u32) bars[i].y * (pitch / 4) + bars[i].x, pitch, bars[i].w, bars[i].h, bars[i].rgb);
        }
    }
    for (i = 0; i < COUNT(places); i++) {
        u32* at = px + (u32) places[i].y * (pitch / 4) + places[i].x;

        if (places[i].sheet == sheet) {
            clear_under(at, pitch, places[i].under, places[i].w, places[i].h);
            icon_draw(at, pitch, places[i].icon, places[i].w, places[i].h,
                      one_size(i) ? face : radius(places[i].w, places[i].h));
        }
    }
    for (i = 0; i < COUNT(things); i++) {
        const int w = things[i].w, h = things[i].h, left = things[i].left, top = things[i].top, width = things[i].width;
        u32* at = px + (u32) things[i].y * (pitch / 4) + things[i].x;

        if (things[i].sheet != sheet) {
            continue;
        }
        clear_under(at, pitch, things[i].under, w, h);
        if (things[i].thing == PAD) {
            // Inside the options the old pad has no shadow either.
            pad_draw(at, pitch, w, h, (Point) { (float) left, (float) top }, (float) width, sheet != MENU_031);
        } else if (things[i].thing == WORD) {
            word_draw(at, px, pitch, w, h, left, top);
        } else if (things[i].thing == TITLE) {
            title_draw(at, pitch, w, h);
        } else if (things[i].thing == START_BAR) {
            start_bar(at, pitch, w, h);
        } else if (things[i].thing == PLAYER) {
            player_draw(at, pitch, w, h, left);
        } else if (things[i].thing != NOTHING) {
            console_draw(at, pitch, w, h, things[i].thing == PSP ? CONSOLE_PSP : CONSOLE_PS3, left, top, width);
        }
    }
}

void icons_glyph(u8* out, int icon, int width, int height)
{
    const float w = 0.5f * (float) width, h = 0.5f * (float) height, r = h - 0.5f;
    int x, y;

    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            const Point p = { (float) x + 0.5f - w, (float) y + 0.5f - h };
            const bool wide = icon == ICON_L2 || icon == ICON_R2;
            const float edge = wide ? box(p, w - 0.5f, r, 0.45f * r) : sqrtf(p.x * p.x + p.y * p.y) - r;
            const float middle = wide ? trigger_name(icon, p, r) : symbol(icon, p, r);
            const u8 v = (u8) (fmaxf(inside(fabsf(edge + 0.6f) - 0.6f), inside(middle - 0.9f)) * 15.0f + 0.5f);
            u8* b = &out[y * (width / 2) + x / 2];

            *b = (x & 1) ? (u8) (*b | v) : (u8) (v << 4);
        }
    }
}
