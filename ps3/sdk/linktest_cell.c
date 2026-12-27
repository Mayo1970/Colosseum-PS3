// See linktest.h. The results go to the log and to the PSP's screen.
#include "linktest.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef TARGET_PS3
#include <net/net.h>
#include <net/poll.h>
#else
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#endif

#include "../os/sync.h"
#include "../os/sys.h"
#include "../os/udplog.h"

// The sizes of pkjb_test.bin and colbtl.bin on the disc, as pkjbPrepare rounds them up.
#define SMALL_WORDS (6976 / 4)
#define BATTLE_WORDS (92416 / 4)
// The game gives up on a word after this time (menu_range_8007109C.c).
#define GAME_LIMIT_US 100000u
#define RESEND_MS 20
#define TRIES 100
#define MAX_TIMES 4096
#define PHASE_US 8000000u
#define KEY_CALLS 9

static int sock = -1;
static struct sockaddr_in psp;
static uint32_t number;
static uint32_t resent;
static bool lost;
static uint32_t words, sum;
static uint32_t times[MAX_TIMES];
static int time_count;

static uint64_t now_us(void)
{
    uint64_t t = ps3_sys_timebase(), freq = ps3_sys_timebase_freq();

    return t / freq * 1000000 + t % freq * 1000000 / freq;
}

static void post(uint32_t type, uint32_t n, uint32_t value, const void* data, int size)
{
    uint8_t out[LT_MAX];

    lt_put(out, LINKTEST_MAGIC);
    lt_put(out + 4, type);
    lt_put(out + 8, n);
    lt_put(out + 12, value);
    if (size > 0) {
        memcpy(out + LT_HEAD, data, (size_t) size);
    }
    sendto(sock, out, (size_t) (LT_HEAD + size), 0, (struct sockaddr*) &psp, sizeof(psp));
}

// One answer within ms milliseconds: its type and number.
static bool answer(int ms, uint32_t* type, uint32_t* n)
{
    struct pollfd p = { sock, POLLIN, 0 };
    uint8_t in[LT_MAX];

    if (poll(&p, 1, ms) <= 0 || recv(sock, in, sizeof(in), 0) != LT_ANSWER || lt_get(in) != LINKTEST_MAGIC) {
        return false;
    }
    *type = lt_get(in + 4);
    *n = lt_get(in + 8);
    if (*type >= LT_HELLO) {
        return false;
    }
    words = lt_get(in + 12);
    sum = lt_get(in + 16);
    return true;
}

// One call of the game and its answer, over the network.
static bool call(uint32_t type, uint32_t value, const void* data, int size)
{
    uint32_t n = ++number;
    int i;

    for (i = 0; i < TRIES && !lost; i++) {
        uint64_t end = now_us() + RESEND_MS * 1000;
        uint64_t t;

        post(type, n, value, data, size);
        resent += i > 0;
        while ((t = now_us()) < end) {
            uint32_t got_type, got;

            if (answer((int) ((end - t + 999) / 1000), &got_type, &got) && got_type == type && got == n) {
                return true;
            }
        }
    }
    lost = true;
    return false;
}

static void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char* fmt, ...)
{
    char line[96];
    va_list ap;
    int size;

    va_start(ap, fmt);
    size = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (size > (int) sizeof(line) - 1) {
        size = sizeof(line) - 1;
    }
    ps3_log("linktest: %s\n", line);
    call(LT_TEXT, 0, line, size);
}

static int by_time(const void* a, const void* b)
{
    uint32_t x = *(const uint32_t*) a, y = *(const uint32_t*) b;

    return x < y ? -1 : x > y;
}

static void begin(void)
{
    time_count = 0;
    resent = 0;
}

static void add_time(uint64_t start)
{
    if (time_count < MAX_TIMES) {
        times[time_count++] = (uint32_t) (now_us() - start);
    }
}

// Middle, 99% and longest, in ms. The times stay sorted.
static void say_times(const char* name)
{
    if (time_count == 0) {
        return;
    }
    qsort(times, (size_t) time_count, sizeof(times[0]), by_time);
    say("%s: mid %.2f 99%% %.2f max %.2f ms", name, times[time_count / 2] / 1000.0,
        times[(time_count * 99) / 100] / 1000.0, times[time_count - 1] / 1000.0);
    say("  %d times, %u sent again", time_count, (unsigned) resent);
}

static void test_call(void)
{
    uint64_t begun = now_us();

    begin();
    while (time_count < 1000 && now_us() - begun < PHASE_US && !lost) {
        uint64_t start = now_us();

        call(LT_STATUS, 0, NULL, 0);
        add_time(start);
    }
    say_times("one call");
}

// The calls of gbaCmdReadKeys, which a battle repeats: pkjbSendCommand after gbaCmdResetLink.
static void test_keys(void)
{
    static const uint8_t calls[KEY_CALLS] = { LT_RESET, LT_STATUS, LT_READ, LT_STATUS, LT_WRITE,
                                              LT_STATUS, LT_WRITE, LT_STATUS, LT_READ };
    uint64_t begun = now_us();
    int i;

    begin();
    while (time_count < 200 && now_us() - begun < PHASE_US && !lost) {
        uint64_t start = now_us();

        for (i = 0; i < KEY_CALLS; i++) {
            call(calls[i], 0xAA, NULL, 0);
        }
        add_time(start);
    }
    say_times("read buttons, 9 calls");
}

