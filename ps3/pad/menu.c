// The options' menu. PADRead runs it. A thread with a lower priority than the game draws it as a picture, which the
// presents show over the game, so neither the game nor the GP thread waits for a drawing.
#include "menu.h"

#include <stdio.h>
#include <string.h>

#include <dolphin/os.h>

#include "../game/import.h"
#include "../gx/backend.h"
#include "../os/options.h"
#include "../os/sync.h"
#include "look.h"

// In units of the picture (look.h).
#define ROWS_Y 47
#define LINE_H 20
#define LABEL_X 44
#define VALUE_X 326
#define PRESET_W 148
#define ARROW_X 84
#define TITLE_X 28
#define HELP_Y 282
#define KEYS_X 204
#define STICK_DIR 48 // of a PADStatus: a stick beyond this is a direction

#define COLOR_HELP 0xE4ECECu
#define COLOR_REFUSED 0xFF8070u

// The rows of the first page: the preset, the options, the way to the second page (the files of USRDIR/pkm).
enum { ROW_PRESET, ROW_OPTIONS, ROW_IMPORT = ROW_OPTIONS + OPT_COUNT, ROW_COUNT };
#define FILE_ROWS 11
#define FILE_CHARS 34

enum { DIR_UP = 1, DIR_DOWN = 2, DIR_LEFT = 4, DIR_RIGHT = 8 };

// The picture that the thread draws (dev_overlay_next), and the pixels of two of its units.
static u32* pixels;
static u32 half;

static volatile bool open;
static volatile int cursor;
static volatile bool files;
static volatile int file_cursor;
// serial goes up when the menu's picture has to change. asked is that of the last picture the GP thread asked for,
// finished that of the last one drawn.
static volatile u32 serial = 1;
static volatile u32 asked, finished;
// serial at the last opening. An older picture shows the menu before that, so it stays hidden.
static volatile u32 opened;
static u16 held;
static u8 dirs;
// The buttons held when the menu closed: the game sees each of them again only after its release.
static u16 closing;
static bool changed;

static void draw_bottom(const char* help0, const char* help1, u32 rgb, const char* act, const char* leave)
{
    const bool gamecube = ps3_option(OPT_ICONS) == ICONS_GAMECUBE;
    float x = look_key(KEYS_X, act == NULL ? KEY_TURN : gamecube ? KEY_A : KEY_CROSS, act == NULL ? "Change" : act);

    // SELECT and B both close the options; B is the one that a GameCube pad has.
    look_key(x, gamecube ? KEY_B : files ? KEY_CIRCLE : KEY_SELECT, leave);
    look_text(LOOK_SMALL, TITLE_X, HELP_Y, help0, rgb);
    look_text(LOOK_SMALL, TITLE_X, HELP_Y + 16, help1, rgb);
}

static void draw_value(int y, int row, bool at)
{
    static const u32 colors[PRESET_CUSTOM + 1] = { 0x808890, 0x3C78D8, 0xC83028, 0x8A50C0 };

    if (row == ROW_PRESET) {
        const int p = ps3_preset();

        look_label(VALUE_X - PRESET_W / 2, y, PRESET_W, colors[p], ps3_preset_names[p]);
    } else {
        look_text_middle(LOOK_LARGE, VALUE_X, y, ps3_options[row - ROW_OPTIONS].values[ps3_option(row - ROW_OPTIONS)],
                         at ? LOOK_YELLOW : LOOK_WHITE);
    }
    if (at) {
        look_arrow(VALUE_X - ARROW_X, y, -1);
        look_arrow(VALUE_X + ARROW_X, y, 1);
    }
}

static void draw_options(int y)
{
    static const char* const preset_help[2] = { "Choose your graphics presets.", "" };
    static const char* const import_help[2] = { "One of your .pk3, .ck3 or .xk3", "files, into Box 1, slot 1." };
    const int at = cursor;
    const char* const* help = at == ROW_PRESET ? preset_help : at == ROW_IMPORT ? import_help
                                                                               : ps3_options[at - ROW_OPTIONS].help;
    int r;

    for (r = 0; r < ROW_COUNT; r++, y += LINE_H) {
        if (r == at) {
            look_cursor(y);
        }
        look_text(LOOK_LARGE, LABEL_X, y,
                  r == ROW_PRESET   ? "Preset"
                  : r == ROW_IMPORT ? "Import a Pokemon"
                                    : ps3_options[r - ROW_OPTIONS].label,
                  LOOK_WHITE);
        if (r != ROW_IMPORT) {
            draw_value(y, r, r == at);
        }
    }
    draw_bottom(help[0], help[1], COLOR_HELP, at == ROW_IMPORT ? "Open" : NULL, "Close");
}

