// The device layer on the RSX through PSL1GHT. Init, display and flip as DolphinPS3's RSXDevice and RSXPresenter,
// which run on hardware.
#include "rsxdev.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <rsx/nv40.h>
#include <rsx/rsx.h>
#include <sysutil/video.h>

#include "../os/diag.h"
#include "../os/prof.h"
#include "../os/sys.h"
#include "../os/udplog.h"
#include "ranges.h"
#include "smooth_shared.h"
#include "twin_shared.h"

// Main memory mapped for the RSX: the command buffer, then the vertex ring. The samples' 32 MB wastes RAM.
// The ring has three pictures at once with in-between ones.
#define HOST_SIZE (16u << 20)
#define CB_SIZE (1u << 20)
#define RING_SIZE (HOST_SIZE - CB_SIZE)
#define RING_SEGMENTS 8
// Labels below 64 belong to the system.
// Only the RSX waits for LABEL_SYNC, so a recorded picture may run twice with it. The PPE waits for the others.
#define LABEL_SYNC 200
#define LABEL_RING TWIN_LABEL_RING
#define LABEL_SMOOTH TWIN_LABEL_SMOOTH
#define LABEL_FENCE TWIN_LABEL_FENCE
#define WAIT_US 2000000
// Unverified on hardware: the GCM front face whose triangles are clockwise on the screen (window y down).
#define SCREEN_CW_FRONTFACE GCM_FRONTFACE_CW

static gcmContextData* ctx;
static u8* host;
static u8* ring;
static u32 ring_off, ring_pos, ring_seg;
static u32 ring_fence[RING_SEGMENTS], ring_value;
static u32 sync_value, fence_value;
static u32 target_w, target_h;
static u32 last_depth_offset, last_depth_pitch;
static bool cull_cw_on, cull_ccw_on;
// The last values sent, as attr_valid's; dev_state_forget makes them unlike any.
static int sprite_last = -1, samples_last;
static u32 line_last;
static bool attr_valid;
static bool wait_label(u8 index, u32 value);
// Texture memory changed, or a target that may be sampled next: the next draw empties the texture cache first.
static bool tex_dirty = true;
// ZCull has a region; it is on for the next draw; what it keeps no longer fits the depth buffer.
static bool zc_bound, zc_enabled, zc_dirty = true;
static bool d_test, d_write, d_export; // the depth state, for before_draw
static u32 d_func;

static u32 disp_w, disp_h, disp_aspect;
static volatile u32 flips_done;
static u32 flips_queued;
static s32 flips_ahead = 1; // so many flips may wait when another is queued
// The pool of dev_surface_take. First the game's picture, its two finished ones and three for the screen; one more for
// MLAA, and one for each further address that the game copies a picture to (backend.c, XFBS).
#define SURFACES_FIRST 6
#define SURFACES 9
// gcm's display buffers, and the surface that each is now.
#define DISPLAY_BUFFERS 8
static u8 display[DISPLAY_BUFFERS];
static struct {
    void* mem;
    u32 offset;
    u32 flip; // the last flip to it, counted as flips_queued; 0: none
    bool held;
} surfaces[SURFACES];
static u32 nsurfaces;
static bool pool_full; // no memory for another surface, until a target is freed
static u32 present_vp[8][4];
static u32 present_vp_n, present_vp_in, present_vp_out;
static u32 present_fp_off, present_fp_regs;
static u16 present_fp_tc;
static bool present_fp_half;

static void (*vblank_fn)(void);
static void (*flush_hook)(void);

// librsx's call of the context callback (rsx_function_macros.h): it loads a 32-bit descriptor and switches r2.
s32 rsxContextCallback(gcmContextData* context, u32 count);

// The system's callback, and ours as the 32-bit descriptor (entry, TOC) rsxContextCallback calls.
static gcmContextCallback sys_callback;
static u32 hook_opd[2];

// A picture's commands in a buffer of their own (dev_capture_begin), which the command buffer then calls. One that the
// PPE has to wait for in the middle, or that is too long, is called at once; the rest goes to the command buffer.
static struct {
    bool on;
    gcmContextData main;
    u32* begin;
    u32 io, fence, ring; // the labels' values at its start
} cap;
static DevCaptureStats cap_stats;

static void put_call(u32 io)
{
    if (ctx->current + 1 > ctx->end) {
        rsxContextCallback(ctx, 1);
    }
    *ctx->current++ = io | 2;
}

static u32 capture_close(void)
{
    const u32 words = (u32) (ctx->current - cap.begin);

    *ctx->current = 0x00020000; // return
    *ctx = cap.main;
    cap.on = false;
    return words;
}

static void capture_break(u32* why)
{
    (*why)++;
    capture_close();
    put_call(cap.io);
}

static void flush(void)
{
    if (cap.on) {
        return;
    }
    if (flush_hook != NULL) {
        flush_hook();
    }
    rsxFlushBuffer(ctx);
}

// The next segment of the command buffer. The system's callback waits until the RSX reads the command buffer itself,
// up to 47 ms when it is in the pictures' own buffers. Here a segment is free once a fence behind it has passed.
#define CB_SEGMENT (32u << 10)
#define CB_SEGMENTS (CB_SIZE / CB_SEGMENT)
#define CB_RESERVED 4096u // the system's, at the buffer's start
static bool own_segments;

static bool next_segment(gcmContextData* context)
{
    static u32 left[CB_SEGMENTS]; // the first fence after each segment was left; 0: never left
    const u32 begin = (u32) ((u8*) context->begin - host), seg = begin / CB_SEGMENT, next = (seg + 1) % CB_SEGMENTS;
    const u32 to = next != 0 ? next * CB_SEGMENT : CB_RESERVED;
    u32 to_io;

    if (begin >= CB_SIZE) {
        return false;
    }
    left[seg] = fence_value + 1;
    if (!own_segments || (u8*) context->end != host + (seg + 1) * CB_SEGMENT - 4 ||
        (left[next] != 0 && (s32) (fence_value - left[next]) < 0) || gcmAddressToOffset(host + to, &to_io) != 0) {
        return false;
    }
    if (left[next] != 0 && (s32) (*(volatile u32*) gcmGetLabelAddress(LABEL_FENCE) - left[next]) < 0) {
        // The fence itself has to reach the RSX.
        rsxFlushBuffer(context);
        wait_label(LABEL_FENCE, left[next]);
    }
    *context->current = 0x20000000 | to_io; // a segment's last word is kept for this jump
    context->begin = context->current = (u32*) (host + to);
    context->end = (u32*) (host + (next + 1) * CB_SEGMENT - 4);
    rsxFlushBuffer(context);
    return true;
}

// At each command buffer segment's end PUT moves to the next one: the flush hook runs before it.
static s32 segment_callback(gcmContextData* context, u32 count)
{
    s32 r;

    if (cap.on) {
        capture_break(&cap_stats.full);
        if (context->current + count <= context->end) {
            return 0;
        }
    }
    if (flush_hook != NULL) {
        flush_hook();
    }
    if (next_segment(context)) {
        return 0;
    }
    context->callback = sys_callback;
    r = rsxContextCallback(context, count);
    context->callback = (gcmContextCallback) (uintptr_t) hook_opd;
    return r;
}

static void hook_segments(void)
{
    // An ELFv1 function pointer is its descriptor: entry, then TOC, both below 4 GB.
    const u64* opd = (const u64*) (uintptr_t) segment_callback;

    hook_opd[0] = (u32) opd[0];
    hook_opd[1] = (u32) opd[1];
    sys_callback = ctx->callback;
    ctx->callback = (gcmContextCallback) (uintptr_t) hook_opd;
    ps3_log("rsxdev: segment callback %08x wrapped (entry %08x, TOC %08x); segment %u bytes\n",
            (u32) (uintptr_t) sys_callback, hook_opd[0], hook_opd[1], (u32) (ctx->end - ctx->begin) * 4);
}

void dev_set_flush_hook(void (*fn)(void))
{
    flush_hook = fn;
}

static void on_flip(const u32 head)
{
    flips_done++;
}

