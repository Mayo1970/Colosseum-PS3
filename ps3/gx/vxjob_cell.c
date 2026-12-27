// The SPU threads of the vertex, texture, antialiasing and in-between picture programs through PSL1GHT, as the audio's
// (audio_cell.c). No SDK header here.
#include <stdbool.h>
#include <stdint.h>

#include <lv2/spu.h>
#include <sys/spu.h>

#include "smooth_shared.h"
#include "twin_shared.h"
#include "tx_shared.h"
#include "vx_shared.h"

void OSReport(char* fmt, ...);
bool vx_start(VxShared* shared);
bool tx_start(TxShared* shared);
bool smooth_start(SmoothShared* shared);
bool twin_start(TwinShared* shared);
void twin_end(TwinShared* shared);

// bin2s names the embedded SPU ELF after its file.
extern const u8 vx_spu_elf[];
extern const u8 tx_spu_elf[];
extern const u8 smooth_spu_elf[];
extern const u8 twin_spu_elf[];

// The console gives six SPUs and all have work: the last antialiasing worker makes room for the in-between pictures.
static SmoothShared* smooth_shared;
static sys_spu_group_t smooth_groups[SMOOTH_WORKERS], twin_group;
static bool twin_runs;

static bool start(sysSpuImage* image, const u8* elf, const char* name, void* shared, u32 number, sys_spu_group_t* made)
{
    sys_spu_group_t group;
    sys_spu_thread_t thread;
    sysSpuThreadGroupAttribute gattr;
    sysSpuThreadAttribute tattr;
    sysSpuThreadArgument arg;
    s32 r;

    // Several SPU users share one process; an error here only means it is set up already.
    sysSpuInitialize(6, 0);
    r = sysSpuImageImport(image, elf, SPU_IMAGE_PROTECT);
    if (r != 0) {
        OSReport("%s: sysSpuImageImport failed (%08x)\n", name, (u32) r);
        return false;
    }
    sysSpuThreadGroupAttributeInitialize(gattr);
    sysSpuThreadGroupAttributeName(gattr, name);
    r = sysSpuThreadGroupCreate(&group, 1, 100, &gattr);
    sysSpuThreadAttributeInitialize(tattr);
    sysSpuThreadAttributeName(tattr, name);
    sysSpuThreadArgumentInitialize(arg);
    arg.arg0 = (u64) number << 32 | (u32) (uintptr_t) shared;
    r = r != 0 ? r : sysSpuThreadInitialize(&thread, group, 0, image, &tattr, &arg);
    r = r != 0 ? r : sysSpuThreadGroupStart(group);
    if (r != 0) {
        OSReport("%s: SPU setup failed (%08x)\n", name, (u32) r);
        return false;
    }
    if (made != NULL) {
        *made = group;
    }
    return true;
}

bool vx_start(VxShared* shared)
{
    static sysSpuImage image;

    return start(&image, vx_spu_elf, "vx_spu", shared, 0, NULL);
}

bool tx_start(TxShared* shared)
{
    static sysSpuImage image;

    return start(&image, tx_spu_elf, "tx_spu", shared, 0, NULL);
}

static bool smooth_worker(u32 i)
{
    static sysSpuImage images[SMOOTH_WORKERS];

    return start(&images[i], smooth_spu_elf, "smooth_spu", smooth_shared, i, &smooth_groups[i]);
}

bool smooth_start(SmoothShared* shared)
{
    const u32 n = twin_runs ? SMOOTH_WORKERS - 1 : SMOOTH_WORKERS;
    u32 i;

    smooth_shared = shared;
    shared->workers = n;
    __asm__ volatile("sync" ::: "memory");
    for (i = 0; i < n; i++) {
        if (!smooth_worker(i)) {
            // Those that run do its work too.
            shared->workers = i;
            break;
        }
    }
    return i > 0;
}

// Until the program in it has ended.
static void end_group(sys_spu_group_t group)
{
    u32 cause, status;

    sysSpuThreadGroupJoin(group, &cause, &status);
    sysSpuThreadGroupDestroy(group);
}

bool twin_start(TwinShared* shared)
{
    static sysSpuImage image;

    if (smooth_shared != NULL && smooth_shared->workers == SMOOTH_WORKERS) {
        smooth_shared->workers = SMOOTH_WORKERS - 1;
        __asm__ volatile("sync" ::: "memory");
        end_group(smooth_groups[SMOOTH_WORKERS - 1]);
    }
    twin_runs = start(&image, twin_spu_elf, "twin_spu", shared, 0, &twin_group);
    return twin_runs;
}

void twin_end(TwinShared* shared)
{
    if (!twin_runs) {
        return;
    }
    shared->stop = 1;
    __asm__ volatile("sync" ::: "memory");
    end_group(twin_group);
    shared->stop = 0;
    twin_runs = false;
    if (smooth_shared != NULL && smooth_shared->workers == SMOOTH_WORKERS - 1) {
        smooth_shared->workers = SMOOTH_WORKERS;
        __asm__ volatile("sync" ::: "memory");
        if (!smooth_worker(SMOOTH_WORKERS - 1)) {
            smooth_shared->workers = SMOOTH_WORKERS - 1;
        }
    }
}
