// The RSX as the GX backend uses it. rsxdev_cell.c drives the RSX through PSL1GHT; tests/rsxdev_soft.c draws the
// same calls in software. stdint types only: PSL1GHT's and the SDK's u64 differ, so their headers never meet.
#ifndef PS3_GX_RSXDEV_H
#define PS3_GX_RSXDEV_H

#include <stdbool.h>
#include <stdint.h>

// GCM values the backend passes through.
#define DEV_PRIM_POINTS 1
#define DEV_PRIM_LINES 2
#define DEV_PRIM_LINE_STRIP 4
#define DEV_PRIM_TRIANGLES 5
#define DEV_PRIM_TRIANGLE_STRIP 6
#define DEV_PRIM_TRIANGLE_FAN 7
#define DEV_PRIM_QUADS 8
#define DEV_FUNC_NEVER 0x0200 // + GX compare function 0-7
#define DEV_ZERO 0
#define DEV_ONE 1
#define DEV_SRC_COLOR 0x0300
#define DEV_ONE_MINUS_SRC_COLOR 0x0301
#define DEV_SRC_ALPHA 0x0302
#define DEV_ONE_MINUS_SRC_ALPHA 0x0303
#define DEV_DST_ALPHA 0x0304
#define DEV_ONE_MINUS_DST_ALPHA 0x0305
#define DEV_DST_COLOR 0x0306
#define DEV_ONE_MINUS_DST_COLOR 0x0307
#define DEV_EQ_ADD 0x8006
#define DEV_EQ_REVERSE_SUBTRACT 0x800B
#define DEV_WRAP_REPEAT 1
#define DEV_WRAP_MIRROR 2
#define DEV_WRAP_CLAMP 3
#define DEV_FILTER_NEAREST 1
#define DEV_FILTER_LINEAR 2
#define DEV_FILTER_NEAREST_MIP_NEAREST 3
#define DEV_FILTER_LINEAR_MIP_NEAREST 4
#define DEV_FILTER_NEAREST_MIP_LINEAR 5
#define DEV_FILTER_LINEAR_MIP_LINEAR 6
// Vertex program slots for the backend; the present pass loads its program into the 8 after them (512 in all).
#define DEV_VP_SLOTS 504
// A vertex or index offset with this bit is in local memory; without it, an IO offset (the vertex ring).
#define DEV_LOCAL 0x80000000u

typedef struct DevTarget {
    uint32_t color_offset, color_pitch;
    uint32_t depth_offset, depth_pitch; // depth_pitch 0: no depth buffer
    uint16_t width, height;
    uint16_t samples; // 2: two in each pixel, side by side in memory; else one
} DevTarget;

// A texture in local memory. A8R8G8B8: linear (pitch bytes per row, one level) or swizzled (power-of-two sides, the
// levels one after the other). DXT1: as swizzled, with its blocks in rows.
typedef struct DevTexture {
    uint32_t offset, pitch;
    uint16_t width, height;
    uint8_t levels, swizzled, dxt1;
    uint8_t wrap_s, wrap_t, min_filter, mag_filter;
    uint16_t min_lod, max_lod; // 4.8 fixed point
    int16_t lod_bias;         // 4.8 fixed point, signed
    uint8_t aniso;            // at most this many samples along the slope, 0 or 1: none
} DevTexture;

