// 16:9 and the flat pictures' size. The game draws for 640x480 at 4:3; its projections and scissors pass here on their
// way to GX (--wrap in the Makefile), in the order GX runs them.
#include <math.h>
#include <stdbool.h>
#include <string.h>

#include <dolphin/gx.h>
#include <dolphin/os.h>

#include "../gx/backend.h"
#include "../gx/gp.h"
#include "../os/options.h"

// At 1080 lines one of the game's is 2.25 pixels: 2 of them make its dots all the same size.
#define HUD_2X (2.0f / 2.25f)

void __real_GXSetViewport(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz);
void __real_GXSetViewportJitter(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz, u32 field);
void __real_GXSetScissor(u32 left, u32 top, u32 wd, u32 ht);
void __real_GXSetProjection(f32 mtx[4][4], GXProjectionType type);
void __real_GXCopyDisp(void* dest, GXBool clear);
s32 __real_THPPlayerDrawCurrentFrame(void* rmode, u32 x, u32 y, u32 w, u32 h);
void __real_HSD_ShadowStartRender(void* shadow);
s32 __real_gfxWorldToScreen(f32* point, f32* screen);
s32 __real_gfxProjectPoint(f32* points, f32* screen, u32 count);
void spriteSetEnv(void);
void __real_winSpriteDraw(u8* window, u8* sprite);
void gfxSetPerspective(f32 fov, f32 aspect, f32 near, f32 far);

// The options in effect, for whole pictures.
static f32 squeeze = 1.0f, hud = 1.0f;
static bool wide, sharp;

// Floors whose 3D is a backdrop, 677 wide in the sprites' 640. The top menu's and the battle menus' is brought nearer.
// The VS screen's has bands behind the menu's text at the top and the bottom: it is only made wider.
#define FLOOR_BATTLE_MENU 0x395
#define FLOOR_VS 0x397
#define FLOOR_TOP_MENU 0x3A1
extern u32 lbl_8047ACC8;
u32 std092_getCurrentRoomID(void);
static f32 backdrop_x, backdrop_y; // 0: no backdrop

// What the game set last, and what GX got for it.
static f32 proj[4][4];
static GXProjectionType proj_type = GX_ORTHOGRAPHIC;
static bool full_view;
// The shadows' texture can be 640x480 (floor.c), as the screen. The environment map is, and a normal's place in it
// does not depend on the screen's shape.
static bool in_shadow, in_envmap;
static u32 box[4] = { 0, 0, 640, 480 }, sent_box[4];
static f32 sent_x = 1.0f, sent_y = 1.0f;
static bool sent_sharp;

// PLAIN keeps its shape: pictures over the whole screen, and renders to a texture. FLAT is the sprites' camera, which
// has a negative aspect.
enum { PLAIN, SCENE, FLAT };

static int kind(void)
{
    if (proj_type != GX_PERSPECTIVE || !full_view || in_shadow || in_envmap) {
        return PLAIN;
    }
    return proj[0][0] < 0.0f ? FLAT : SCENE;
}

// What the game keeps outside its 640x480 must stay out of sight. ps3_sprite_env_full's camera, which has the screen's
// shape, does show there.
static bool cut(void)
{
    return kind() == FLAT && proj[0][0] > -0.9f * proj[1][1];
}

static void factors(f32* x, f32* y)
{
    int k = kind();

    *y = k == FLAT ? hud : 1.0f;
    *x = k == PLAIN ? 1.0f : squeeze * *y;
    if (k == SCENE && backdrop_x != 0.0f) {
        *x = backdrop_x;
        *y = backdrop_y;
    }
}

static void send_projection(void)
{
    f32 m[4][4], x, y;
    int i;

    factors(&x, &y);
    memcpy(m, proj, sizeof(m));
    for (i = 0; i < 4; i++) {
        m[0][i] *= x;
        m[1][i] *= y;
    }
    sent_x = x;
    sent_y = y;
    __real_GXSetProjection(m, proj_type);
}

