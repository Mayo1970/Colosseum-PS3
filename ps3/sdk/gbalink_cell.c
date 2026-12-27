// See gbalink.h. The caller's thread sends a batch; a thread of its own hears the answers and repeats the request until
// the batch ends.
#include "gbalink.h"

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
#include "gcn_wire.h"

// A cartridge gives up on an upload after 170 ms without a command: leave time for some repeats.
#define REPEAT_MS 40
#define DEAD_MS 5000

static PsMutex lock = PS_MUTEX_INIT;
static PsCond ended = PS_COND_INIT;
static int sock = -1;
static struct sockaddr_in psp;
static bool known;
static unsigned heard; // gba_link_ms() at the PSP's last hello or answer

static uint32_t session;
static uint16_t number;
static unsigned ticket;
static int state;
static GbaOp batch[GCN_OPS];
static unsigned count, completed;
static uint8_t request[GCN_MAX];
static unsigned request_size, sent;

unsigned gba_link_ms(void)
{
    return (unsigned) (ps3_sys_timebase() / (ps3_sys_timebase_freq() / 1000));
}

static uint32_t get32(const uint8_t* p)
{
    return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3];
}

static void put32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t) (v >> 24);
    p[1] = (uint8_t) (v >> 16);
    p[2] = (uint8_t) (v >> 8);
    p[3] = (uint8_t) v;
}

// How many pairs from a on, each a write and then a status, one GCN_SEND can describe. *toggle gets the bits that change
// in want from one write to the next.
static unsigned sends(const GbaOp* a, unsigned n, uint8_t* toggle)
{
    unsigned k;

    *toggle = n > 2 ? a[0].want ^ a[2].want : 0;
    for (k = 0; 2 * k + 1 < n; k++) {
        const GbaOp* o = a + 2 * k;

        if (o[0].cmd != GBA_WRITE || o[1].cmd != GBA_STATUS || o[0].mask != a[0].mask ||
            o[0].want != (a[0].want ^ (k & 1 ? *toggle : 0)) || o[1].mask != a[1].mask || o[1].want != a[1].want) {
            break;
        }
    }
    return k;
}

static unsigned receives(const GbaOp* a, unsigned n)
{
    unsigned k;

    for (k = 0; k < 255 && 2 * k + 1 < n; k++) {
        const GbaOp* o = a + 2 * k;

        if (o[0].cmd != GBA_STATUS || o[1].cmd != GBA_READ || o[0].mask != a[0].mask || o[0].want != a[0].want ||
            o[1].mask != 0) {
            break;
        }
    }
    return k;
}

// Writes the batch to request. Returns its size, or 0 when the batch is empty or too long for one.
static unsigned pack(const GbaOp* o, unsigned n, unsigned limit)
{
    uint8_t* p = request + GCN_REQUEST_HEAD;
    const uint8_t* end = request + GCN_MAX;
    unsigned i = 0, k, w;

    if (n == 0 || n > GCN_OPS) {
        return 0;
    }
    put32(request, GCN_REQUEST);
    put32(request + 4, session);
    request[8] = (uint8_t) (number >> 8);
    request[9] = (uint8_t) number;
    request[10] = (uint8_t) (limit >> 8);
    request[11] = (uint8_t) limit;
    while (i < n) {
        const GbaOp* a = o + i;
        uint8_t toggle;

        if ((k = sends(a, n - i, &toggle)) > 1) {
            if ((unsigned) (end - p) < GCN_SEND_HEAD + 4 * k) {
                return 0;
            }
            p[0] = GCN_SEND;
            p[1] = (uint8_t) (k >> 8);
            p[2] = (uint8_t) k;
            p[3] = a[0].mask;
            p[4] = a[0].want;
            p[5] = toggle;
            p[6] = a[1].mask;
            p[7] = a[1].want;
            p += GCN_SEND_HEAD;
            for (w = 0; w < k; w++, p += 4) {
                put32(p, a[2 * w].word);
            }
            i += 2 * k;
            continue;
        }
        if (end - p < 8) {
            return 0;
        }
        if ((k = receives(a, n - i)) > 1) {
            p[0] = GCN_RECV;
            p[1] = (uint8_t) k;
            p[2] = a->mask;
            p[3] = a->want;
            p += 4;
            i += 2 * k;
            continue;
        }
        p[0] = a->cmd;
        p[1] = a->mask;
        p[2] = a->want;
        p[3] = 0;
        p += 4;
        if (a->cmd == GBA_WRITE) {
            put32(p, a->word);
            p += 4;
        }
        i++;
    }
    return (unsigned) (p - request);
}

// With the lock held, as the functions below down to take().
static bool up(void)
{
    return known && gba_link_ms() - heard < DEAD_MS;
}

static void post(void)
{
    sendto(sock, request, request_size, 0, (struct sockaddr*) &psp, sizeof(psp));
    sent = gba_link_ms();
}

static void end_batch(int result)
{
    state = result;
    ps_cond_broadcast(&ended);
}

// For after a batch that was given up: the PSP may not know its number, and in one session it takes only the next. A new
// session may start at any number.
static void new_session(void)
{
    session = session * 0x6177614Bu + 1 + (uint32_t) ps3_sys_timebase();
}

