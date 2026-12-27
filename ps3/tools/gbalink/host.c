// The Game Boy Advance link on the PC: game/gba.c against GBAdhoc's gcnlink --serve, or a PSP in the same network.
// gcc -O2 -Wall -pthread -Itools/gbalink tools/gbalink/host.c game/gba.c sdk/gbalink_cell.c; -Wl,--wrap=sendto,--wrap=recvfrom

// Arguments: colbtl.bin, seconds, [trainer file]. LOSS=percent loses packets both ways,
// STALL=ms loses all of them for that long in the middle of the upload.
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <dolphin/os.h>

#include "../../os/sync.h"
#include "../../os/sys.h"
#include "../../os/udplog.h"
#include "../../sdk/gbalink.h"

volatile s32 lbl_803B6E08[4];
struct { void (*func)(s32, void*); void* arg; } lbl_803B6E18[4];
u32 lbl_8047A60C, lbl_8047A604, lbl_8047A608;
u8 lbl_803B6E40[0x20000], lbl_803D6E40[0x20000];

void gbaCommandSetKeyState(s32 port, s32 state) { (void) port; (void) state; }
void _threadSwitch(void) { usleep(16000); }
void OSYieldThread(void) { sched_yield(); }

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t asking = PTHREAD_MUTEX_INITIALIZER;
static PsMutex* first;

// The link's lock is the first one taken; the only other one is game/gba.c's.
static pthread_mutex_t* of(PsMutex* m)
{
    if (first == NULL) first = m;
    return m == first ? &mutex : &asking;
}
void ps_mutex_lock(PsMutex* m) { pthread_mutex_lock(of(m)); }
void ps_mutex_unlock(PsMutex* m) { pthread_mutex_unlock(of(m)); }
void ps_cond_broadcast(PsCond* c) { (void) c; pthread_cond_broadcast(&cond); }
void ps_cond_timedwait(PsCond* c, PsMutex* m, unsigned long long usec)
{
    struct timespec t;

    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += (long) (usec % 1000000) * 1000;
    t.tv_sec += (time_t) (usec / 1000000) + t.tv_nsec / 1000000000;
    t.tv_nsec %= 1000000000;
    pthread_cond_timedwait(&cond, of(m), &t);
}

static int loss, stall;
static unsigned first_ms;
static bool lose(void)
{
    unsigned at = gba_link_ms() - first_ms;

    return rand() % 100 < loss || (first_ms != 0 && at > 2500 && at < 2500u + (unsigned) stall);
}
ssize_t __real_sendto(int, const void*, size_t, int, const struct sockaddr*, socklen_t);
ssize_t __real_recvfrom(int, void*, size_t, int, struct sockaddr*, socklen_t*);
ssize_t __wrap_sendto(int s, const void* p, size_t n, int f, const struct sockaddr* a, socklen_t l)
{
    if (first_ms == 0) first_ms = gba_link_ms();
    return lose() ? (ssize_t) n : __real_sendto(s, p, n, f, a, l);
}
ssize_t __wrap_recvfrom(int s, void* p, size_t n, int f, struct sockaddr* a, socklen_t* l)
{
    ssize_t got = __real_recvfrom(s, p, n, f, a, l);

    return lose() ? 0 : got;
}

static void (*thread_fn)(void*);
static void* thread_main(void* arg) { thread_fn(arg); return NULL; }
int ps_thread_start(void (*fn)(void*), void* arg, const char* name)
{
    pthread_t t;

    thread_fn = fn;
    return pthread_create(&t, NULL, thread_main, arg);
}

unsigned long long ps3_sys_timebase(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long) t.tv_sec * 1000000000 + (unsigned long long) t.tv_nsec;
}
unsigned long long ps3_sys_timebase_freq(void) { return 1000000000; }

void ps3_log(const char* fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    fflush(stdout);
}

s32 __wrap_pkjbResetLink(s32 chan);
s32 __wrap_pkjbUploadStep(s32 chan, s32 primary);
s32 __wrap_gbaCmdRecv99Locked(s32 chan, u8* data);
s32 __wrap_gbaCmdReadKeys(s32 chan, u16* buttons);
s32 __wrap_gbaCmdKeepAlive(s32 chan);
s32 __wrap_gbaCmdPollWord(s32 chan, u32* response);
s32 __wrap_gbaCmdPing60(s32 chan);
s32 __wrap_gbaCmdRecv33Locked(s32 chan, u8* data);
s32 __wrap_gbaCmdUpload88(s32 chan, const u32* data);
s32 __wrap_gbaCmdUpload22(s32 chan, const u8* data);
s32 __wrap_gbaCmdWaitReady(s32 chan);
s32 __wrap_gbaCmdHandshakeA(s32 chan);
s32 __wrap_gbaCmdSend77(s32 chan, u32 value);
s32 __wrap__AGB_EntryGetStatus__FlPUl(s32 chan, u32* response);