// An edge at the screen's stays there, unless inside: then it moves with the picture, inwards to a whole number. The
// others move outwards.
static u32 edge(u32 at, u32 size, f32 factor, bool far, bool inside)
{
    bool outer = at == 0 || at >= size;
    f32 v;

    if (factor == 1.0f || (outer && !inside)) {
        return at;
    }
    at = at > size ? size : at;
    v = (f32) (size / 2) + ((f32) at - (f32) (size / 2)) * factor;
    v = v < 0.0f ? 0.0f : v > (f32) size ? (f32) size : v;
    return (u32) (far != outer ? ceilf(v - 0.01f) : floorf(v + 0.01f));
}

static void send_scissor(bool always)
{
    const bool inside = cut();
    f32 x, y;
    u32 b[4];

    factors(&x, &y);
    b[0] = edge(box[0], 640, x, false, inside);
    b[1] = edge(box[1], 480, y, false, inside);
    b[2] = edge(box[0] + box[2], 640, x, true, inside) - b[0];
    b[3] = edge(box[1] + box[3], 480, y, true, inside) - b[1];
    if (always || memcmp(b, sent_box, sizeof(b)) != 0) {
        memcpy(sent_box, b, sizeof(b));
        __real_GXSetScissor(b[0], b[1], b[2], b[3]);
    }
}

// The end of a picture's 3D for MLAA: the last change from the scene's camera to the sprites', by the count of the
// picture before. Another count leaves this picture as it is.
static u32 ends, expected;
static bool scene_open;

static void view_changed(void)
{
    f32 x, y;

    factors(&x, &y);
    if (x != sent_x || y != sent_y) {
        send_projection();
    }
    send_scissor(false);
}

void __wrap_GXSetViewport(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz)
{
    __real_GXSetViewport(left, top, wd, ht, nearz, farz);
    full_view = left <= 1.0f && left + wd >= 639.0f;
    view_changed();
}

void __wrap_GXSetViewportJitter(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz, u32 field)
{
    __real_GXSetViewportJitter(left, top, wd, ht, nearz, farz, field);
    full_view = left <= 1.0f && left + wd >= 639.0f;
    view_changed();
}

void __wrap_GXSetScissor(u32 left, u32 top, u32 wd, u32 ht)
{
    box[0] = left;
    box[1] = top;
    box[2] = wd;
    box[3] = ht;
    send_scissor(true);
}

void __wrap_GXSetProjection(f32 mtx[4][4], GXProjectionType type)
{
    bool now;
    int k;

    memcpy(proj, mtx, sizeof(proj));
    proj_type = type;
    k = kind();
    if (k == SCENE) {
        scene_open = true;
    } else if (k == FLAT && scene_open) {
        scene_open = false;
        if (++ends == expected) {
            gp_post_screen(GP_SCREEN_SCENE_END, 0);
        }
    }
    now = sharp && k == FLAT;
    if (now != sent_sharp) {
        sent_sharp = now;
        gp_post_screen(GP_SCREEN_SHARP, now);
    }
    send_projection();
    send_scissor(false);
}

void __wrap_GXCopyDisp(void* dest, GXBool clear)
{
    u32 room = lbl_8047ACC8 != 0 ? std092_getCurrentRoomID() : 0;
    bool now = ps3_option(OPT_WIDE) != 0;
    int size = now && ps3_option(OPT_RESOLUTION) == GX_RSX_1920X1080 ? ps3_option(OPT_HUD) : 0;

    // No flat part at all: the 3D ends with the picture.
    if (scene_open && ends == 0 && expected == 0) {
        gp_post_screen(GP_SCREEN_SCENE_END, 0);
    }
    expected = ends;
    ends = 0;
    scene_open = false;
    __real_GXCopyDisp(dest, clear);
    if (now != wide) {
        wide = now;
        gp_post_screen(GP_SCREEN_WIDE, now);
    }
    squeeze = wide ? 0.75f : 1.0f;
    backdrop_x = backdrop_y = 0.0f;
    if (wide && (room == FLOOR_BATTLE_MENU || room == FLOOR_TOP_MENU)) {
        backdrop_x = 1.0f;
        backdrop_y = 1.0f / squeeze;
    } else if (wide && room == FLOOR_VS) {
        backdrop_x = 0.95f;
        backdrop_y = 1.0f;
    }
    hud = size != 0 ? HUD_2X : 1.0f;
    sharp = size == 2;
}

