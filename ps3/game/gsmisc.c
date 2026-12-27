// The game's own assembly outside its threads, and the parts of it that need Gekko hardware.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <dolphin/mtx.h>
#include <dolphin/os.h>

// --- Script virtual machine: calls of native functions (src/game/gs_thread_exact_800F106C.c) ---

extern u32 lbl_8047AC38;  // function
extern f32* lbl_8047AC3C; // float arguments, in order
extern s32* lbl_8047AC40; // integer arguments, by argument position (fixes.txt), as ELFv1 passes them

typedef u32 (*Native)(s32, s32, s32, s32, s32, s32, s32, s32, f32, f32, f32, f32, f32, f32, f32, f32);

u32 cms_CallStdTrampoline(void)
{
    const s32* i = lbl_8047AC40;
    const f32* f = lbl_8047AC3C;

    return ((Native) (uintptr_t) lbl_8047AC38)(i[0], i[1], i[2], i[3], i[4], i[5], i[6], i[7], f[0], f[1], f[2], f[3],
                                               f[4], f[5], f[6], f[7]);
}

// --- GSscratch: the locked cache as plain memory (src/game/gs_scratch_exact_800EEDF8.c) ---

#define SCRATCH_SIZE 0x4000

typedef struct Allocation {
    u8 first_block; // 0xFF: unused
    u8 block_count;
    u8 pad[2];
    void* callback;
} Allocation;

extern Allocation lbl_804018F0[32];
extern u32 lbl_8047ABD8; // reserved bytes
extern u8* lbl_8047ABE0; // base
extern u8 lbl_8047ABE8;  // contents invalid
extern u32 lbl_8047ABEC; // used blocks, bit 31 first

static u8 scratch[SCRATCH_SIZE] __attribute__((aligned(128)));

// The stack does not move into the scratch area: the game's threads have their own.
BOOL GSscratchInit(u8 reserved)
{
    int i;

    for (i = 0; i < 32; i++) {
        lbl_804018F0[i].first_block = 0xFF;
    }
    lbl_8047ABD8 = reserved * 0x200u;
    lbl_8047ABE0 = scratch;
    lbl_8047ABEC = reserved == 0 ? 0 : reserved >= 32 ? ~0u : ~(~0u >> reserved);
    if (reserved != 0) {
        lbl_804018F0[0].first_block = 0;
        lbl_804018F0[0].block_count = reserved;
    }
    lbl_8047ABE8 = 0;
    return TRUE;
}

// The game compares the top four address bits, which main memory shares with the scratch area here.
u8 GSscratchIsPtr(void* p)
{
    return (u8*) p >= scratch && (u8*) p < scratch + SCRATCH_SIZE;
}

void LCEnable(void) {}

u32 LCQueueLength(void)
{
    return 0;
}

void LCQueueWait(u32 length) {}

u32 LCStoreData(void* dst, void* src, u32 size)
{
    memcpy(dst, src, size);
    return (size + 0xFFF) / 0x1000;
}

// --- GSmath: GSmathInit without the Gekko's quantization registers ---

extern void GSsrandTime(void);
extern void GSmathInitCosTable(void);

void GSmathInit(void)
{
    GSsrandTime();
    GSmathInitCosTable();
}

// --- Compiler runtime ---

u32 __cvt_fp2unsigned(f64 x)
{
    return x <= 0.0 ? 0 : x >= 4294967296.0 ? 0xFFFFFFFF : (u32) x;
}

void* __memcpy(void* dst, const void* src, u32 size)
{
    return memcpy(dst, src, size);
}

// CodeWarrior's wchar_t has 2 bytes and newlib's 4, so newlib's copy runs past the end of the string.
u16* ps3_wcscpy(u16* dst, const u16* src) __asm__("wcscpy");
u16* ps3_wcscpy(u16* dst, const u16* src)
{
    u16* d = dst;

    while ((*d++ = *src++) != 0) {}
    return dst;
}

int ps3_vprintf(const char* fmt, void* args)
{
    extern int ps3_vsnprintf(char* buf, u32 size, const char* fmt, void* args);
    char line[512];
    int length = ps3_vsnprintf(line, sizeof(line), fmt, args);

    OSReport("%s", line);
    return length;
}

// --- Functions whose definition leaves out what they pass on or take (fixes.txt) ---

f32 GSvecDot(Vec* a, Vec* b)
{
    return PSVECDotProduct(a, b);
}

f32 GSvecDistance(Vec* a, Vec* b)
{
    return PSVECDistance(a, b);
}

f32 GSvecSquareDistance(Vec* a, Vec* b)
{
    return PSVECSquareDistance(a, b);
}

f32 vecMag(Vec* v)
{
    return PSVECMag(v);
}

void gamedatasaveBiosSetMemcardID(u64* save, u64 id)
{
    if (save != NULL) {
        *save = id;
    }
}

// --- Parts of the SDK that main.dol's data names and nothing calls here ---

void SIInterruptHandler_800CFA60(void)
{
}

void OnReset_800ABD68(void)
{
}

void OnReset_800C0734(void)
{
}

void defaultOptionalCommandChecker(void)
{
}

void SPEC2_MakeStatus(void)
{
}

// --- cursorBiosGetPos for the callers that take its struct (tools/cc.py) ---

extern u32 cursorBiosGetPos(u16 index);

u32 ps3_cursor_pos(u16 index)
{
    return cursorBiosGetPos(index) >> 16;
}

// --- gamedataGetPlaytime with the result its callers take (fixes.txt) ---

extern void* savedataGetWorkPtr(void);
extern void* gamedatasaveBiosGetPtr(void* section);
extern f32 gamedatasaveBiosGetPlaytime(void* save);

u32 gamedataGetPlaytime(void)
{
    void* save = gamedatasaveBiosGetPtr(savedataGetWorkPtr());

    return save != NULL ? (u32) gamedatasaveBiosGetPlaytime(save) : 0;
}

// --- The free memory of the first SDK heap, and the game's log (fixes.txt) ---

u32 GSmemGetFreeTotal(void)
{
    int free_bytes = OSCheckHeap(0);

    return free_bytes > 0 ? (u32) free_bytes : 0;
}

void ps3_game_log(const char* text)
{
    size_t len = strlen(text);

    OSReport("game: %s%s", text, len != 0 && text[len - 1] == '\n' ? "" : "\n");
}