// The choice of the party on the GBA before a battle (gbaCommandSendWazaText, then command 0x77).
static int entry(void)
{
    static u32 text[0x780 / 4];
    static u8 data[0xD8 + 0x70];
    int i, words = 0, result;
    u32 word;

    if ((result = __wrap_gbaCmdRecv33Locked(1, data)) != 0) return printf("0x33: %d\n", result), 1;
    // The same data back, then the GBA's save (state 12 of _gbaCommThread).
    if ((result = __wrap_gbaCmdUpload22(1, data)) != 0) return printf("0x22: %d\n", result), 1;
    for (i = 0; i < 600; i++, usleep(16743)) {
        // As GbaMisc_PollEntryStatusA: errors 1 and 2 may come ten times. gbaPollPort keeps the GBA awake.
        __wrap_gbaCmdKeepAlive(1);
        result = __wrap_gbaCmdWaitReady(1);
        if (result == 2) printf("no answer at %d\n", i);
        if (result == -1) words = 0;
        else if ((result != 1 && result != 2) || ++words > 10) break;
    }
    printf("0x22 done: %d after %d pictures\n", result, i);
    words = 0;
    if (result != 0 || (result = __wrap_gbaCmdHandshakeA(1)) != 0) return printf("0x44: %d\n", result), 1;
    memset(text, 0xFF, sizeof(text));
    if ((result = __wrap_gbaCmdUpload88(1, text)) != 0) return printf("0x88: %d\n", result), 1;
    if ((result = __wrap_gbaCmdSend77(1, 1u << 24 | 3)) != 0) return printf("0x77: %d\n", result), 1;
    for (i = 0; i < 480; i++, usleep(16743)) {
        __wrap_gbaCmdKeepAlive(1);
        result = __wrap__AGB_EntryGetStatus__FlPUl(1, &word);
        if (result > 0) return printf("entry status: %d at %d\n", result, i), 1;
        if (result == 0) printf("entry word %08x at %d\n", __builtin_bswap32(word), i), words++;
    }
    return words == 0;
}

int main(int argc, char** argv)
{
    static u8 hero[0x278];
    FILE* f = argc > 2 ? fopen(argv[1], "rb") : NULL;
    int seconds, i, seen = 0, bad = 0, last = -1, n;
    unsigned slowest = 0, begun;
    u8 sum = 0x19;
    u32 word;

    if (f == NULL) return printf("host colbtl.bin SECONDS [TRAINER FILE]\n"), 1;
    seconds = atoi(argv[2]);
    stall = getenv("STALL") != NULL ? atoi(getenv("STALL")) : 0;
    loss = getenv("LOSS") != NULL ? atoi(getenv("LOSS")) : 0;
    // As pkjbPrepare: whole blocks of 32 bytes, the boot key and the header's check byte.
    lbl_8047A608 = ((u32) fread(lbl_803D6E40, 1, sizeof(lbl_803D6E40), f) + 31) & ~31u;
    fclose(f);
    memcpy(&lbl_8047A60C, "Gc6e", 4);
    memcpy(lbl_803D6E40 + 0xAC, "Gc6e", 4);
    for (i = 0xA0; i < 0xBD; i++) sum += lbl_803D6E40[i];
    lbl_803D6E40[0xBD] = (u8) -sum;

    gba_link_init();
    if (__wrap_pkjbResetLink(1) != 0 || __wrap_pkjbUploadStep(1, 0) != 0) return printf("FAILED\n"), 1;
    if (__wrap_gbaCmdRecv99Locked(1, hero) != 0) return printf("FAILED\n"), 1;
    if (argc > 3 && (f = fopen(argv[3], "wb")) != NULL) {
        fwrite(hero, 1, sizeof(hero), f);
        fclose(f);
    }
    // As a battle: one call each picture, which must not wait for the network.
    for (i = 0; i < seconds * 60 && !bad; i++) {
        u16 keys;

        begun = gba_link_ms();
        bad = __wrap_gbaCmdReadKeys(1, &keys);
        if (gba_link_ms() - begun > slowest) slowest = gba_link_ms() - begun;
        if (keys != last) printf("buttons %03x at %d\n", keys, i);
        last = keys;
        seen |= keys;
        usleep(16743);
    }
    printf("buttons seen %03x, a call takes at most %u ms\n", seen, slowest);
    for (i = n = 0; i < 120 && !bad; i++, usleep(16743)) {
        bad = __wrap_gbaCmdKeepAlive(1);
        if (__wrap_gbaCmdPollWord(1, &word) > 0) bad = 2;
        n++;
    }
    printf("keep-alive and word polls for %d pictures: %d\n", n, bad);
    if (!bad) bad = entry();
    if (!bad) printf("ping after 0x60: %d\n", bad = __wrap_gbaCmdPing60(1));
    printf("%s\n", bad ? "FAILED" : "PASSED");
    return bad != 0;
}
