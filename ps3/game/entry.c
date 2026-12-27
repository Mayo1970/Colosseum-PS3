// The process entry: what the GameCube's __start does before the game's main.
#include <stdlib.h>

#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>

extern int ps3_game_main(int argc, char** argv);

extern void ps3_call_on_stack(void* sp, void (*fn)(void));

// 1 MB, as HSD walks object trees recursively. Not the thread's own stack: that one is gone after a fault, and the
// heartbeat (vi/vi.c) logs this one.
static u8 stack[1 << 20] __attribute__((aligned(128)));

static void run(void)
{
    static char name[] = "colosseum";
    static char* argv[] = { name, NULL };

    OSInit();
    DVDInit();
    if (!DVDCheckDisk()) { // the log names the folders it looked in
        OSPanic(__FILE__, __LINE__, "no Colosseum disc image\n");
    }
    VIInit(); // it starts the GP ring, and HSD_InitComponent calls GXInit before its own VIInit
    exit(ps3_game_main(1, argv));
}

int main(void)
{
    ps3_call_on_stack(stack + sizeof(stack) - 128, run);
    return 0;
}