static void file_name(int i, char name[FILE_CHARS + 1])
{
    const char* from = ps3_import_name(i);
    int n = 0;

    // look.h has only ASCII letters: any other UTF-8 character becomes one '?'.
    for (; *from != '\0' && n < FILE_CHARS; from++) {
        if ((*from & 0xC0) != 0x80) {
            name[n++] = (*from & 0x80) ? '?' : *from;
        }
    }
    name[n] = '\0';
}

// The large letters, unless a name in the list is too long for them.
static int files_font(int count)
{
    char name[FILE_CHARS + 1];
    int i;

    for (i = 0; i < count; i++) {
        file_name(i, name);
        if (!look_fits(LOOK_LARGE, LABEL_X, name)) {
            return LOOK_SMALL;
        }
    }
    return LOOK_LARGE;
}

static void draw_files(int y)
{
    const int state = ps3_import_state(), count = ps3_import_count(), at = file_cursor;
    const int font = files_font(count);
    const char *help0 = ps3_import_text(0), *help1 = ps3_import_text(1);
    u32 rgb = COLOR_HELP;
    int r = at - FILE_ROWS / 2, end;

    r = r > count - FILE_ROWS ? count - FILE_ROWS : r;
    r = r < 0 ? 0 : r;
    for (end = r + FILE_ROWS; r < end && r < count; r++, y += LINE_H) {
        char name[FILE_CHARS + 1];

        file_name(r, name);
        if (r == at) {
            look_cursor(y);
        }
        look_text(font, LABEL_X, font == LOOK_SMALL ? y + 4 : y, name, LOOK_WHITE);
    }
    if (state == IMPORT_LISTING) {
        help0 = "Reading the folder...";
        help1 = "";
    } else if (state == IMPORT_CHECKING) {
        help0 = "Checking...";
        help1 = "";
    } else if (state == IMPORT_LIST) {
        help0 = count == 0 ? "No files. Put .pk3, .ck3 or .xk3" : "Takes the place of the Pokemon in";
        help1 = count == 0 ? "files in USRDIR/pkm." : "Box 1, slot 1.";
    } else {
        rgb = state == IMPORT_DONE ? LOOK_YELLOW : COLOR_REFUSED;
    }
    draw_bottom(help0, help1, rgb, "Take it", "Back");
}

static void draw_menu(void)
{
    look_begin(pixels, (int) half);
    look_text(LOOK_LARGE, TITLE_X, 13, files ? "IMPORT" : "EXTRA OPTIONS", LOOK_WHITE);
    if (files) {
        draw_files(ROWS_Y);
    } else {
        draw_options(ROWS_Y);
    }
}

static void draw_asked(void)
{
    static u32 most;
    const OSTime from = OSGetTime();
    u32 us;

    draw_menu();
    us = (u32) OSTicksToMicroseconds(OSGetTime() - from);
    if (us > most || asked == 1) {
        most = us;
        OSReport("menu: picture %u took %u us\n", asked, us);
    }
    __sync_synchronize();
    finished = asked;
}

static void draw_main(void* arg)
{
    (void) arg;
    ps_thread_set_priority(THREAD_BELOW_GAME);
    draw_asked();
}

// The GP thread, at each present. The first picture is made before the menu opens, because look_begin takes the longest
// then: it makes the empty window.
static void screen(GxRsxScreen* out)
{
    static u32* shown;
    static u32 shown_serial;
    const u32 s = serial;

    if (finished == asked && shown_serial != asked) {
        __sync_synchronize();
        shown = pixels;
        shown_serial = asked;
    }
    if (shown_serial == asked && s != asked && (open || asked == 0)) {
        u32* next = dev_overlay_next(LOOK_W, LOOK_H, &half);

        if (next != NULL) {
            pixels = next;
            asked = s;
            __sync_synchronize();
            if (ps_thread_start(draw_main, NULL, "menu") != 0) {
                draw_asked();
            }
        }
    }
    if (open && shown != NULL && (s32) (shown_serial - opened) >= 0) {
        out->overlay.pixels = shown;
        out->overlay.w = (u16) (LOOK_W * half / 2);
        out->overlay.h = (u16) (LOOK_H * half / 2);
    }
}