bool dev_init(void);
void* dev_local_alloc(uint32_t align, uint32_t size, uint32_t* offset);
void dev_local_free(void* ptr);
// The same from the end of the memory, for what may stay long: the EFB's copies.
void* dev_local_alloc_top(uint32_t align, uint32_t size, uint32_t* offset);
// For fragment programs, which stay: in one place, not between the textures.
void* dev_program_alloc(uint32_t size, uint32_t* offset);
void dev_program_free(void* ptr);
// Logs how full the RSX's memory is.
void dev_local_log(const char* when);
// Memory for a target of this pitch, tiled where the RSX has the pitch, depths and two samples compressed: the PPE must
// not read it. The RSX should write only the first used bytes (the log has more). dev_target_free waits for the RSX.
void* dev_target_alloc(uint32_t size, uint32_t used, uint32_t pitch, bool depth, uint32_t samples, uint32_t* offset);
void dev_target_free(void* ptr, uint32_t offset);
// The RSX's coarse depth test on this depth buffer, with one or two samples a pixel. w 0: none. Waits for the RSX.
void dev_zcull(uint32_t offset, uint32_t w, uint32_t h, uint32_t samples);
// The smallest pitch of a tiled target whose lines have these bytes.
uint32_t dev_target_pitch(uint32_t bytes);
// The full-size pictures, all from one pool: what the game draws into, its finished ones and what the screen shows.
#define DEV_SURFACE_PITCH 8192
#define DEV_SURFACE_LINES 1296 // the tallest display copy at the largest size (backend.c)
// One that nobody holds and that the screen neither shows nor is about to. It may wait for the screen.
void* dev_surface_take(uint32_t* offset);
// The holder is done with it. The screen may still show it.
void dev_surface_give(uint32_t offset);
// Black screens and the RSX's memory as the program found it, before the program ends.
void dev_shutdown(void);
// Sequential stores into local memory (write-combined on the PS3); size a multiple of 4.
void dev_write_local(void* dst, const void* src, uint32_t size);
// The RSX copies lines of pitch bytes from the ring at io_offset to local memory: after the draws so
// far, before the later ones.
void dev_copy_local(uint32_t offset, uint32_t io_offset, uint32_t pitch, uint32_t lines);
// As dev_copy_local, for size bytes of vertices and indices (at most 8 MB).
void dev_copy_vertices(uint32_t offset, uint32_t io_offset, uint32_t size);
// The vertex ring in main memory the RSX reads. Returns NULL when size does not fit; may wait for the RSX.
void* dev_ring_alloc(uint32_t size, uint32_t* io_offset);
// The free ring space up to the end of its segment, at least min bytes, 16-byte aligned; it may wait for the RSX.
// dev_ring_commit then keeps the first size bytes. No other ring call between the two.
void* dev_ring_reserve(uint32_t min, uint32_t* avail, uint32_t* io_offset);
void dev_ring_commit(uint32_t size);

void dev_target(const DevTarget* t);
void dev_viewport(const float scale[4], const float offset[4]);
void dev_scissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h);
void dev_depth(bool test, uint32_t func, bool write);
// Moves later polygons by units of the smallest depth step (negative: nearer); 0 turns the offset off.
void dev_depth_bias(float units);
void dev_blend(bool enable, uint16_t src, uint16_t dst, uint16_t eq);
void dev_alpha_test(bool enable, uint32_t func, uint8_t ref);
void dev_color_mask(bool rgb, bool alpha);
// cull_cw: cull the primitives that are clockwise on the screen; cull_ccw the others.
void dev_cull(bool cull_cw, bool cull_ccw);
void dev_point_size(float size);
// Points as sprites: texcoord 9 is the coordinate across the point, (0, 0) at the upper left.
void dev_point_sprite(bool on);
void dev_line_width(float width);
// Runs the n instructions at program slot start; ucode loads them there first, NULL means they are there.
// regs: temps used.
void dev_vertex_program(const uint32_t (*ucode)[4], uint32_t n, uint32_t start, uint32_t input_mask,
                        uint32_t output_mask, uint32_t regs);
void dev_vp_constants(uint32_t first, uint32_t count, const float* v);
// texcoords4: texcoords read with more than two components. depth: the program writes the depth in R1.z. half: its
// colour is in H0, not R0. kill: it drops fragments.
void dev_fragment_program(uint32_t offset, uint32_t regs, uint16_t texcoords, uint16_t texcoords4, bool depth,
                          bool half, bool kill);
