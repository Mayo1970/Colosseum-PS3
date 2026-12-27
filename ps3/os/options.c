// The port's options. See options.h.
#include "options.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dolphin/os.h>

#include "../gx/backend.h"
#include "sys.h"

static const char* const resolutions[] = { "480p", "720p", "1080p" };
static const char* const off_on[] = { "Off", "On" };
static const char* const hud_sizes[] = { "Original", "2x smooth", "2x sharp" };
static const char* const smooth_ways[] = { "Off", "MLAA", "MSAA 2x", "MLAA now", "FXAA" };
static const char* const anisotropies[] = { "Off", "2x", "4x", "8x", "16x" };
static const char* const icon_sets[] = { "PlayStation", "GameCube" };
static const char* const framerates[] = { "30", "60" };
static const char* const field_models[] = { "Original", "Detailed" };
static const char* const outfits[] = { "Worldwide", "Japanese" };

const Ps3Option ps3_options[OPT_COUNT] = {
    [OPT_RESOLUTION] = { "resolution", "Resolution",
                         { "480p matches GameCube's.", "" }, resolutions, 3 },
    [OPT_WIDE] = { "widescreen", "Widescreen",
                   { "16:9: the 3D shows more at the", "sides. Menus keep their shape." }, off_on, 2 },
    [OPT_HUD] = { "hud", "Menus and text",
                  { "2x needs 1080p and 16:9: 2x2", "pixels a dot. 11 percent smaller." }, hud_sizes, 3 },
    [OPT_SMOOTH] = { "antialiasing", "Antialiasing",
                     { "FXAA: fastest, a little softer.", "MLAA shows the 3D 1 picture later." }, smooth_ways, 5 },
    [OPT_ANISO] = { "anisotropy", "Anisotropic",
                    { "Clearer ground in the distance.", "" }, anisotropies, 5 },
    [OPT_ICONS] = { "icons", "Button layout",
                    { "The buttons that menus and text", "show." }, icon_sets, 2 },
    [OPT_FRAMERATE] = { "framerate", "FPS",
                        { "Choose between 30 or 60 FPS.", "" }, framerates, 2 },
    [OPT_MODELS] = { "models", "Models",
                     { "Detailed uses higher poly models.", "Applies on room change." }, field_models, 2 },
    [OPT_OUTFIT] = { "outfit", "Rui's outfit",
                     { "Choose between Rui's Japanese or", "Worldwide outfit." }, outfits, 2 },
};

const char* const ps3_preset_names[PRESET_CUSTOM + 1] = { "Vanilla", "Quality", "Performance", "Custom" };

// The options that a preset sets, a value for each preset in the order of the enum. Performance has FXAA, because it is
// fast and leaves the RSX time for 60 frames/s.
static const struct {
    u8 option, value[PRESET_CUSTOM];
} presets[] = {
    { OPT_RESOLUTION, { GX_RSX_640X480, GX_RSX_1920X1080, GX_RSX_1280X720 } },
    { OPT_FRAMERATE, { 0, 0, 1 } },
    { OPT_WIDE, { 0, 1, 1 } },
    { OPT_HUD, { 0, 1, 0 } },
    { OPT_SMOOTH, { GX_RSX_AA_OFF, GX_RSX_AA_MLAA_NOW, GX_RSX_AA_FXAA } },
    { OPT_ANISO, { 0, 4, 4 } },
    { OPT_MODELS, { 0, 1, 1 } },
};
#define PRESET_OPTIONS (int) (sizeof(presets) / sizeof(presets[0]))

static volatile int value[OPT_COUNT];
static volatile bool unsaved;

static void apply(void)
{
    gx_rsx_set_size(value[OPT_RESOLUTION]);
    gx_rsx_set_aa(value[OPT_SMOOTH]);
    gx_rsx_set_aniso(1 << value[OPT_ANISO]);
    gx_rsx_set_icons(value[OPT_ICONS] == ICONS_PLAYSTATION);
}

void ps3_options_init(void)
{
    char text[256];
    bool any = ps3_sys_setting("options", text, sizeof(text));
    int i;

    for (i = 0; i < OPT_COUNT; i++) {
        const Ps3Option* o = &ps3_options[i];
        const char* p = any ? strstr(text, o->key) : NULL;
        int v = 0;

        if (p != NULL && p[strlen(o->key)] == '=') {
            v = atoi(p + strlen(o->key) + 1);
            v = v < 0 || v >= o->count ? 0 : v;
        } else if (any && i == OPT_MODELS) {
            v = 1; // saved by a version that always had the detailed models
        }
        value[i] = v;
        OSReport("option: %s %s\n", o->key, o->values[v]);
    }
    apply();
    OSReport("option: preset %s\n", ps3_preset_names[ps3_preset()]);
}

int ps3_preset(void)
{
    int p, i;

    for (p = 0; p < PRESET_CUSTOM; p++) {
        for (i = 0; i < PRESET_OPTIONS && value[presets[i].option] == presets[i].value[p]; i++) {
        }
        if (i == PRESET_OPTIONS) {
            break;
        }
    }
    return p;
}

void ps3_preset_set(int preset)
{
    int i;

    for (i = 0; i < PRESET_OPTIONS; i++) {
        value[presets[i].option] = presets[i].value[preset];
    }
    OSReport("option: preset %s\n", ps3_preset_names[preset]);
    apply();
}

int ps3_option(int option)
{
    return value[option];
}

void ps3_option_set(int option, int v)
{
    value[option] = v;
    OSReport("option: %s %s\n", ps3_options[option].key, ps3_options[option].values[v]);
    apply();
}

void ps3_options_save(void)
{
    unsaved = true;
}

void ps3_options_write(void)
{
    char text[256];
    int i, n = 0;

    if (!unsaved) {
        return;
    }
    unsaved = false;
    for (i = 0; i < OPT_COUNT; i++) {
        n += snprintf(text + n, sizeof(text) - (size_t) n, "%s%s=%d", i != 0 ? " " : "", ps3_options[i].key, value[i]);
    }
    if (!ps3_sys_setting_write("options", text)) {
        OSReport("option: the settings could not be written\n");
    }
}
