// See import.h. A thread reads the files and checks them (legal.h); only the game's thread writes the box.
#include "import.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <dolphin/os.h>

#include "../os/sync.h"
#include "legal.h"

#define PKM_DIR "/dev_hdd0/game/PKMC00001/USRDIR/pkm"
#define MAX_FILES 512
#define NAME_SIZE 96
#define RECORD_SIZE 0x138
#define BOX_HEADER 0x14
#define SAVE_PARTY 2
#define SAVE_BOXES 3

extern void* savedataGetStatus(u8* work, u16 section);
extern void* heroBiosGetPokemonPtr(void* party, u16 index);
extern void pokemonInit(void* pokemon);
extern u8 pokemonCheckValid(void* pokemon);
extern void pokemonSetOnZukanFlag(void* pokemon, u8 caught);

// Set while the game's own box screen is open (fixes.txt). It holds copies of what it shows, so the box must not change.
volatile int ps3_box_screen;

static char names[MAX_FILES][NAME_SIZE];
static int count;
static int picked;
static u8 record[RECORD_SIZE];
static char lines[2][LEGAL_TEXT];

static volatile int state = IMPORT_LISTING;
// How the thread ended, -1 until then. ps3_import_poll takes it on the game's thread, which then fills the box.
static volatile int answer = -1;
static volatile bool running;

static int by_name(const void* a, const void* b)
{
    return strcasecmp(a, b);
}

static void list_main(void* arg)
{
    DIR* d;
    struct dirent* e;

    (void) arg;
    mkdir(PKM_DIR, 0777);
    count = 0;
    d = opendir(PKM_DIR);
    while (d != NULL && count < MAX_FILES && (e = readdir(d)) != NULL) {
        const char* dot = strrchr(e->d_name, '.');

        if (dot != NULL && strlen(e->d_name) < NAME_SIZE && e->d_name[0] != '.'
            && (strcasecmp(dot, ".pk3") == 0 || strcasecmp(dot, ".ck3") == 0 || strcasecmp(dot, ".xk3") == 0)) {
            strcpy(names[count++], e->d_name);
        }
    }
    if (d != NULL) {
        closedir(d);
    }
    qsort(names, (size_t) count, NAME_SIZE, by_name);
    OSReport("import: %d files\n", count);
    __sync_synchronize();
    answer = IMPORT_LIST;
}

static void check_main(void* arg)
{
    char path[sizeof(PKM_DIR) + NAME_SIZE];
    u8 file[RECORD_SIZE + 1];
    size_t size = 0;
    int result = IMPORT_REFUSED;
    FILE* f;

    (void) arg;
    ps_thread_set_priority(THREAD_BELOW_GAME);
    lines[0][0] = lines[1][0] = '\0';
    snprintf(path, sizeof(path), PKM_DIR "/%s", names[picked]);
    f = fopen(path, "rb");
    if (f != NULL) {
        size = fread(file, 1, sizeof(file), f);
        fclose(f);
    }
    if (size == 0) {
        strcpy(lines[0], "The file cannot be read.");
    } else if (legal_check(file, (unsigned) size, record, lines)) {
        result = IMPORT_DONE;
    }
    OSReport("import: %s: %s %s\n", names[picked], result == IMPORT_DONE ? "legal" : lines[0], lines[1]);
    __sync_synchronize();
    answer = result;
}

static void start(void (*fn)(void*), int s)
{
    state = s;
    answer = -1;
    running = ps_thread_start(fn, NULL, "import") == 0;
    if (!running) {
        strcpy(lines[0], "No thread for the check.");
        lines[1][0] = '\0';
        state = IMPORT_REFUSED;
    }
}

void ps3_import_open(void)
{
    if (!running) {
        start(list_main, IMPORT_LISTING);
    }
}

void ps3_import_pick(int file)
{
    if (!running && file >= 0 && file < count) {
        picked = file;
        // legal_check fills in only what a file can hold.
        memset(record, 0, sizeof(record));
        pokemonInit(record);
        start(check_main, IMPORT_CHECKING);
    }
}

static int put(void)
{
    u8* party = savedataGetStatus(NULL, SAVE_PARTY);
    u8* boxes = savedataGetStatus(NULL, SAVE_BOXES);

    lines[1][0] = '\0';
    if (party == NULL || boxes == NULL || pokemonCheckValid(heroBiosGetPokemonPtr(party, 0)) == 0) {
        strcpy(lines[0], "Load your game first.");
        return IMPORT_REFUSED;
    }
    if (ps3_box_screen) {
        strcpy(lines[0], "Close the Pokemon Box first.");
        return IMPORT_REFUSED;
    }
    memcpy(boxes + BOX_HEADER, record, RECORD_SIZE);
    pokemonSetOnZukanFlag(boxes + BOX_HEADER, 1);
    strcpy(lines[0], "It is in Box 1, slot 1.");
    strcpy(lines[1], "Save the game to keep it.");
    return IMPORT_DONE;
}

int ps3_import_poll(bool* changed)
{
    *changed = false;
    if (running && answer >= 0) {
        __sync_synchronize();
        running = false;
        state = answer == IMPORT_DONE ? put() : answer;
        *changed = true;
    }
    return state;
}

int ps3_import_state(void)
{
    return state;
}

int ps3_import_count(void)
{
    return state == IMPORT_LISTING ? 0 : count;
}

const char* ps3_import_name(int file)
{
    return names[file];
}

const char* ps3_import_text(int line)
{
    return lines[line];
}
