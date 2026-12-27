// Times the game's tasks on the main thread for the heartbeat log. For the 60 frames/s option, tells the in-between
// pictures (gx/twin_shared.h) the camera and which part of a model is drawn.
#include <stdio.h>

#include <dolphin/mtx.h>
#include <dolphin/os.h>

#include "../gx/backend.h"
#include "../gx/gp.h"
#include "../os/options.h"
#include "../os/prof.h"
#include "names.h"

// As in src/game/gs_gapp.c.
typedef struct GSgappTask {
    struct GSgappTask* prev;
    struct GSgappTask* next;
    s32 state;
    u8 priority;
    u8 blocked;
    void* param;
    void (*callback)(u32 id, void* param);
} GSgappTask;

enum { STATE_UPDATE = 1 };

extern GSgappTask* lbl_8047AC7C; // the tasks
extern GSgappTask* lbl_8047AC94; // the one that runs
extern GSgappTask* lbl_8047AC98; // the first in the list

#define SLOTS 32
static struct {
    void* callback;
    volatile uint64_t ticks; // without the main thread's waits
    uint64_t logged;
} slots[SLOTS];

// The interval the game asked for last, in retraces: 2 is 30 pictures/s.
static u32 asked;
static bool between;

static uint64_t waits(void)
{
    return ps3_prof.ticks[PROF_MAIN_SLEEP] + ps3_prof.ticks[PROF_MAIN_WAIT] + ps3_prof.ticks[PROF_MAIN_RING];
}

void __real_GSgfxSetFrameInterval(u32 interval);
void __wrap_GSgfxSetFrameInterval(u32 interval)
{
    if (interval != 0 && interval != asked) {
        asked = interval;
        OSReport("game: a picture every %u retraces\n", interval);
    }
    __real_GSgfxSetFrameInterval(interval);
}

// The camera of the models and particles that follow.
s32 __real_HSD_CObjSetCurrent(void* camera);
void HSD_CObjGetViewingMtx(void* camera, Mtx view);
s32 __wrap_HSD_CObjSetCurrent(void* camera)
{
    const s32 r = __real_HSD_CObjSetCurrent(camera);
    Mtx view;

    if (between && r != 0) {
        HSD_CObjGetViewingMtx(camera, view);
        gp_post_view(&view[0][0]);
    }
    return r;
}

// Called with each part of a model before it is drawn, and with NULL after it (fixes.txt).
void ps3_object(const void* part)
{
    if (between) {
        gp_post_object(part);
    }
}

void __wrap_GSgappUpdate(void)
{
    GSgappTask *task, *next;

    ps3_names_update();
    between = ps3_option(OPT_FRAMERATE) != 0 && asked == 2;
    gx_rsx_set_twin(between ? 2 : ps3_option(OPT_FRAMERATE) != 0);
    for (task = lbl_8047AC98; task != NULL; task = next) {
        uint64_t t, w;
        void* callback = (void*) task->callback;
        int i;

        next = task->next;
        if (task->state != STATE_UPDATE || task->blocked) {
            continue;
        }
        lbl_8047AC94 = task;
        w = waits();
        t = ps3_prof_now();
        task->callback((u32) (task - lbl_8047AC7C) + 1, task->param);
        t = ps3_prof_now() - t - (waits() - w);
        for (i = 0; i < SLOTS - 1 && slots[i].callback != callback && slots[i].callback != NULL; i++) {
        }
        slots[i].callback = callback;
        slots[i].ticks += t;
    }
    lbl_8047AC94 = NULL;
}

// Logs the entry point of each task's callback, for ppu-addr2line on colosseum.elf, with its share of the time since the
// last call, per mille.
void ps3_tasks_log(u32 n)
{
    static uint64_t last;
    uint64_t now = ps3_prof_now(), span = now - last;
    char line[400];
    int i, len = 0;

    line[0] = '\0';
    for (i = 0; i < SLOTS && slots[i].callback != NULL; i++) {
        uint64_t v = slots[i].ticks;
        u32 pm = (u32) ((v - slots[i].logged) * 1000 / span);

        slots[i].logged = v;
        if (pm != 0 && len < 370) {
            // An ELFv1 function pointer points to a descriptor, whose first doubleword is the entry.
            len += snprintf(line + len, sizeof(line) - (size_t) len, " %x:%u",
                            (u32) * (const u64*) (uintptr_t) slots[i].callback, pm);
        }
    }
    last = now;
    OSReport("heartbeat %u: tasks per mille:%s\n", n, line);
}