void __wrap_HSD_ShadowStartRender(void* shadow)
{
    in_shadow = true;
    __real_HSD_ShadowStartRender(shadow);
    in_shadow = false;
}

// Around the pass that draws the environment map.
void ps3_screen_envmap(bool begin)
{
    in_envmap = begin;
    view_changed();
}

// The movies are 4:3 pictures.
s32 __wrap_THPPlayerDrawCurrentFrame(void* rmode, u32 x, u32 y, u32 w, u32 h)
{
    if (wide) {
        x = 320 + ((s32) x - 320) * 3 / 4;
        w = w * 3 / 4;
    }
    return __real_THPPlayerDrawCurrentFrame(rmode, x, y, w, h);
}

static void to_screen(f32* at)
{
    bool behind = backdrop_x != 0.0f;

    at[0] = 320.0f + (at[0] - 320.0f) * (behind ? backdrop_x : squeeze);
    at[1] = 240.0f + (at[1] - 240.0f) * (behind ? backdrop_y : 1.0f);
}

// The culling of models, the lens flare and the distortion effect ask where a point is on the screen.
s32 __wrap_gfxWorldToScreen(f32* point, f32* screen)
{
    s32 r = __real_gfxWorldToScreen(point, screen);

    if (r == 2) {
        to_screen(screen);
    }
    return r;
}

s32 __wrap_gfxProjectPoint(f32* points, f32* screen, u32 count)
{
    s32 r = __real_gfxProjectPoint(points, screen, count);
    u32 i;

    for (i = 0; r == 2 && i < count; i++) {
        to_screen(&screen[3 * i]);
    }
    return r;
}

// How far a picture of size out of crop texels has to stay inside them, or the filter takes in the texels next to it:
// a thin line where the parts of a panel meet. Other sizes have a whole texel in the game's code.
f32 ps3_texel_inset(s32 crop, s32 size)
{
    return (crop == size || crop == -size) && !sharp && ps3_option(OPT_RESOLUTION) != 0 ? 0.5f : 0.0f;
}

f32 ps3_screen_squeeze(void)
{
    return squeeze;
}

// spriteSetEnv with the full width for the sprites' 640. In y a line is hud / lines of the screen's.
static void wide_env(f32 lines)
{
    const f32 half = tanf(15.0f * 3.14159265f / 180.0f) * lines;

    spriteSetEnv();
    gfxSetPerspective(2.0f * atanf(half) * 180.0f / 3.14159265f, -(640.0f / 480.0f) * squeeze * hud / lines, 0.1f,
                      30000.0f);
}

// spriteSetEnv for a picture that fills the screen: a camera that the factors turn back into the game's.
void ps3_sprite_env_full(void)
{
    wide_env(hud);
}

// Of WinSpriteDrawNode in win_sprite.c: the draw flags and the box with its part of the texture.
enum { SPRITE_DRAW = 5, DRAW_TEXTURE = 1, DRAW_CALLBACK = 8, SPRITE_ID = 6, SPRITE_CALLBACK = 0x48, SPRITE_BOX = 0x50 };
enum { BOX_X, BOX_Y, BOX_W, BOX_H, BOX_CROP_X = 6, BOX_CROP_W = 8, BOX_COUNT = 10 };

