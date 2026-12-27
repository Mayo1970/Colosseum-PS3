// The port's own options: SELECT opens their menu (pad/menu.c), and options.txt beside the program keeps them.
#ifndef PS3_OS_OPTIONS_H
#define PS3_OS_OPTIONS_H

enum {
    // Beside each option: the function or the file that puts it into effect.
    OPT_RESOLUTION, // gx_rsx_set_size
    OPT_FRAMERATE,  // game/tasks.c
    OPT_WIDE,       // game/screen.c
    OPT_HUD,        // game/screen.c
    OPT_SMOOTH,     // gx_rsx_set_aa
    OPT_ANISO,      // gx_rsx_set_aniso
    OPT_MODELS,     // game/models.c
    OPT_ICONS,      // gx_rsx_set_icons, game/buttons.c
    OPT_OUTFIT,     // game/models.c
    OPT_COUNT
};

typedef struct Ps3Option {
    const char* key;
    const char* label;
    const char* help[2]; // lines of at most 35 characters
    const char* const* values;
    int count;           // of values; the first is the default (but see ps3_options_init for OPT_MODELS)
} Ps3Option;

extern const Ps3Option ps3_options[OPT_COUNT];

// The values of OPT_ICONS.
enum { ICONS_PLAYSTATION, ICONS_GAMECUBE };
// The values of OPT_OUTFIT.
enum { OUTFIT_WORLDWIDE, OUTFIT_JAPANESE };

// Presets for the picture options. PRESET_CUSTOM: the options are not as in any of the others.
enum { PRESET_VANILLA, PRESET_QUALITY, PRESET_PERFORMANCE, PRESET_CUSTOM };
extern const char* const ps3_preset_names[PRESET_CUSTOM + 1];
int ps3_preset(void);
void ps3_preset_set(int preset); // not PRESET_CUSTOM

// Reads the saved options and puts them into effect. One that is missing or wrong gets its first value, except that
// OPT_MODELS gets the detailed ones when the settings were saved without it.
void ps3_options_init(void);
// The value's index. Any thread.
int ps3_option(int option);
void ps3_option_set(int option, int value);
// Asks for the options to be saved. ps3_options_write does it, on a thread that may wait for the disk.
void ps3_options_save(void);
void ps3_options_write(void);

#endif