// NULL disables the unit.
void dev_texture(int unit, const DevTexture* t);
// An attribute at offset (IO, or local with DEV_LOCAL); count 0 disables it.
void dev_attrib(int slot, uint32_t offset, uint32_t stride, uint32_t count, uint32_t type);
// The RSX's format word of an attribute (NV40 VTXFMT), as dev_attrib's arguments make it.
static inline uint32_t dev_attrib_format(uint32_t stride, uint32_t count, uint32_t type)
{
    return (stride & 0xFF) << 8 | (count & 0xFF) << 4 | (type & 0xFF);
}
// All 16 attributes: slot i of enabled at base + offset[i] with format[i], the others off. Only the slots that
// changed since the last call go to the RSX; dev_attrib and a present make it send all of them again.
void dev_attribs(const uint32_t format[16], const uint32_t offset[16], uint32_t base, uint32_t enabled);

// For the devices' dev_attribs. Slot i's offset word: the location in bit 31 (1 main memory), the inverse of DEV_LOCAL.
static inline uint32_t dev_attribs_offset(const uint32_t offset[16], uint32_t base, uint32_t enabled, uint32_t i)
{
    return ((enabled >> i) & 1) ? (base + offset[i]) ^ DEV_LOCAL : DEV_LOCAL;
}

// The slots [*f0, *f1) whose format and [*o0, *o1) whose offset word differ from the shadow (all of them when !valid),
// which takes the new words. Shared, so the host check covers the console device's ranges.
static inline void dev_attribs_diff(const uint32_t format[16], const uint32_t offset[16], uint32_t base,
                                    uint32_t enabled, bool valid, uint32_t shadow_format[16],
                                    uint32_t shadow_offset[16], uint32_t* f0, uint32_t* f1, uint32_t* o0, uint32_t* o1)
{
    uint32_t i;

    *f0 = *o0 = 16;
    *f1 = *o1 = 0;
    for (i = 0; i < 16; i++) {
        uint32_t o = dev_attribs_offset(offset, base, enabled, i);

        if (!valid || format[i] != shadow_format[i]) {
            *f0 = i < *f0 ? i : *f0;
            *f1 = i + 1;
            shadow_format[i] = format[i];
        }
        if (!valid || o != shadow_offset[i]) {
            *o0 = i < *o0 ? i : *o0;
            *o1 = i + 1;
            shadow_offset[i] = o;
        }
    }
}

void dev_draw(uint32_t prim, uint32_t count);
// count u16 indices at offset (IO, or local with DEV_LOCAL), into the vertices of the bound attributes.
void dev_draw_indexed(uint32_t prim, uint32_t offset, uint32_t count);
// Clears the scissor rectangle of the target.
void dev_clear(bool color, bool alpha, bool depth, uint32_t argb, uint32_t z24);
// Later draws wait until the RSX has finished all earlier work (render to texture, then sample it).
void dev_barrier(void);
// fn runs before each move of the RSX's PUT, the command buffer segments' too, after which the RSX reads what is
// queued (vx_drain). It must not send RSX commands.
void dev_set_flush_hook(void (*fn)(void));
// For a picture that runs twice (dev_capture_begin): its number and the ring's copy of it; the in-between one has the
// number before, 16 bytes before. It smooths the surface that dev_smooth_to names. NULL: runs once.
typedef struct DevSmoothPair {
    uint32_t number, io;
} DevSmoothPair;
void dev_smooth_to(uint32_t number, void* mem);
// Antialiasing on SPUs: takes the w x h surface at mem (local memory at offset) as the draws so far leave it, and the
// SPUs write its changed pixels back, for at most limit_us. False when they cannot; nothing is queued then.
bool dev_smooth(void* mem, uint32_t offset, uint32_t pitch, uint32_t w, uint32_t h, uint32_t limit_us,
                DevSmoothPair* pair);
// The RSX waits until the SPUs are done with the last dev_smooth.
void dev_smooth_wait(void);
void dev_flush(void);
// Waits until the RSX has run everything queued so far.
void dev_finish(void);
// A point in the commands, and the wait until the RSX has run everything before it.
uint32_t dev_fence(void);
void dev_fence_wait(uint32_t fence);
bool dev_fence_passed(uint32_t fence);