// Draws a sprite's picture at x and w of the full width, without its callback.
static void draw_wide(u8* window, u8* sprite, s32 x, s32 y, s32 w, s32 crop_x, s32 crop_w)
{
    s16* b = (s16*) (sprite + SPRITE_BOX);
    s16 box_was[BOX_COUNT];
    u8 draw_was = sprite[SPRITE_DRAW];

    memcpy(box_was, b, sizeof(box_was));
    b[BOX_X] = (s16) (x - *(const s16*) (window + 0x84));
    b[BOX_Y] = (s16) y;
    b[BOX_W] = (s16) w;
    b[BOX_CROP_X] = (s16) crop_x;
    b[BOX_CROP_W] = (s16) crop_w;
    sprite[SPRITE_DRAW] = DRAW_TEXTURE;
    wide_env(1.0f);
    __real_winSpriteDraw(window, sprite);
    sprite[SPRITE_DRAW] = draw_was;
    memcpy(b, box_was, sizeof(box_was));
}

// The title's characters stand at the sides of the screen, on its lowest line.
#define MENU_TITLE 0x13
#define TITLE_FIRST 0xEFB
#define TITLE_LAST 0xF0D

static void title_character(u8* window, u8* sprite)
{
    void (*callback)(u8*, u8*) = *(void (**)(u8*, u8*)) (sprite + SPRITE_CALLBACK);
    const s16* b = (const s16*) (sprite + SPRITE_BOX);
    const f32 f = squeeze * hud;
    s32 x, w;

    _Static_assert(sizeof(callback) == 4, "a pointer of the game's structs");
    // titleMenuDraw: it only moves and shows the sprite.
    if ((sprite[SPRITE_DRAW] & DRAW_CALLBACK) && callback != NULL) {
        callback(window, sprite);
    }
    x = b[BOX_X] + *(const s16*) (window + 0x84);
    w = (s32) ((f32) b[BOX_W] * f + 0.5f);
    x = x + b[BOX_W] / 2 < 320 ? (s32) floorf((f32) x * f) : 640 - (s32) floorf((f32) (640 - x) * f);
    draw_wide(window, sprite, x, b[BOX_Y] + (s32) (240.0f / hud - 240.0f), w, b[BOX_CROP_X], b[BOX_CROP_W]);
}

// The boot's Nintendo logo (bootMain): a picture of the full size that must keep its shape.
#define MENU_LOGO 0x85

// A menu's picture over all of the game's 640x480, its background, fills the wide screen. A bar goes on from
// the 4:3 edges to the screen's with the columns it has there.
void __wrap_winSpriteDraw(u8* window, u8* sprite)
{
    const s16* b = (const s16*) (sprite + SPRITE_BOX);
    const u32 menu = *(const u32*) (window + 4);
    s32 x = b[BOX_X] + *(const s16*) (window + 0x84), y = b[BOX_Y] + *(const s16*) (window + 0x86);
    s32 w = b[BOX_W] < 0 ? -b[BOX_W] : b[BOX_W], h = b[BOX_H] < 0 ? -b[BOX_H] : b[BOX_H];
    bool all = wide && x <= 0 && x + w >= 640 && y <= 0 && y + h >= 480 &&
               !(sprite[SPRITE_DRAW] & DRAW_CALLBACK) && menu != MENU_LOGO;
    s32 id = *(const s16*) (sprite + SPRITE_ID);

    if (wide && menu == MENU_TITLE && id >= TITLE_FIRST && id <= TITLE_LAST) {
        title_character(window, sprite);
        spriteSetEnv();
        return;
    }
    if (all) {
        ps3_sprite_env_full();
    }
    __real_winSpriteDraw(window, sprite);
    if (wide && b[BOX_W] == 640 && b[BOX_CROP_W] == 640 && h <= 200 && (sprite[SPRITE_DRAW] & DRAW_TEXTURE)) {
        s32 side = (s32) ceilf(320.0f - 320.0f * squeeze * hud);

        // The game leaves out a texel at each side of a part that it stretches.
        x = b[BOX_X] + *(const s16*) (window + 0x84);
        if (x <= 0 && x > -636) {
            draw_wide(window, sprite, 0, b[BOX_Y], side, b[BOX_CROP_X] - x, 3);
        }
        if (x >= 0 && x < 636) {
            draw_wide(window, sprite, 640 - side, b[BOX_Y], side, b[BOX_CROP_X] + 637 - x, 3);
        }
        all = true;
    }
    if (all) {
        spriteSetEnv();
    }
}
