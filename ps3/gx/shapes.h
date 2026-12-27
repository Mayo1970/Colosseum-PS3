// Shapes as distances to their edges, for the button icons and the options' menu. Below 0 is inside.
#ifndef PS3_GX_SHAPES_H
#define PS3_GX_SHAPES_H

#include <math.h>

#include <dolphin/types.h>

typedef struct Point {
    float x, y;
} Point;

static inline float unit(float v)
{
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

static inline float segment(Point p, Point a, Point b)
{
    const float bx = b.x - a.x, by = b.y - a.y, px = p.x - a.x, py = p.y - a.y;
    const float t = unit((px * bx + py * by) / (bx * bx + by * by)), dx = px - t * bx, dy = py - t * by;

    return sqrtf(dx * dx + dy * dy);
}

static inline float box(Point p, float w, float h, float round)
{
    const float x = fabsf(p.x) - w + round, y = fabsf(p.y) - h + round, ox = fmaxf(x, 0), oy = fmaxf(y, 0);

    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(x, y), 0) - round;
}

static inline u32 mix(u32 a, u32 b, float t)
{
    u32 out = 0;
    int s;

    for (s = 0; s < 24; s += 8) {
        const float x = (float) ((a >> s) & 0xFF), y = (float) ((b >> s) & 0xFF);

        out |= (u32) (x + (y - x) * t + 0.5f) << s;
    }
    return out;
}

// rgb over a texel, both with straight alpha.
static inline void over(u32* px, u32 rgb, float alpha)
{
    const float under = (float) (*px >> 24) / 255.0f, a = alpha + under * (1 - alpha);

    if (alpha > 0) {
        *px = (u32) (a * 255.0f + 0.5f) << 24 | mix(*px & 0xFFFFFF, rgb, alpha / a);
    }
}

// How much of a pixel lies inside a shape at distance d.
static inline float inside(float d)
{
    return unit(0.5f - d);
}

#endif