void dev_debug_state(char* buf, unsigned size)
{
    gcmControlRegister* reg = gcmGetControlRegister();
    u32 get = reg->get, put = reg->put;
    int n = snprintf(buf, size, "flips %u queued, %u done; RSX get %08x put %08x; labels fence %u of %u, ring %u of %u",
                     flips_queued, flips_done, get, put, *(volatile u32*) gcmGetLabelAddress(LABEL_FENCE), fence_value,
                     *(volatile u32*) gcmGetLabelAddress(LABEL_RING), ring_value);

    // The command buffer is the start of the IO-mapped host region, so GET is an offset into host.
    if (get != put && get >= 16 && get + 16 <= CB_SIZE && n > 0 && (unsigned) n < size) {
        const volatile u32* w = (const volatile u32*) (host + get - 16);

        snprintf(buf + n, size - (unsigned) n, "; commands at get-16: %08x %08x %08x %08x | %08x %08x %08x %08x",
                 w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
    }
}

bool dev_debug_dump_stall(void)
{
    static u32 last_get = ~0u;
    static bool dumped;
    gcmControlRegister* reg = gcmGetControlRegister();
    u32 get = reg->get, put = reg->put;
    bool now = false;

    if (get != put && get == last_get && !dumped && get >= 512 && get <= CB_SIZE) {
        const volatile u32* w = (const volatile u32*) (host + get - 512);
        int i;

        dumped = true;
        now = true;
        for (i = 0; i < 128; i += 16) {
            ps3_log("rsxdev: stall at %08x, commands at %08x: %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x "
                    "%08x %08x %08x %08x %08x %08x\n",
                    get, get - 512 + 4 * i, w[i], w[i + 1], w[i + 2], w[i + 3], w[i + 4], w[i + 5], w[i + 6],
                    w[i + 7], w[i + 8], w[i + 9], w[i + 10], w[i + 11], w[i + 12], w[i + 13], w[i + 14], w[i + 15]);
        }
    }
    last_get = get;
    return now;
}

// The picture for the SPUs, and what they share. NULL until the first dev_smooth.
#define SMOOTH_SIZE (9u << 20)
#define SMOOTH_PICTURE 65536u // behind the shared block; a tile also reads a row before and behind the picture
#define SMOOTH_THRESHOLD 24
static SmoothShared* smooth;
static u32 smooth_off, smooth_asked, smooth_late, smooth_logged;
bool smooth_start(SmoothShared* shared);

static void on_vblank(const u32 head)
{
    if (smooth != NULL) {
        volatile u32* label = (volatile u32*) gcmGetLabelAddress(LABEL_SMOOTH);
        static u32 last;
        const u32 done = *(volatile u32*) &smooth->done;

        // The SPU writes the label itself. Were that lost, the RSX would wait for good.
        if (done == last && (s32) (done - *label) > 0) {
            *label = done;
            smooth_late++;
        }
        last = done;
    }
    if (vblank_fn != NULL) {
        vblank_fn();
    }
}

void dev_set_vblank(void (*fn)(void))
{
    vblank_fn = fn;
    gcmSetVBlankHandler(on_vblank);
}

static bool wait_label(u8 index, u32 value)
{
    volatile u32* label = (volatile u32*) gcmGetLabelAddress(index);
    u32 waited = 0;
    uint64_t t = ps3_prof_now();

    ps3_diag.gp_wait = 3;
    while ((s32) (*label - value) < 0) {
        if (waited > WAIT_US) {
            ps3_diag.gp_wait = 0;
            ps3_log("rsxdev: label %u not at %u after 2 s (it is %u)\n", index, value, *label);
            return false;
        }
        usleep(30);
        waited += 30;
    }
    ps3_diag.gp_wait = 0;
    ps3_prof_lap(PROF_GP_RSX, &t);
    return true;
}

#define TILE_ALIGN 0x10000u
// All of the RSX's memory that librsx has left, as one block of its heap; ranges.h divides it.
static Ranges local;
static u8* local_mem;
static u32 local_offset;
// The fragment programs' own part of it.
#define PROGRAM_BYTES (2u << 20)
static Ranges programs;
static u8* program_mem;
static u32 program_offset;

static void local_init(void)
{
    gcmConfiguration c;
    u32 size;

    gcmGetConfiguration(&c);
    for (size = c.localSize & ~(TILE_ALIGN - 1); local_mem == NULL && size > TILE_ALIGN;) {
        size -= TILE_ALIGN;
        local_mem = rsxMemalign(TILE_ALIGN, size);
    }
    if (local_mem == NULL) {
        ps3_log("vram: no memory from librsx\n");
        return;
    }
    rsxAddressToOffset(local_mem, &local_offset);
    ranges_init(&local, size);
    ps3_log("vram: %u KB from %08x, of %u KB\n", size >> 10, local_offset, c.localSize >> 10);
}

void dev_local_log(const char* when)
{
    ps3_log("vram: %s: %u KB taken, %u blocks, %u KB free, the largest piece %u KB; programs %u KB\n", when,
            local.used >> 10, local.count, (local.total - local.used) >> 10,
            ranges_largest(&local) >> 10, programs.used >> 10);
}

static void* local_take(u32 align, u32 size, u32* offset, u32 (*take)(Ranges* m, u32 size, u32 align))
{
    static u32 logged;
    u32 at;

    if (local_mem == NULL) {
        local_init();
    }
    at = local_mem != NULL ? take(&local, size, align) : RANGES_NONE;
    if (at == RANGES_NONE) {
        if (logged < 50) {
            logged++;
            ps3_log("vram: no place for %u bytes\n", size);
            dev_local_log("then");
        }
        return NULL;
    }
    *offset = local_offset + at;
    return local_mem + at;
}

void* dev_local_alloc(u32 align, u32 size, u32* offset)
{
    return local_take(align, size, offset, ranges_take);
}

void* dev_local_alloc_top(u32 align, u32 size, u32* offset)
{
    return local_take(align, size, offset, ranges_take_top);
}

void dev_local_free(void* ptr)
{
    if (ptr != NULL && !ranges_give(&local, (u32) ((u8*) ptr - local_mem))) {
        ps3_log("vram: %p is not a block\n", ptr);
    }
}

void* dev_program_alloc(u32 size, u32* offset)
{
    static bool tried;
    u32 at;

    if (!tried) {
        tried = true;
        program_mem = dev_local_alloc(128, PROGRAM_BYTES, &program_offset);
        if (program_mem != NULL) {
            ranges_init(&programs, PROGRAM_BYTES);
        }
    }
    at = program_mem != NULL ? ranges_take(&programs, size, 128) : RANGES_NONE;
    if (at == RANGES_NONE) {
        return dev_local_alloc(128, size, offset);
    }
    *offset = program_offset + at;
    return program_mem + at;
}

void dev_program_free(void* ptr)
{
    if (program_mem != NULL && (u8*) ptr >= program_mem && (u8*) ptr < program_mem + PROGRAM_BYTES) {
        ranges_give(&programs, (u32) ((u8*) ptr - program_mem));
    } else {
        dev_local_free(ptr);
    }
}

// Tiled memory, set up as in the F-Zero GX and Dusklight ports, which run with it on the console.
// The surfaces, their depths, the picture for FXAA, and the colours and depths of two samples a pixel; the RSX has 15.
#define TILES (SURFACES + 4)
static struct {
    u32 offset, size, used, pitch, samples; // size 0: free
    bool depth, bound;
} tiles[TILES];

static void tile_bind(u32 i)
{
    // What is compressed has a tag for each 64 KB, of 2048: the depths from 0, those with two samples from 256, their
    // colours from 768. Depths go to other banks than colours, so a pixel's two do not close each other's page.
    const bool two = tiles[i].samples == 2;
    const u8 mode = tiles[i].depth ? (two ? GCM_COMPMODE_Z32_SEPSTENCIL_DIAGONAL : GCM_COMPMODE_Z32_SEPSTENCIL_REGULAR)
                                   : (two ? GCM_COMPMODE_C32_2X1 : GCM_COMPMODE_DISABLED);
    s32 r = gcmSetTileInfo((u8) i, GCM_LOCATION_RSX, tiles[i].offset, tiles[i].size, tiles[i].pitch, mode,
                           two ? (tiles[i].depth ? 256 : 768) : 0, tiles[i].depth ? 2 : 0);

    if (r == 0) {
        r = gcmBindTile((u8) i);
    }
    tiles[i].bound = r == 0;
    ps3_log("rsxdev: tile %u at %08x, %u KB, pitch %u%s: %s (%d)\n", i, tiles[i].offset, tiles[i].size >> 10,
            tiles[i].pitch, tiles[i].depth ? ", compressed depths" : "", r == 0 ? "bound" : "failed", r);
}

#define SPARE 0x5AA5C33Cu

// Without the tile, the PPE sees the memory as it is.
static void spare_fill(void* p, u32 used, u32 size)
{
    volatile u32* w = p;
    u32 i;

    for (i = used / 4; i < size / 4; i++) {
        w[i] = SPARE;
    }
    __asm__ volatile("sync" ::: "memory");
}

static void spare_check(const void* p, u32 used, u32 size)
{
    const volatile u32* w = p;
    u32 i, n = 0, first = 0, end = 0;

    if (used >= size) {
        return;
    }
    // Each fourth word: the PPE reads this memory slowly.
    for (i = used / 4; i < size / 4; i += 4) {
        if (w[i] != SPARE) {
            first = n++ == 0 ? i * 4 : first;
            end = i * 4;
        }
    }
    ps3_log("vram: behind the picture's %u bytes, %u of %u words changed (+%x to +%x)\n", used, n, (size - used) / 16,
            n != 0 ? first - used : 0, n != 0 ? end - used : 0);
}

void* dev_target_alloc(u32 size, u32 used, u32 pitch, bool depth, u32 samples, u32* offset)
{
    void* p;
    u32 i;

    size = (size + TILE_ALIGN - 1) & ~(TILE_ALIGN - 1);
    p = dev_local_alloc(TILE_ALIGN, size, offset);
    for (i = 0; i < TILES && tiles[i].size != 0; i++) {
    }
    if (p == NULL || i == TILES || gcmGetTiledPitchSize(pitch) != pitch) {
        return p;
    }
    tiles[i].offset = *offset;
    tiles[i].size = size;
    tiles[i].used = used;
    tiles[i].pitch = pitch;
    tiles[i].depth = depth;
    tiles[i].samples = samples;
    dev_finish();
    spare_fill(p, used, size);
    tile_bind(i);
    return p;
}

u32 dev_target_pitch(u32 bytes)
{
    const u32 pitch = gcmGetTiledPitchSize(bytes);

    return pitch < bytes ? bytes : pitch;
}

void dev_target_free(void* ptr, u32 offset)
{
    u32 i;

    if (ptr == NULL) {
        return;
    }
    dev_finish();
    for (i = 0; i < TILES; i++) {
        if (tiles[i].size != 0 && tiles[i].offset == offset) {
            if (tiles[i].bound) {
                gcmUnbindTile((u8) i);
            }
            spare_check(ptr, tiles[i].used, tiles[i].size);
            tiles[i].bound = false;
            tiles[i].size = 0;
        }
    }
    dev_local_free(ptr);
    pool_full = false;
}

static bool surface_add(void)
{
    void* p = NULL;
    u32 offset;

    if (nsurfaces < SURFACES) {
        const u32 size = DEV_SURFACE_PITCH * DEV_SURFACE_LINES;

        p = dev_target_alloc(size, size, DEV_SURFACE_PITCH, false, 1, &offset);
    }
    if (p == NULL) {
        pool_full = true;
        return false;
    }
    surfaces[nsurfaces].mem = p;
    surfaces[nsurfaces].offset = offset;
    if (nsurfaces < DISPLAY_BUFFERS) {
        display[nsurfaces] = (u8) nsurfaces;
        gcmSetDisplayBuffer((u8) nsurfaces, offset, DEV_SURFACE_PITCH, disp_w, disp_h);
    }
    nsurfaces++;
    return true;
}

// The display buffer that surface b is. When it is none, it takes the place of the one shown longest ago: at most five
// are on the screen or wait for it.
static u8 display_buffer(u32 b)
{
    u32 i, oldest = 0;

    for (i = 0; i < DISPLAY_BUFFERS; i++) {
        if (display[i] == b) {
            return (u8) i;
        }
        oldest = surfaces[display[i]].flip < surfaces[display[oldest]].flip ? i : oldest;
    }
    display[oldest] = (u8) b;
    gcmSetDisplayBuffer((u8) oldest, surfaces[b].offset, DEV_SURFACE_PITCH, disp_w, disp_h);
    return (u8) oldest;
}

static int surface_at(u32 offset)
{
    u32 i;

    for (i = 0; i < nsurfaces; i++) {
        if (surfaces[i].offset == offset) {
            return (int) i;
        }
    }
    return -1;
}

// Every 100 us of a wait for a flip. With an idle RSX none can be on its way: after 50 ms the handler has missed one.
static void flips_check(u32* idle)
{
    gcmControlRegister* reg = gcmGetControlRegister();

    *idle = reg->get == reg->put && flips_done != flips_queued ? *idle + 1 : 0;
    if (*idle >= 500) {
        ps3_log("rsxdev: %u flips queued, %u counted, none pending: count corrected\n", flips_queued, flips_done);
        flips_done = flips_queued;
        *idle = 0;
    }
}

void* dev_surface_take(u32* offset)
{
    uint64_t t = ps3_prof_now();
    u32 waited = 0, idle = 0, i, best;

    for (;;) {
        u32 done = flips_done, unheld = 0;

        best = nsurfaces;
        for (i = 0; i < nsurfaces; i++) {
            if (surfaces[i].held) {
                continue;
            }
            unheld++;
            // The flip that is done last is the one on the screen; later ones are to come. Of the others, the oldest.
            if ((surfaces[i].flip == 0 || (s32) (surfaces[i].flip - done) < 0) &&
                (best == nsurfaces || surfaces[i].flip < surfaces[best].flip)) {
                best = i;
            }
        }
        // One on the screen, one to draw into, and the flips that may wait: with fewer, 60 a second waits for the TV.
        if (best != nsurfaces || (unheld < (pool_full ? 3u : (u32) flips_ahead + 2) && surface_add())) {
            break;
        }
        if (waited > WAIT_US) {
            ps3_log("rsxdev: no free surface after 2 s (%u flips queued, %u done)\n", flips_queued, done);
            for (best = 0; best + 1 < nsurfaces && surfaces[best].held; best++) {
            }
            break;
        }
        if (waited == 0) {
            flush();
        }
        ps3_diag.gp_wait = 2;
        usleep(100);
        waited += 100;
        flips_check(&idle);
    }
    ps3_diag.gp_wait = 0;
    if (waited != 0) {
        ps3_prof_lap(PROF_GP_FLIP, &t);
    }
    surfaces[best].held = true;
    *offset = surfaces[best].offset;
    return surfaces[best].mem;
}

void dev_surface_give(u32 offset)
{
    int i = surface_at(offset);

    if (i >= 0) {
        surfaces[i].held = false;
    }
}

static void surface_black(u32 i);

void dev_shutdown(void)
{
    u32 i;

    // The pixels of a tiled surface are out of order without its tile. Black is black in any order.
    for (i = 0; i < nsurfaces; i++) {
        surface_black(i);
    }
    dev_finish();
    if (zc_bound) {
        gcmUnbindZcull(0);
        zc_bound = false;
    }
    for (i = 0; i < TILES; i++) {
        if (tiles[i].bound) {
            gcmUnbindTile((u8) i);
            tiles[i].bound = false;
        }
    }
}

static void zcull_off(void)
{
    rsxSetZCullEnable(ctx, GCM_FALSE, GCM_FALSE);
    zc_enabled = false;
}

// ZCull then rejects nothing until the next clear of the depths.
static void zcull_renew(void)
{
    if (zc_bound && zc_dirty) {
        rsxSetZCullInvalidate(ctx);
        zc_dirty = false;
    }
}

// Set up as in the F-Zero and Dusklight ports, which run with it on the console.
void dev_zcull(u32 offset, u32 w, u32 h, u32 samples)
{
    s32 r;

    dev_finish();
    if (zc_bound) {
        gcmUnbindZcull(0);
        zc_bound = false;
    }
    zcull_off();
    zc_dirty = true;
    if (w == 0) {
        return;
    }
    r = gcmBindZcull(0, offset, (w + 63) & ~63u, (h + 63) & ~63u, 0, GCM_ZCULL_Z24S8,
                     samples == 2 ? GCM_SURFACE_DIAGONAL_CENTERED_2 : GCM_SURFACE_CENTER_1, GCM_ZCULL_LESS,
                     GCM_ZCULL_LONES, GCM_SCULL_SFUNC_ALWAYS, 0, 0);
    zc_bound = r == 0;
    ps3_log("rsxdev: ZCull at %08x, %ux%u: %s (%d)\n", offset, w, h, zc_bound ? "bound" : "failed", r);
}

// ZCull keeps the farthest depth of each block: right for tests that pass what is nearer. Depths written by another
// test, or by the program, leave it wrong until it is renewed.
static void before_draw(void)
{
    const bool nearer = d_func == GCM_LESS || d_func == GCM_LEQUAL || d_func == GCM_EQUAL;
    const bool use = zc_bound && d_test && nearer && !d_export;

    if (tex_dirty) {
        rsxInvalidateTextureCache(ctx, GCM_INVALIDATE_TEXTURE);
        tex_dirty = false;
    }
    if (use) {
        zcull_renew();
    }
    if (use != zc_enabled) {
        rsxSetZCullEnable(ctx, use ? GCM_TRUE : GCM_FALSE, GCM_FALSE);
        zc_enabled = use;
    }
    if (d_test && d_write && (!nearer || d_export)) {
        zc_dirty = true;
    }
}

void dev_write_local(void* dst, const void* src, u32 size)
{
    volatile u32* d = dst;
    const u32* s = src;
    u32 i;

    tex_dirty = true;
    for (i = 0; i < size / 4; i++) {
        d[i] = s[i];
    }
}

void* dev_ring_reserve(u32 min, u32* avail, u32* io_offset)
{
    const u32 seg = RING_SIZE / RING_SEGMENTS;
    // Vertex streams start 16-byte aligned: a misaligned float attribute wedges the vertex fetch.
    u32 pos = (ring_pos + 15) & ~15u;

    if (min > seg) {
        return NULL;
    }
    if (pos + min > (ring_seg + 1) * seg) {
        u32 next = (ring_seg + 1) % RING_SEGMENTS;

        // A backend label: the RSX writes it once the draws that read this segment have left the pipeline.
        rsxSetWriteBackendLabel(ctx, LABEL_RING, ++ring_value);
        flush();
        ring_fence[ring_seg] = ring_value;
        if (cap.on && ring_fence[next] != 0 && (s32) (ring_fence[next] - cap.ring) > 0) {
            // This picture alone has the whole ring.
            capture_break(&cap_stats.ring);
            flush();
        }
        if (ring_fence[next] != 0) {
            wait_label(LABEL_RING, ring_fence[next]);
        }
        ring_seg = next;
        pos = next * seg;
    }
    ring_pos = pos;
    *avail = (ring_seg + 1) * seg - pos;
    *io_offset = ring_off + pos;
    return ring + pos;
}

void dev_ring_commit(u32 size)
{
    ring_pos += size;
}

void* dev_ring_alloc(u32 size, u32* io_offset)
{
    u32 avail;
    void* p = dev_ring_reserve(size, &avail, io_offset);

    if (p != NULL) {
        dev_ring_commit(size);
    }
    return p;
}

static void set_surface(u32 format, u32 color_offset, u32 color_pitch, u32 depth_offset, u32 depth_pitch, u32 w,
                        u32 h, bool two)
{
    gcmSurface sf;
    int i;

    memset(&sf, 0, sizeof(sf));
    sf.colorFormat = (u8) format;
    sf.colorTarget = GCM_SURFACE_TARGET_0;
    sf.colorLocation[0] = GCM_LOCATION_RSX;
    sf.colorOffset[0] = color_offset;
    sf.colorPitch[0] = color_pitch;
    for (i = 1; i < 4; i++) {
        sf.colorLocation[i] = GCM_LOCATION_RSX;
        sf.colorPitch[i] = 64;
    }
    sf.depthFormat = GCM_SURFACE_ZETA_Z24S8;
    sf.depthLocation = GCM_LOCATION_RSX;
    sf.depthOffset = depth_offset;
    sf.depthPitch = depth_pitch;
    sf.type = GCM_SURFACE_TYPE_LINEAR;
    sf.antiAlias = two ? GCM_SURFACE_DIAGONAL_CENTERED_2 : GCM_SURFACE_CENTER_1;
    sf.width = (u16) w;
    sf.height = (u16) h;
    rsxSetSurface(ctx, &sf);
    if ((int) two != samples_last) {
        samples_last = two;
        rsxSetAntialiasingControl(ctx, two ? GCM_TRUE : GCM_FALSE, GCM_FALSE, GCM_FALSE, 0xFFFF);
    }
    for (i = 0; i < 8; i++) {
        rsxSetViewportClip(ctx, (u8) i, (u16) w, (u16) h);
    }
    target_w = w;
    target_h = h;
    tex_dirty = true;
}

static void surface_black(u32 i)
{
    set_surface(GCM_SURFACE_A8R8G8B8, surfaces[i].offset, DEV_SURFACE_PITCH, last_depth_offset,
                last_depth_pitch != 0 ? last_depth_pitch : DEV_SURFACE_PITCH, disp_w, disp_h, false);
    rsxSetScissor(ctx, 0, 0, (u16) disp_w, (u16) disp_h);
    rsxSetColorMask(ctx, GCM_COLOR_MASK_B | GCM_COLOR_MASK_G | GCM_COLOR_MASK_R | GCM_COLOR_MASK_A);
    rsxSetClearColor(ctx, 0);
    rsxClearSurface(ctx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
}

void dev_target(const DevTarget* t)
{
    // A colour-only target still names a depth buffer: the last real one, which is at least as large.
    if (t->depth_pitch != 0) {
        last_depth_offset = t->depth_offset;
        last_depth_pitch = t->depth_pitch;
    }
    set_surface(GCM_SURFACE_A8R8G8B8, t->color_offset, t->color_pitch, last_depth_offset, last_depth_pitch, t->width,
                t->height, t->samples == 2);
    rsxSetShadeModel(ctx, GCM_SHADE_MODEL_SMOOTH);
    rsxSetZMinMaxControl(ctx, GCM_FALSE, GCM_TRUE, GCM_FALSE);
    rsxSetUserClipPlaneControl(ctx, GCM_USER_CLIP_PLANE_DISABLE, GCM_USER_CLIP_PLANE_DISABLE,
                               GCM_USER_CLIP_PLANE_DISABLE, GCM_USER_CLIP_PLANE_DISABLE, GCM_USER_CLIP_PLANE_DISABLE,
                               GCM_USER_CLIP_PLANE_DISABLE);
    rsxSetColorMaskMrt(ctx, 0);
}

void dev_viewport(const float scale[4], const float offset[4])
{
    rsxSetViewport(ctx, 0, 0, (u16) target_w, (u16) target_h, 0.0f, 1.0f, scale, offset);
}

void dev_scissor(u32 x, u32 y, u32 w, u32 h)
{
    rsxSetScissor(ctx, (u16) x, (u16) y, (u16) w, (u16) h);
}

void dev_depth(bool test, u32 func, bool write)
{
    d_test = test;
    d_func = func;
    d_write = write;
    rsxSetDepthTestEnable(ctx, test ? GCM_TRUE : GCM_FALSE);
    rsxSetDepthFunc(ctx, func);
    rsxSetDepthWriteEnable(ctx, write ? GCM_TRUE : GCM_FALSE);
}

void dev_depth_bias(float units)
{
    if (units == 0.0f) {
        rsxSetPolygonOffsetFillEnable(ctx, GCM_FALSE);
        return;
    }
    rsxSetPolygonOffset(ctx, 0.0f, units);
    rsxSetPolygonOffsetFillEnable(ctx, GCM_TRUE);
}

void dev_blend(bool enable, u16 src, u16 dst, u16 eq)
{
    rsxSetBlendEnable(ctx, enable ? GCM_TRUE : GCM_FALSE);
    if (enable) {
        rsxSetBlendFunc(ctx, src, dst, src, dst);
        rsxSetBlendEquation(ctx, eq, eq);
    }
}

void dev_alpha_test(bool enable, u32 func, u8 ref)
{
    rsxSetAlphaTestEnable(ctx, enable ? GCM_TRUE : GCM_FALSE);
    if (enable) {
        rsxSetAlphaFunc(ctx, func, ref);
    }
}

void dev_color_mask(bool rgb, bool alpha)
{
    u32 mask = (rgb ? GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B : 0) | (alpha ? GCM_COLOR_MASK_A : 0);

    rsxSetColorMask(ctx, mask);
}

void dev_cull(bool cw, bool ccw)
{
    if (cw == cull_cw_on && ccw == cull_ccw_on) {
        return;
    }
    cull_cw_on = cw;
    cull_ccw_on = ccw;
    if (!cw && !ccw) {
        rsxSetCullFaceEnable(ctx, GCM_FALSE);
        return;
    }
    rsxSetFrontFace(ctx, SCREEN_CW_FRONTFACE);
    rsxSetCullFace(ctx, cw && ccw ? GCM_CULL_ALL : cw ? GCM_CULL_FRONT : GCM_CULL_BACK);
    rsxSetCullFaceEnable(ctx, GCM_TRUE);
}

void dev_point_size(float size)
{
    rsxSetPointSize(ctx, size < 1.0f ? 1.0f : size);
}

void dev_point_sprite(bool on)
{
    if (sprite_last != (int) on) {
        sprite_last = on;
        rsxSetPointSpriteControl(ctx, on ? GCM_TRUE : GCM_FALSE, GCM_POINT_SPRITE_RMODE_ZERO,
                                 on ? GCM_POINT_SPRITE_TEX9 : 0);
    }
}

void dev_line_width(float width)
{
    // PSL1GHT has no line width call: the NV40 method, 6.3 fixed point as nouveau writes it.
    u32 w = (u32) (width * 8.0f + 0.5f);
    u32* p;

    w = w < 8 ? 8 : w > 0x1FF ? 0x1FF : w;
    if (w == line_last || (ctx->current + 2 > ctx->end && rsxContextCallback(ctx, 2) != 0)) {
        return;
    }
    p = ctx->current;
    *p++ = 1u << 18 | NV40TCL_LINE_WIDTH;
    *p++ = w;
    ctx->current = p;
    line_last = w;
}

void dev_vertex_program(const u32 (*ucode)[4], u32 n, u32 start, u32 input_mask, u32 output_mask, u32 regs)
{
    rsxVertexProgram vp;

    memset(&vp, 0, sizeof(vp));
    vp.num_regs = (u16) regs;
    // With no instructions PSL1GHT only sets the load and start slots, the attribute masks and the register count.
    vp.num_insn = (u16) (ucode != NULL ? n : 0);
    vp.insn_start = (u16) start;
    vp.input_mask = input_mask;
    vp.output_mask = output_mask;
    rsxLoadVertexProgramBlock(ctx, &vp, ucode);
}

void dev_vp_constants(u32 first, u32 count, const float* v)
{
    rsxLoadVertexProgramParameterBlock(ctx, first, count, v);
}

void dev_fragment_program(u32 offset, u32 regs, u16 texcoords, u16 texcoords4, bool depth, bool half, bool kill)
{
    rsxFragmentProgram fp;

    d_export = depth;
    memset(&fp, 0, sizeof(fp));
    fp.num_regs = (u16) regs;
    // 0x40: the colour comes from R0, not H0; 0xE: depth export from R1.z, as cgcomp sets it; 0x80: a KIL.
    fp.fp_control = (half ? 0 : 0x40) | (depth ? 0xE : 0) | (kill ? 0x80 : 0);
    fp.texcoords = texcoords;
    fp.texcoord2D = (u16) (texcoords & ~texcoords4);
    fp.texcoord3D = texcoords4;
    rsxLoadFragmentProgramLocation(ctx, &fp, offset, GCM_LOCATION_RSX);
}

static void texture_at(int unit, const DevTexture* t, u32 location)
{
    gcmTexture g;
    u8 aniso;

    if (t == NULL) {
        rsxTextureControl(ctx, (u8) unit, GCM_FALSE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
        return;
    }
    aniso = t->aniso >= 16  ? GCM_TEXTURE_MAX_ANISO_16
            : t->aniso >= 8 ? GCM_TEXTURE_MAX_ANISO_8
            : t->aniso >= 4 ? GCM_TEXTURE_MAX_ANISO_4
            : t->aniso >= 2 ? GCM_TEXTURE_MAX_ANISO_2
                            : GCM_TEXTURE_MAX_ANISO_1;
    memset(&g, 0, sizeof(g));
    g.format = (t->dxt1 ? GCM_TEXTURE_FORMAT_DXT1 : GCM_TEXTURE_FORMAT_A8R8G8B8) |
               (t->swizzled ? GCM_TEXTURE_FORMAT_SWZ : GCM_TEXTURE_FORMAT_LIN);
    // A level count, not a flag.
    g.mipmap = t->levels ? t->levels : 1;
    g.dimension = GCM_TEXTURE_DIMS_2D;
    g.cubemap = GCM_FALSE;
    g.remap = (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_B_SHIFT) |
              (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_G_SHIFT) |
              (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_R_SHIFT) |
              (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_A_SHIFT) |
              (GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_B_SHIFT) |
              (GCM_TEXTURE_REMAP_COLOR_G << GCM_TEXTURE_REMAP_COLOR_G_SHIFT) |
              (GCM_TEXTURE_REMAP_COLOR_R << GCM_TEXTURE_REMAP_COLOR_R_SHIFT) |
              (GCM_TEXTURE_REMAP_COLOR_A << GCM_TEXTURE_REMAP_COLOR_A_SHIFT);
    g.width = t->width;
    g.height = t->height;
    g.depth = 1;
    g.location = location;
    g.pitch = t->swizzled ? 0 : t->pitch;
    g.offset = t->offset;
    rsxLoadTexture(ctx, (u8) unit, &g);
    // LODs in 4.8 fixed point. One level keeps DolphinPS3's 0 to 12, proven on hardware: max_lod 0 can show nothing.
    if (t->levels <= 1) {
        rsxTextureControl(ctx, (u8) unit, GCM_TRUE, 0, 12 << 8, aniso);
    } else {
        rsxTextureControl(ctx, (u8) unit, GCM_TRUE, t->min_lod, t->max_lod, aniso);
    }
    rsxTextureFilter(ctx, (u8) unit, (u16) (t->lod_bias & 0x1FFF), t->min_filter, t->mag_filter,
                     GCM_TEXTURE_CONVOLUTION_QUINCUNX);
    rsxTextureWrapMode(ctx, (u8) unit, t->wrap_s, t->wrap_t, GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

void dev_texture(int unit, const DevTexture* t)
{
    texture_at(unit, t, GCM_LOCATION_RSX);
}

// The attribute registers as dev_attribs last wrote them; attr_valid false after anything else wrote them.
static u32 attr_format[16], attr_offset[16];

void dev_attrib(int slot, u32 offset, u32 stride, u32 count, u32 type)
{
    attr_valid = false;
    rsxBindVertexArrayAttrib(ctx, (u8) slot, 0, offset & ~DEV_LOCAL, (u8) stride, (u8) count, (u8) type,
                             (offset & DEV_LOCAL) ? GCM_LOCATION_RSX : GCM_LOCATION_CELL);
}

void dev_attribs(const u32 format[16], const u32 offset[16], u32 base, u32 enabled)
{
    u32 f0, f1, o0, o1, n, i;
    u32* p;

    dev_attribs_diff(format, offset, base, enabled, attr_valid, attr_format, attr_offset, &f0, &f1, &o0, &o1);
    n = (f1 > f0 ? f1 - f0 + 1 : 0) + (o1 > o0 ? o1 - o0 + 1 : 0);
    if (n == 0) {
        return;
    }
    // As librsx: one reservation, ctx->current stored once. Read from the arguments, not the shadow just stored.
    if (ctx->current + n > ctx->end && rsxContextCallback(ctx, n) != 0) {
        attr_valid = false;
        return;
    }
    p = ctx->current;
    if (f1 > f0) {
        *p++ = (f1 - f0) << 18 | NV40TCL_VTXFMT(f0);
        for (i = f0; i < f1; i++) {
            *p++ = format[i];
        }
    }
    if (o1 > o0) {
        *p++ = (o1 - o0) << 18 | NV40TCL_VTXBUF_ADDRESS(o0);
        for (i = o0; i < o1; i++) {
            *p++ = dev_attribs_offset(offset, base, enabled, i);
        }
    }
    ctx->current = p;
    attr_valid = true;
}

void dev_draw(u32 prim, u32 count)
{
    before_draw();
    // The ring is reused: the vertex cache must not keep old data at these offsets.
    rsxInvalidateVertexCache(ctx);
    rsxDrawVertexArray(ctx, prim, 0, count);
}

void dev_draw_indexed(u32 prim, u32 offset, u32 count)
{
    before_draw();
    // rsxDrawIndexArray writes 0x1714 once; the full invalidate (0x1710, then 0x1714 three times) as dev_draw.
    rsxInvalidateVertexCache(ctx);
    rsxDrawIndexArray(ctx, (u8) prim, offset & ~DEV_LOCAL, count, GCM_INDEX_TYPE_16B,
                      (offset & DEV_LOCAL) ? GCM_LOCATION_RSX : GCM_LOCATION_CELL);
}

void dev_clear(bool color, bool alpha, bool depth, u32 argb, u32 z24)
{
    u32 mask = (color ? GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B : 0) | (alpha ? GCM_CLEAR_A : 0) |
               (depth ? GCM_CLEAR_Z | GCM_CLEAR_S : 0);

    if (mask == 0) {
        return;
    }
    if (depth) {
        zcull_renew();
    }
    rsxSetClearColor(ctx, argb);
    rsxSetClearDepthStencil(ctx, z24 << 8);
    rsxClearSurface(ctx, mask);
}

void dev_barrier(void)
{
    rsxSetWriteBackendLabel(ctx, LABEL_SYNC, ++sync_value);
    rsxSetWaitLabel(ctx, LABEL_SYNC, sync_value);
}

// Lines of pitch bytes, one after the other on both sides. The memories: 0xFEED0001 main, 0xFEED0000 local.
static bool copy_memory(u32 from, u32 to, u32 from_offset, u32 to_offset, u32 pitch, u32 lines)
{
    u32* c;

    // By hand: librsx's rsxSetTransferData never returns, as its loop does not count the lines down.
    if (ctx->current + 12 > ctx->end && rsxContextCallback(ctx, 12) != 0) {
        return false;
    }
    c = ctx->current;
    c[0] = 2 << 18 | 0x2184; // NV0039 (subchannel 1): the source and destination memory
    c[1] = from;
    c[2] = to;
    c[3] = 8 << 18 | 0x230C;
    c[4] = from_offset;
    c[5] = to_offset;
    c[6] = pitch;
    c[7] = pitch;
    c[8] = pitch;
    c[9] = lines;
    c[10] = 0x101; // both sides advance a byte at a time
    c[11] = 0;
    ctx->current = c + 12;
    return true;
}

void dev_copy_local(u32 offset, u32 io_offset, u32 pitch, u32 lines)
{
    dev_barrier();
    if (!copy_memory(0xFEED0001, 0xFEED0000, io_offset, offset, pitch, lines)) {
        return;
    }
    // The transfer is not a draw, so a barrier alone may not wait for it.
    rsxSetWaitForIdle(ctx);
    dev_barrier();
    rsxInvalidateTextureCache(ctx, GCM_INVALIDATE_TEXTURE);
}

void dev_copy_vertices(u32 offset, u32 io_offset, u32 size)
{
    // One transfer takes at most 2047 lines.
    const u32 pitch = 4096, lines = size / pitch, done = lines * pitch;

    dev_barrier();
    if ((lines != 0 && !copy_memory(0xFEED0001, 0xFEED0000, io_offset, offset, pitch, lines)) ||
        (size != done && !copy_memory(0xFEED0001, 0xFEED0000, io_offset + done, offset + done, size - done, 1))) {
        return;
    }
    rsxSetWaitForIdle(ctx);
    dev_barrier();
}

static bool smooth_open(void)
{
    static bool tried;
    u8 *mem, *bits;
    const u32 rows = (SMOOTH_DOWN + 2) * SMOOTH_BLOCK, columns = (SMOOTH_DOWN + 4) * SMOOTH_BLOCK;

    if (tried) {
        return smooth != NULL;
    }
    tried = true;
    // Too large a request can hang the console: the size is in the log before it.
    ps3_log("rsxdev: antialiasing takes %u KB\n", (SMOOTH_SIZE + rows + columns) >> 10);
    mem = memalign(1 << 20, SMOOTH_SIZE);
    bits = memalign(128, rows + columns);
    if (mem == NULL || bits == NULL || gcmMapMainMemory(mem, SMOOTH_SIZE, &smooth_off) != 0) {
        ps3_log("rsxdev: no memory for antialiasing\n");
        free(mem);
        free(bits);
        return false;
    }
    memset(mem, 0, SMOOTH_SIZE);
    memset(bits, 0, rows + columns);
    smooth = (SmoothShared*) mem;
    smooth->from = (u32) (uintptr_t) (mem + SMOOTH_PICTURE);
    smooth->rows = (u32) (uintptr_t) bits + SMOOTH_BLOCK;
    smooth->columns = (u32) (uintptr_t) bits + rows + 2 * SMOOTH_BLOCK;
    smooth->threshold = SMOOTH_THRESHOLD;
    smooth->label = (u32) (uintptr_t) gcmGetLabelAddress(LABEL_SMOOTH);
    *(volatile u32*) gcmGetLabelAddress(LABEL_SMOOTH) = 0;
    if (!smooth_start(smooth)) {
        ps3_log("rsxdev: no SPU for antialiasing\n");
        smooth = NULL;
        return false;
    }
    ps3_log("rsxdev: antialiasing on %u SPUs, picture at %p, IO offset %08x\n", smooth->workers, mem, smooth_off);
    return true;
}

// How long the pictures took from the RSX's copy to the last tile, and the tiles left.
static void smooth_log(void)
{
    static u32 ticks, pictures, left;
    const double ms = 1000.0 / ps3_sys_timebase_freq();
    const u32 n = smooth->done - pictures, t = smooth->ticks;
    u32 now = 0, i;

    for (i = 0; i < SMOOTH_WORKERS; i++) {
        now += smooth->worker[i].left;
    }
    ps3_log("smooth: %u pictures, %.2f ms each, %.2f the longest so far; %u half rows of tiles left; label by the "
            "PPU %u times\n",
            n, n != 0 ? (t - ticks) * ms / n : 0.0, smooth->most * ms, now - left, smooth_late);
    ticks = t;
    pictures += n;
    left = now;
}

void dev_smooth_to(u32 number, void* mem)
{
    smooth->to[number % 8] = (u32) (uintptr_t) mem;
    __asm__ volatile("sync" ::: "memory");
}

void dev_smooth_wait(void)
{
    tex_dirty = true;
    if (smooth != NULL && smooth_asked != 0) {
        rsxSetWaitLabel(ctx, LABEL_SMOOTH, smooth_asked);
    }
}

bool dev_smooth(void* mem, u32 offset, u32 pitch, u32 w, u32 h, u32 limit_us, DevSmoothPair* pair)
{
    u32 *number, at;

    if (w > SMOOTH_WIDTH || h > SMOOTH_HEIGHT || !smooth_open()) {
        return false;
    }
    if (w != smooth->width || h != smooth->height || pitch != smooth->to_pitch) {
        if (!cap.on) {
            dev_smooth_wait();
        }
        dev_finish();
        smooth->width = w;
        smooth->height = h;
        smooth->to_pitch = pitch;
        memset((void*) (uintptr_t) (smooth->rows - SMOOTH_BLOCK), 0, (2 * SMOOTH_DOWN + 6) * SMOOTH_BLOCK);
    }
    number = dev_ring_alloc(32, &at);
    if (number == NULL) {
        return false;
    }
    if (pair == NULL) {
        dev_smooth_wait();
        number[4] = ++smooth_asked;
    } else {
        // The in-between picture runs first. Each picture waits for its own, so the one before is done.
        number[0] = smooth_asked + 1;
        number[4] = smooth_asked += 2;
        pair->number = smooth_asked;
        pair->io = at + 16;
    }
    smooth->limit = (u32) ((u64) ps3_sys_timebase_freq() * limit_us / 1000000);
    dev_smooth_to(smooth_asked, mem);
    dev_barrier();
    // The blit takes 1.0 ms for 1920x1080, a plain copy 2.8 and a drawn one 3.6 (measured in the F-Zero port).
    rsxSetTransferImage(ctx, GCM_TRANSFER_LOCAL_TO_MAIN, smooth_off + SMOOTH_PICTURE, w * 4, 0, 0, offset, pitch, 0, 0,
                        w, h, 4);
    dev_barrier();
    copy_memory(0xFEED0001, 0xFEED0001, at + 16, smooth_off, 16, 1);
    flush();
    if (smooth_asked - smooth_logged >= 600) {
        smooth_logged = smooth_asked;
        smooth_log();
    }
    return true;
}

void dev_flush(void)
{
    flush();
}

void dev_finish(void)
{
    if (cap.on) {
        capture_break(&cap_stats.finish);
    }
    wait_label(LABEL_FENCE, dev_fence());
}

u32 dev_fence(void)
{
    rsxSetWriteBackendLabel(ctx, LABEL_FENCE, ++fence_value);
    flush();
    return fence_value;
}

bool dev_fence_passed(u32 value)
{
    return (s32) (*(volatile u32*) gcmGetLabelAddress(LABEL_FENCE) - value) >= 0;
}

void dev_fence_wait(u32 value)
{
    if (cap.on && (s32) (value - cap.fence) > 0) {
        capture_break(&cap_stats.finish);
        flush();
    }
    wait_label(LABEL_FENCE, value);
}

// The RSX's clock into slot 0-255 once it gets here. By hand: librsx's rsxSetTimeStamp sends a type that halts the RSX.
#define STAMP_BASE 8
void dev_stamp(u32 slot)
{
    if (ctx->current + 2 > ctx->end && rsxContextCallback(ctx, 2) != 0) {
        return;
    }
    ctx->current[0] = 1u << 18 | 0x1800;
    ctx->current[1] = 1u << 24 | (STAMP_BASE + slot) << 4;
    ctx->current += 2;
}

u64 dev_stamp_ns(u32 slot)
{
    return *(volatile u64*) &gcmGetReportDataAddress(STAMP_BASE + slot)->timer;
}

// A captured picture runs twice and after different ones: it sends all its state itself.
void dev_state_forget(void)
{
    sprite_last = samples_last = -1;
    line_last = 0;
    attr_valid = false;
    cull_cw_on = cull_ccw_on = false;
    rsxSetCullFaceEnable(ctx, GCM_FALSE);
    tex_dirty = true;
    zcull_off();
}

void* dev_stream_alloc(u32 size, u32* io)
{
    const u32 bytes = (size + (1u << 20) - 1) & ~((1u << 20) - 1);
    void* p = memalign(1u << 20, bytes);
    s32 r = p != NULL ? gcmMapMainMemory(p, bytes, io) : -1;

    ps3_log("rsxdev: %u KB for recorded pictures at %p: %d\n", bytes >> 10, p, r);
    if (r != 0) {
        free(p);
        return NULL;
    }
    return p;
}

void dev_capture_begin(u32* buffer, u32 io, u32 bytes)
{
    cap.main = *ctx;
    cap.begin = buffer;
    cap.io = io;
    cap.fence = fence_value;
    cap.ring = ring_value;
    ctx->begin = ctx->current = buffer;
    ctx->end = buffer + bytes / 4 - 8; // the return command
    cap.on = true;
}

bool dev_capturing(void)
{
    return cap.on;
}

u32 dev_capture_at(void)
{
    return (u32) (ctx->current - cap.begin);
}

u32 dev_capture_end(void)
{
    // Its second run, and the next picture's, start with what ZCull keeps now.
    zcull_renew();
    return cap.on ? capture_close() : 0;
}

void dev_capture_stats(DevCaptureStats* out)
{
    *out = cap_stats;
}

void dev_call(u32 io)
{
    put_call(io);
}

void dev_surface_copy(u32 from, u32 to, u32 w, u32 h)
{
    dev_barrier();
    rsxSetTransferImage(ctx, GCM_TRANSFER_LOCAL_TO_LOCAL, to, DEV_SURFACE_PITCH, 0, 0, from, DEV_SURFACE_PITCH, 0, 0, w,
                        h, 4);
    rsxSetWaitForIdle(ctx);
    dev_barrier();
    tex_dirty = true;
}

void dev_flips_ahead(bool on)
{
    flips_ahead = on ? 3 : 1;
    own_segments = on;
}

static bool init_display(void)
{
    videoState state;
    videoResolution res;
    videoConfiguration vc;
    int i;

    // The XMB's current mode: forcing another one can leave the TV without a picture.
    if (videoGetState(0, 0, &state) != 0 || videoGetResolution(state.displayMode.resolution, &res) != 0) {
        ps3_log("rsxdev: videoGetState failed\n");
        return false;
    }
    memset(&vc, 0, sizeof(vc));
    vc.resolution = state.displayMode.resolution;
    vc.format = VIDEO_BUFFER_FORMAT_XRGB;
    vc.aspect = state.displayMode.aspect;
    vc.pitch = DEV_SURFACE_PITCH;
    if (videoConfigure(0, &vc, NULL, 0) != 0) {
        ps3_log("rsxdev: videoConfigure failed (resolution %u)\n", (u32) vc.resolution);
        return false;
    }
    disp_w = res.width;
    disp_h = res.height;
    disp_aspect = state.displayMode.aspect;
    ps3_log("rsxdev: video %ux%u, aspect %u\n", disp_w, disp_h, disp_aspect);
    gcmSetFlipMode(GCM_FLIP_VSYNC);
    gcmSetFlipHandler(on_flip);
    for (i = 0; i < SURFACES_FIRST; i++) {
        if (!surface_add()) {
            return false;
        }
        surface_black((u32) i);
    }
    gcmSetFlip(ctx, 0);
    flush();
    gcmSetWaitFlip(ctx);
    flips_queued = 1;
    surfaces[0].flip = 1;
    ps3_log("rsxdev: %u surfaces, first flip queued\n", nsurfaces);
    dev_finish();
    ps3_log("rsxdev: init finished on the RSX\n");
    return true;
}

bool dev_init(void)
{
    host = memalign(1 << 20, HOST_SIZE);
    if (host == NULL || rsxInit(&ctx, CB_SIZE, HOST_SIZE, host) != 0 || ctx == NULL) {
        ps3_log("rsxdev: rsxInit failed\n");
        return false;
    }
    ring = host + CB_SIZE;
    rsxAddressToOffset(ring, &ring_off);
    hook_segments();
    ps3_log("rsxdev: rsxInit done, host %p, ring IO offset %08x\n", host, ring_off);
    return init_display();
}

void dev_set_present_programs(const u32 (*vp)[4], u32 vp_n, u32 vp_inputs, u32 vp_outputs, u32 fp_offset,
                              u32 fp_regs, u16 fp_texcoords, bool fp_half)
{
    memcpy(present_vp, vp, 16u * (vp_n < 8 ? vp_n : 8));
    present_vp_n = vp_n < 8 ? vp_n : 8;
    present_vp_in = vp_inputs;
    present_vp_out = vp_outputs;
    present_fp_off = fp_offset;
    present_fp_regs = fp_regs;
    present_fp_tc = fp_texcoords;
    present_fp_half = fp_half;
}

// Draws the quad of pixels x0-x1, y0-y1 of the display with texture t, through the present programs. False when
// the ring has no room.
static bool present_quad(float x0, float x1, float y0, float y1, const DevTexture* t, u32 location)
{
    typedef struct {
        float pos[4], tc[2];
    } Vertex;
    const float tu[4] = { 0, 1, 1, 0 }, tv[4] = { 0, 0, 1, 1 };
    float px[4], py[4];
    Vertex* v;
    u32 io;
    int i;

    v = dev_ring_alloc(4 * sizeof(Vertex), &io);
    if (v == NULL) {
        return false;
    }
    px[0] = px[3] = x0 / disp_w * 2.0f - 1.0f;
    px[1] = px[2] = x1 / disp_w * 2.0f - 1.0f;
    py[0] = py[1] = 1.0f - y0 / disp_h * 2.0f;
    py[2] = py[3] = 1.0f - y1 / disp_h * 2.0f;
    for (i = 0; i < 4; i++) {
        v[i].pos[0] = px[i];
        v[i].pos[1] = py[i];
        v[i].pos[2] = 0.5f;
        v[i].pos[3] = 1.0f;
        v[i].tc[0] = tu[i];
        v[i].tc[1] = tv[i];
    }
    texture_at(0, t, location);
    dev_attrib(0, io, sizeof(Vertex), 4, GCM_VERTEX_DATA_TYPE_F32);
    dev_attrib(8, io + 16, sizeof(Vertex), 2, GCM_VERTEX_DATA_TYPE_F32);
    dev_draw(GCM_TYPE_QUADS, 4);
    return true;
}

static void wait_flips(s32 left)
{
    uint64_t t0 = ps3_prof_now();
    u32 idle = 0;

    ps3_diag.gp_wait = 2;
    while ((s32) (flips_queued - flips_done) > left) {
        usleep(100);
        flips_check(&idle);
    }
    ps3_prof_lap(PROF_GP_FLIP, &t0);
    ps3_diag.gp_wait = 0;
}

// Two pictures in main memory, used in turn. overlay_flip: the last flip whose present reads each one.
static u8* overlay_mem;
static u32 overlay_off, overlay_size;
static u32 overlay_flip[2];
static int overlay_cur;

u32* dev_overlay_next(u32 w, u32 h, u32* half)
{
    static bool tried;
    static u32 fit;

    if (!tried) {
        u32 bytes;

        tried = true;
        // At 1080p three pixels a unit fill the screen from top to bottom, so it is two and a half.
        for (fit = disp_h >= 1080 ? 5 : disp_h / 360 * 2; fit > 2 && (w * fit / 2 > disp_w || h * fit / 2 > disp_h); fit--) {
        }
        fit = fit != 0 ? fit : 2;
        overlay_size = (w * fit / 2 * (h * fit / 2) * 4 + 127) & ~127u;
        // gcm maps whole megabytes.
        bytes = (2 * overlay_size + (1 << 20) - 1) & ~((1u << 20) - 1);
        ps3_log("rsxdev: the menu takes %u KB of main memory\n", bytes >> 10);
        overlay_mem = memalign(1 << 20, bytes);
        if (overlay_mem == NULL || gcmMapMainMemory(overlay_mem, bytes, &overlay_off) != 0) {
            ps3_log("rsxdev: no memory for the menu\n");
            free(overlay_mem);
            overlay_mem = NULL;
        }
    }
    if (overlay_mem == NULL || (s32) (flips_done - overlay_flip[overlay_cur ^ 1]) < 0) {
        return NULL;
    }
    overlay_cur ^= 1;
    *half = fit;
    return (u32*) (overlay_mem + (u32) overlay_cur * overlay_size);
}

static void present_overlay(const DevOverlay* o)
{
    DevTexture t;
    u32 x0, y0;

    if (o == NULL || o->pixels == NULL || o->w > disp_w || o->h > disp_h) {
        return;
    }
    overlay_flip[(const u8*) (uintptr_t) o->pixels != overlay_mem] = flips_queued + 1;
    memset(&t, 0, sizeof(t));
    t.offset = overlay_off + ((u32) (uintptr_t) o->pixels - (u32) (uintptr_t) overlay_mem);
    t.pitch = (u32) o->w * 4;
    t.width = o->w;
    t.height = o->h;
    t.levels = 1;
    t.wrap_s = t.wrap_t = DEV_WRAP_CLAMP;
    t.min_filter = t.mag_filter = DEV_FILTER_NEAREST;
    x0 = (disp_w - o->w) / 2;
    y0 = (disp_h - o->h) / 2;
    dev_blend(true, DEV_SRC_ALPHA, DEV_ONE_MINUS_SRC_ALPHA, DEV_EQ_ADD);
    present_quad((float) x0, (float) (x0 + o->w), (float) y0, (float) (y0 + o->h), &t, GCM_LOCATION_CELL);
    dev_blend(false, GCM_ONE, GCM_ZERO, GCM_FUNC_ADD);
}

static u32 present_stamp; // a slot plus 1, 0: none

void dev_present_stamp(u32 slot)
{
    present_stamp = slot + 1;
}

void dev_present(u32 src_offset, u32 src_pitch, u32 w, u32 h, bool wide, const DevOverlay* overlay)
{
    float tv_aspect = disp_aspect == VIDEO_ASPECT_16_9 ? 16.0f / 9.0f : 4.0f / 3.0f;
    float aspect = wide ? 16.0f / 9.0f : 4.0f / 3.0f;
    // A picture wider than the TV keeps the full width and loses height.
    float iw = aspect <= tv_aspect ? (float) disp_w * aspect / tv_aspect : (float) disp_w;
    float ih = aspect <= tv_aspect ? (float) disp_h : (float) disp_h * tv_aspect / aspect;
    float left = (float) (u32) (((float) disp_w - iw) / 2.0f), top = (float) (u32) (((float) disp_h - ih) / 2.0f);
    float scale[4] = { disp_w * 0.5f, disp_h * -0.5f, 0.5f, 0.0f };
    float offset[4] = { disp_w * 0.5f, disp_h * 0.5f, 0.5f, 0.0f };
    DevTexture t;
    // The picture itself, when it is what the screen needs. The menu goes over a copy: a game that stands still shows
    // the same picture again, and the menu may be another by then.
    const bool direct = surface_at(src_offset) >= 0 && src_pitch == DEV_SURFACE_PITCH && w == disp_w && h == disp_h &&
                        left == 0.0f && top == 0.0f && (overlay == NULL || overlay->pixels == NULL);
    static int was_direct = -1;
    u32 b, dst = src_offset;
    int i;

    wait_flips(flips_ahead);
    if (direct != was_direct) {
        was_direct = direct;
        ps3_log("rsxdev: the screen shows %s (%ux%u)\n",
                direct ? "the pictures themselves" : "copies of the pictures", w, h);
    }
    if (!direct) {
        dev_surface_take(&dst);
        dev_surface_give(dst);
    }
    b = (u32) surface_at(dst);
    // A recorded picture ran since the last command here: what it left set is not known.
    dev_state_forget();
    set_surface(GCM_SURFACE_A8R8G8B8, dst, DEV_SURFACE_PITCH, last_depth_offset, last_depth_pitch, disp_w, disp_h,
                false);
    rsxSetViewport(ctx, 0, 0, (u16) disp_w, (u16) disp_h, 0.0f, 1.0f, scale, offset);
    rsxSetScissor(ctx, 0, 0, (u16) disp_w, (u16) disp_h);
    rsxSetColorMask(ctx, GCM_COLOR_MASK_B | GCM_COLOR_MASK_G | GCM_COLOR_MASK_R | GCM_COLOR_MASK_A);
    // Only for the bars beside or above the picture.
    if (left > 0.0f || top > 0.0f) {
        rsxSetClearColor(ctx, 0xFF000000);
        rsxClearSurface(ctx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
    }
    dev_depth(false, GCM_NEVER + 7, false);
    dev_blend(false, GCM_ONE, GCM_ZERO, GCM_FUNC_ADD);
    dev_alpha_test(false, 0, 0);
    memset(&t, 0, sizeof(t));
    t.offset = src_offset;
    t.pitch = src_pitch;
    t.width = (u16) w;
    t.height = (u16) h;
    t.levels = 1;
    t.wrap_s = t.wrap_t = DEV_WRAP_CLAMP;
    t.min_filter = t.mag_filter = DEV_FILTER_LINEAR;
    // PSL1GHT drops draws after a flip unless the program, attributes and textures are bound again.
    for (i = 0; i < 16; i++) {
        dev_attrib(i, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32);
    }
    dev_vertex_program((const u32(*)[4]) present_vp, present_vp_n, DEV_VP_SLOTS, present_vp_in, present_vp_out,
                       1);
    dev_fragment_program(present_fp_off, present_fp_regs, present_fp_tc, 0, false, present_fp_half, false);
    if (!direct) {
        if (!present_quad(left, (float) disp_w - left, top, (float) disp_h - top, &t, GCM_LOCATION_RSX)) {
            return;
        }
        present_overlay(overlay);
    }
    if (present_stamp != 0) {
        dev_stamp(present_stamp - 1);
        present_stamp = 0;
    }
    // A flip before the last one is on the screen takes its place, and is counted once: the RSX waits for that one.
    // No such wait behind this flip: it would hold the GX draws. A buffer with a flip pending is not drawn.
    gcmSetWaitFlip(ctx);
    gcmSetFlip(ctx, display_buffer(b));
    // The flip runs gcm's state reset.
    attr_valid = false;
    zcull_off();
    flush();
    surfaces[b].flip = ++flips_queued;
    if (flips_queued <= 4) {
        ps3_log("rsxdev: present %u queued (buffer %u, source %08x %ux%u), %u flips done\n", flips_queued, b,
                src_offset, w, h, flips_done);
    }
    if (flips_queued % 1800 == 0) {
        dev_local_log("now");
    }
#ifdef PS3_DUMP_FRAMES
    if (flips_queued % PS3_DUMP_FRAMES == 0 && flips_queued <= 6 * PS3_DUMP_FRAMES) {
        dev_debug_dump("display", flips_queued, surfaces[b].mem, DEV_SURFACE_PITCH, disp_w, disp_h);
    }
#endif
}

#ifdef PS3_DUMP_FRAMES
void dev_debug_dump(const char* name, u32 n, const void* mem, u32 pitch, u32 w, u32 h)
{
    char path[128];
    FILE* f;
    u32 y;

    dev_finish();
    snprintf(path, sizeof(path), "/dev_hdd0/tmp/colosseum_%s_%u_%ux%u.raw", name, n, w, h);
    f = fopen(path, "wb");
    if (f == NULL) {
        ps3_log("rsxdev: cannot write %s\n", path);
        return;
    }
    for (y = 0; y < h; y++) {
        fwrite((const u8*) mem + y * pitch, 4, w, f);
    }
    fclose(f);
    ps3_log("rsxdev: wrote %s\n", path);
}
#endif