static void take_answer(const uint8_t* in, unsigned size)
{
    unsigned stats, done, i, at;

    if (state != GBA_BUSY || get32(in + 4) != session || (in[8] << 8 | in[9]) != number || in[10] == GCN_RUNNING) {
        return;
    }
    done = (unsigned) (in[12] << 8 | in[13]);
    stats = in[14];
    if (in[10] < GBA_OK || in[10] > GBA_MISMATCH || done > count || stats > count || GCN_ANSWER_HEAD + stats > size) {
        return;
    }
    for (i = 0; i < stats; i++) {
        batch[i].stat = in[GCN_ANSWER_HEAD + i];
    }
    at = GCN_ANSWER_HEAD + stats;
    for (i = 0; i < done; i++) {
        if (batch[i].cmd == GBA_READ) {
            if (at + 4 > size) {
                return;
            }
            batch[i].word = get32(in + at);
            at += 4;
        }
    }
    if (done < count) {
        batch[done].stat = in[11];
    }
    completed = done;
    end_batch(in[10]);
}

static void take(const uint8_t* in, int size, const struct sockaddr_in* from)
{
    bool same = known && from->sin_addr.s_addr == psp.sin_addr.s_addr;

    if (size >= (int) GCN_HELLO_SIZE && get32(in) == GCN_HELLO && get32(in + 4) == GCN_VERSION && (same || !up())) {
        if (!up()) {
            uint32_t a = ntohl(from->sin_addr.s_addr);

            ps3_log("gba: PSP at %u.%u.%u.%u\n", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);
        }
        memset(&psp, 0, sizeof(psp));
#ifdef TARGET_PS3
        psp.sin_len = sizeof(psp);
#endif
        psp.sin_family = AF_INET;
        psp.sin_port = from->sin_port;
        psp.sin_addr = from->sin_addr;
        known = true;
        heard = gba_link_ms();
    } else if (size >= (int) GCN_ANSWER_HEAD && get32(in) == GCN_ANSWER && same) {
        heard = gba_link_ms();
        take_answer(in, (unsigned) size);
    }
}

static void link_main(void* arg)
{
    static uint8_t in[GCN_MAX];
    struct sockaddr_in here;

    (void) arg;
    memset(&here, 0, sizeof(here));
#ifdef TARGET_PS3
    here.sin_len = sizeof(here);
#endif
    here.sin_family = AF_INET;
    here.sin_port = htons(GCN_PORT);
    here.sin_addr.s_addr = htonl(INADDR_ANY);
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0 || bind(sock, (struct sockaddr*) &here, sizeof(here)) != 0) {
        ps3_log("gba: no socket (%d)\n", sock);
        return;
    }
    for (;;) {
        struct pollfd p = { sock, POLLIN, 0 };
        struct sockaddr_in from;
        socklen_t length = sizeof(from);
        int size = 0;

        if (poll(&p, 1, 10) != 0) {
            size = (int) recvfrom(sock, in, sizeof(in), 0, (struct sockaddr*) &from, &length);
            if (size < 0) {
                usleep(100000); // the console's network may still be on its way up
            }
        }
        ps_mutex_lock(&lock);
        if (size > 0) {
            take(in, size, &from);
        }
        if (known && !up()) {
            ps3_log("gba: the PSP is gone\n");
            known = false;
        }
        if (state == GBA_BUSY && !known) {
            new_session();
            completed = 0;
            end_batch(GBA_LOST);
        } else if (state == GBA_BUSY && gba_link_ms() - sent >= REPEAT_MS) {
            post();
        }
        ps_mutex_unlock(&lock);
    }
}

void gba_link_init(void)
{
    new_session();
    ps_thread_start(link_main, NULL, "gbalink");
}

bool gba_link_up(void)
{
    bool is_up;

    ps_mutex_lock(&lock);
    is_up = up();
    ps_mutex_unlock(&lock);
    return is_up;
}

unsigned gba_link_start(const GbaOp* ops, unsigned n, unsigned limit)
{
    unsigned mine = 0;

    ps_mutex_lock(&lock);
    if (state != GBA_BUSY && up()) {
        number++;
        request_size = pack(ops, n, limit);
        if (request_size == 0) {
            number--;
            ps3_log("gba: a batch of %u commands is too long\n", n);
        } else {
            memcpy(batch, ops, n * sizeof(*ops));
            count = n;
            completed = 0;
            state = GBA_BUSY;
            mine = ++ticket != 0 ? ticket : ++ticket;
            post();
        }
    }
    ps_mutex_unlock(&lock);
    return mine;
}

void gba_link_drop(void)
{
    ps_mutex_lock(&lock);
    if (state == GBA_BUSY) {
        new_session();
        completed = 0;
        end_batch(GBA_LOST);
    }
    ps_mutex_unlock(&lock);
}

int gba_link_result(unsigned which, GbaOp* ops, unsigned* done)
{
    int result = GBA_LOST;

    *done = 0;
    ps_mutex_lock(&lock);
    if (which == ticket) {
        result = state;
        if (result != GBA_BUSY) {
            *done = completed;
            memcpy(ops, batch, count * sizeof(*ops));
        }
    }
    ps_mutex_unlock(&lock);
    return result;
}

void gba_link_wait(unsigned ms)
{
    ps_mutex_lock(&lock);
    ps_cond_timedwait(&ended, &lock, ms * 1000ull);
    ps_mutex_unlock(&lock);
}