// Commands from begin to end go to buffer (dev_stream_alloc) for dev_call, which may run them more than once. A wait
// for them in between, or too many, ends it early: they are called then, and end returns 0; else their words.
void* dev_stream_alloc(uint32_t size, uint32_t* io);
void dev_capture_begin(uint32_t* buffer, uint32_t io, uint32_t bytes);
bool dev_capturing(void);
uint32_t dev_capture_at(void);
uint32_t dev_capture_end(void);
void dev_call(uint32_t io);
typedef struct DevCaptureStats {
    uint32_t full, ring, finish; // ended early: too many commands, vertices for the whole ring, a wait
} DevCaptureStats;
void dev_capture_stats(DevCaptureStats* out);
// The next calls send all their state again.
void dev_state_forget(void);
// Copies a surface to another one.
void dev_surface_copy(uint32_t from, uint32_t to, uint32_t w, uint32_t h);
// The next present's stamp, once its picture is drawn and before the RSX waits for the flip.
void dev_present_stamp(uint32_t slot);
// Two presents may follow each other at once.
void dev_flips_ahead(bool on);
// The RSX's time in ns when it got to dev_stamp(slot), once a fence behind it has passed.
void dev_stamp(uint32_t slot);
uint64_t dev_stamp_ns(uint32_t slot);
// The present pass's programs: position and texcoord 0 as they are, the texel as it is (the backend builds them).
void dev_set_present_programs(const uint32_t (*vp)[4], uint32_t vp_n, uint32_t vp_inputs, uint32_t vp_outputs,
                              uint32_t fp_offset, uint32_t fp_regs, uint16_t fp_texcoords, bool fp_half);
// A picture over the presented one, centred, a pixel for each of the display's: A8R8G8B8 pixels from dev_overlay_next.
typedef const uint32_t* DevPixels __attribute__((mode(SI))); // 4 bytes with and without tools/ptr32
typedef struct DevOverlay {
    DevPixels pixels;
    uint16_t w, h;
} DevOverlay;
// The pixels for the next overlay, main memory that the RSX reads: w x h times *half / 2, which fits the display (5 at
// 1080p, 4 at 720p). w is a multiple of 32, h of 2, the same at each call. NULL without memory, or while the
// RSX may read it: ask again at the next present.
uint32_t* dev_overlay_next(uint32_t w, uint32_t h, uint32_t* half);
// Shows the A8R8G8B8 rectangle at local src at 4:3 (16:9 when wide), with overlay over it (NULL or no pixels: none),
// and flips. A surface with the screen's size and shape is shown itself; others are drawn into a surface.
void dev_present(uint32_t src_offset, uint32_t src_pitch, uint32_t w, uint32_t h, bool wide,
                 const DevOverlay* overlay);
// fn runs on each vertical blank of the display, on a system thread. Call after dev_init.
void dev_set_vblank(void (*fn)(void));
// The flips, the RSX's GET and PUT and the fence labels, as text (step 3 diagnostics).
void dev_debug_state(char* buf, unsigned size);
// Logs the 512 bytes of commands before GET once, when GET has not moved since the last call and differs from PUT.
// Returns true on that call.
bool dev_debug_dump_stall(void);
#ifdef PS3_DUMP_FRAMES
// RPCS3 builds only: waits for the RSX, then writes the w x h pixels at mem to /dev_hdd0/tmp as raw XRGB.
void dev_debug_dump(const char* name, uint32_t n, const void* mem, uint32_t pitch, uint32_t w, uint32_t h);
#endif
#if defined(GX_ATTRIB_CHECK) || defined(GX_STATE_CHECK)
// Host check builds (tests/rsxdev_soft.c): the attribute format and offset registers as the commands left them
// (location in bit 31, 1 main memory), and the raster state as bytes (at most size; returns the length).
void dev_debug_attribs(uint32_t format[16], uint32_t offset[16]);
uint32_t dev_debug_raster(void* out, uint32_t size);
#endif

#endif
