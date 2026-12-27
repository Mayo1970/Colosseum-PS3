// The GP backend on the RSX: GX draws through generated vertex and fragment programs, GX textures, EFB copies and
// a virtual XFB (each display copy is an RSX surface, shown by gx_rsx_present).
#ifndef PS3_GX_BACKEND_H
#define PS3_GX_BACKEND_H

#include "gp.h"
#include "rsxdev.h"

// The EFB as the game sees it; the RSX's has more pixels at the larger sizes.
#define EFB_WIDTH 640
#define EFB_HEIGHT 528

// The RSX's pixels for the game's 640x480.
enum { GX_RSX_640X480, GX_RSX_1280X720, GX_RSX_1920X1080 };
// Antialiasing: MLAA on SPUs with the 3D a picture later, two samples a pixel, MLAA the RSX waits for, or FXAA.
enum { GX_RSX_AA_OFF, GX_RSX_AA_MLAA, GX_RSX_AA_MSAA, GX_RSX_AA_MLAA_NOW, GX_RSX_AA_FXAA };

const GpBackend* gx_rsx_backend(void);
// dev_init and the backend's RSX memory. Call before gp_init.
bool gx_rsx_init(void);
// Shows the display copy made to GameCube physical address xfb. The RSX belongs to the GP thread: call it only
// while that thread is idle (after gp_fifo_sync).
void gx_rsx_present(u32 xfb);
// Whether the system draws over the game (the XMB). Any thread; the presents read it.
void gx_rsx_set_overlay(bool on);

// Any thread. Each takes effect between two pictures.
void gx_rsx_set_size(int size);
// In-between pictures (twin_shared.h). 0: off; 1: on, but the game's frame interval is not theirs; 2: on.
void gx_rsx_set_twin(int on);
// VISetBlack: a picture that is copied must not show.
void gx_rsx_set_black(bool on);
void gx_rsx_set_aa(int aa);
void gx_rsx_set_aniso(int samples);
// The buttons in the menus: PlayStation's, or the GameCube's as on the disc.
void gx_rsx_set_icons(bool playstation);

// What the presents show besides the game: a picture over it (pixels NULL: none).
typedef struct GxRsxScreen {
    DevOverlay overlay;
} GxRsxScreen;
// fn fills a GxRsxScreen at each present, on the GP thread.
void gx_rsx_set_screen(void (*fn)(GxRsxScreen* out));

typedef struct GxRsxStats {
    u32 draws, vertices, dropped_draws, rsx_draws;
    u32 vertex_programs, fragment_programs, vp_loads;
    u32 textures, texture_uploads, efb_copies, xfb_copies, xfb_swaps, presents;
    u32 unsupported; // bit per feature the backend does not draw (see backend.c)
} GxRsxStats;
void gx_rsx_get_stats(GxRsxStats* out);

#endif