static uint32_t word_at(uint32_t i)
{
    return i * 0x9E3779B9u ^ i >> 7;
}

// A write and a status call for each word, as in pkjbValidateKey.
static void test_words(void)
{
    uint64_t begun, took;
    uint32_t want = 0, i;
    int late = 0;

    begin();
    call(LT_RESET, 0, NULL, 0);
    begun = now_us();
    for (i = 0; i < MAX_TIMES && now_us() - begun < PHASE_US && !lost; i++) {
        uint64_t start = now_us();

        call(LT_WRITE, word_at(i), NULL, 0);
        call(LT_STATUS, 0, NULL, 0);
        late += now_us() - start > GAME_LIMIT_US;
        add_time(start);
        want = lt_sum(want, word_at(i));
    }
    took = now_us() - begun;
    if (lost || i == 0) {
        return;
    }
    say_times("upload word by word");
    say("  %d over the game's 100 ms, data %s", late, words == i && sum == want ? "right" : "WRONG");
    say("  battle program: %.0f s, small one: %.0f s", (double) took * BATTLE_WORDS / i / 1e6,
        (double) took * SMALL_WORDS / i / 1e6);
}

// The whole battle program in blocks of 1 KB, with up to window blocks on the way.
static void test_blocks(int window)
{
    static uint8_t block[LT_BLOCK_WORDS * 4];
    uint32_t want = 0, sent = 0, taken = 0, i;
    uint64_t begun, heard;

    begin();
    for (i = 0; i < BATTLE_WORDS; i++) {
        want = lt_sum(want, word_at(i));
    }
    call(LT_RESET, 0, NULL, 0);
    begun = heard = now_us();
    while (taken < BATTLE_WORDS && !lost) {
        uint32_t type, n;

        while (sent < BATTLE_WORDS && sent - taken < (uint32_t) window * LT_BLOCK_WORDS) {
            uint32_t count = BATTLE_WORDS - sent < LT_BLOCK_WORDS ? BATTLE_WORDS - sent : LT_BLOCK_WORDS;

            for (i = 0; i < count; i++) {
                lt_put(block + i * 4, word_at(sent + i));
            }
            post(LT_BLOCK, ++number, sent, block, (int) count * 4);
            sent += count;
        }
        if (answer(RESEND_MS, &type, &n) && type == LT_BLOCK) {
            if (words > taken && words <= sent) {
                taken = words;
                heard = now_us();
            }
        } else if (now_us() - heard > RESEND_MS * 2000) {
            resent += (sent - taken + LT_BLOCK_WORDS - 1) / LT_BLOCK_WORDS;
            sent = taken;
            lost = now_us() - begun > 4 * PHASE_US;
            heard = now_us();
        }
    }
    if (!lost) {
        say("upload in blocks, %d on the way: %.2f s", window, (now_us() - begun) / 1e6);
        say("  %u sent again, data %s", (unsigned) resent, sum == want ? "right" : "WRONG");
    }
}

static void test_all(void)
{
    int load;

    lost = false;
    say("start, the game runs at the same time");
    for (load = 0; load < 2 && !lost; load++) {
        call(LT_LOAD, (uint32_t) load, NULL, 0);
        say(load ? "== PSP busy, as with an emulator ==" : "== PSP idle ==");
        test_call();
        test_keys();
        test_words();
        test_blocks(1);
        test_blocks(4);
    }
    call(LT_LOAD, 0, NULL, 0);
    say("done");
    if (lost) {
        ps3_log("linktest: the PSP does not answer\n");
    }
}

static void address(struct sockaddr_in* a)
{
    memset(a, 0, sizeof(*a));
#ifdef TARGET_PS3
    a->sin_len = sizeof(*a);
#endif
    a->sin_family = AF_INET;
}

static void linktest_main(void* arg)
{
    struct sockaddr_in here;
    uint8_t in[LT_MAX];

    (void) arg;
    address(&here);
    here.sin_port = htons(LINKTEST_PORT);
    here.sin_addr.s_addr = htonl(INADDR_ANY);
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0 || bind(sock, (struct sockaddr*) &here, sizeof(here)) != 0) {
        ps3_log("linktest: no socket (%d)\n", sock);
        return;
    }
    // The PSP counts numbers across runs, so a restarted game must not begin with the last ones.
    number = (uint32_t) now_us();
    ps3_log("linktest: waiting for the PSP on port %d\n", LINKTEST_PORT);
    for (;;) {
        struct sockaddr_in from;
        socklen_t size = sizeof(from);
        int got = (int) recvfrom(sock, in, sizeof(in), 0, (struct sockaddr*) &from, &size);

        if (got < 0) {
            // The console's network may still be on its way up.
            usleep(200000);
        } else if (got >= LT_HEAD && lt_get(in) == LINKTEST_MAGIC && lt_get(in + 4) == LT_HELLO) {
            address(&psp);
            psp.sin_port = from.sin_port;
            psp.sin_addr = from.sin_addr;
            test_all();
        }
    }
}

void ps3_linktest_start(void)
{
    ps_thread_start(linktest_main, NULL, "linktest");
}
