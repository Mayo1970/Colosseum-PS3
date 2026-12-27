// GX calls that the game's SDK has and Melee's has not.
#include <dolphin/gx.h>
#include <dolphin/os.h>

// The lines a display copy of efb_height gives at this scale (the SDK's __GXGetNumXfbLines).
static u32 xfb_lines(u32 efb_height, u32 scale)
{
    u32 count = (efb_height - 1) * 0x100;
    u32 lines = count / scale + 1, at = scale;

    if (at > 0x80 && at < 0x100) {
        while (at % 2 == 0) {
            at /= 2;
        }
        if (efb_height % at == 0) {
            lines++;
        }
    }
    return lines > 0x400 ? 0x400 : lines;
}

f32 GXGetYScaleFactor(u16 efb_height, u16 xfb_height)
{
    u32 target = xfb_height, lines;
    f32 scale = (f32) target / efb_height, last;

    lines = xfb_lines(efb_height, (u32) (256.0f / scale) & 0x1FF);
    while (lines > xfb_height) {
        target--;
        scale = (f32) target / efb_height;
        lines = xfb_lines(efb_height, (u32) (256.0f / scale) & 0x1FF);
    }
    last = scale;
    while (lines < xfb_height) {
        last = scale;
        target++;
        scale = (f32) target / efb_height;
        lines = xfb_lines(efb_height, (u32) (256.0f / scale) & 0x1FF);
    }
    return last;
}

// The load meter reads a performance counter of the GP here; the time base serves.
u32 gappReadGPMetric0(void)
{
    return OSGetTick();
}