void ps3_menu_init(void)
{
    gx_rsx_set_screen(screen);
}

static void change(int row, int step)
{
    if (row == ROW_PRESET) {
        const int p = ps3_preset();

        // Nobody can choose PRESET_CUSTOM. From it, right goes to the first preset and left to the last.
        ps3_preset_set(p == PRESET_CUSTOM ? (step > 0 ? 0 : PRESET_CUSTOM - 1) : (p + step + PRESET_CUSTOM) % PRESET_CUSTOM);
    } else {
        const int option = row - ROW_OPTIONS, count = ps3_options[option].count;

        ps3_option_set(option, (ps3_option(option) + step + count) % count);
    }
    changed = true;
}

static void navigate(u16 down, u8 dir)
{
    const int at = cursor;

    if (dir & DIR_UP) {
        cursor = (at + ROW_COUNT - 1) % ROW_COUNT;
    } else if (dir & DIR_DOWN) {
        cursor = (at + 1) % ROW_COUNT;
    } else if (at == ROW_IMPORT && (down & PAD_BUTTON_A)) {
        ps3_import_open();
        file_cursor = 0;
        files = true;
    } else if (at != ROW_IMPORT && (dir & DIR_LEFT)) {
        change(at, -1);
    } else if (at != ROW_IMPORT && ((dir & DIR_RIGHT) || (down & PAD_BUTTON_A))) {
        change(at, 1);
    } else {
        return;
    }
    serial++;
}

static void navigate_files(u16 down, u8 dir)
{
    const int count = ps3_import_count();

    if (down & (PAD_BUTTON_B | PAD_BUTTON_X)) {
        files = false;
    } else if (count == 0) {
        return;
    } else if (dir & DIR_UP) {
        file_cursor = (file_cursor + count - 1) % count;
    } else if (dir & DIR_DOWN) {
        file_cursor = (file_cursor + 1) % count;
    } else if (down & PAD_BUTTON_A) {
        ps3_import_pick(file_cursor);
    } else {
        return;
    }
    serial++;
}

static u8 stick_dirs(const PADStatus* s)
{
    u8 d = 0;

    d |= ((s->button & PAD_BUTTON_UP) || s->stickY > STICK_DIR) ? DIR_UP : 0;
    d |= ((s->button & PAD_BUTTON_DOWN) || s->stickY < -STICK_DIR) ? DIR_DOWN : 0;
    d |= ((s->button & PAD_BUTTON_LEFT) || s->stickX < -STICK_DIR) ? DIR_LEFT : 0;
    d |= ((s->button & PAD_BUTTON_RIGHT) || s->stickX > STICK_DIR) ? DIR_RIGHT : 0;
    return d;
}

void ps3_menu_pad(PADStatus status[PAD_MAX_CONTROLLERS], bool select)
{
    u16 now = 0, down;
    u8 dir = 0, dir_down;
    bool answered;
    int c;

    for (c = 0; c < PAD_MAX_CONTROLLERS; c++) {
        if (status[c].err == PAD_ERR_NONE) {
            now |= status[c].button;
            dir |= stick_dirs(&status[c]);
        }
    }
    down = now & ~held;
    dir_down = dir & ~dirs;
    held = now;
    dirs = dir;
    // GameCube pads have no SELECT.
    if ((now & PAD_TRIGGER_Z) && (down & PAD_BUTTON_START)) {
        select = true;
    }
    ps3_import_poll(&answered);
    if (answered) {
        serial++;
    }
    if (!open) {
        if (select) {
            files = false;
            opened = ++serial;
            open = true;
        }
    } else if (files && !select && !(down & PAD_BUTTON_START)) {
        navigate_files(down, dir_down);
    } else if (select || (down & (PAD_BUTTON_START | PAD_BUTTON_B | PAD_BUTTON_X))) {
        open = false;
        closing = now;
        if (changed) {
            changed = false;
            ps3_options_save();
        }
    } else {
        navigate(down, dir_down);
    }
    closing &= now;
    for (c = 0; c < PAD_MAX_CONTROLLERS; c++) {
        if (open) {
            s8 err = status[c].err;

            memset(&status[c], 0, sizeof(status[c]));
            status[c].err = err;
        } else {
            status[c].button &= ~closing;
        }
    }
}
