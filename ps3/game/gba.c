// The game's Game Boy Advance link (src/game/menu/pkjb_*.c) over sdk/gbalink.h. It sends each command in a few
// batches where the game makes up to 46,000 calls. Results and key states are the game's own.
#include <stdbool.h>
#include <string.h>

#include <dolphin/os.h>

#include "../os/sync.h"
#include "../os/udplog.h"
#include "../sdk/gbalink.h"

// The second controller port: the story's trades use only this one, and battles ask for it first.
#define GBA_CHAN 1

#define RECV 0x02 // a word waits for the GBA to take it
#define SEND 0x08 // a word waits for the GameCube

enum { ERR_LINK = 1, ERR_ANSWER = 2, ERR_CANCELLED = 1000 };

typedef struct Idle {
    void (*func)(s32 chan, void* arg);
    void* arg;
} Idle;

extern volatile s32 lbl_803B6E08[4]; // cancel flags
extern Idle lbl_803B6E18[4];
extern u32 lbl_8047A60C;             // the boot key, "Gc6e"
extern u32 lbl_8047A604, lbl_8047A608; // sizes in bytes of lbl_803B6E40 and lbl_803D6E40
extern u8 lbl_803B6E40[], lbl_803D6E40[];

void gbaCommandSetKeyState(s32 port, s32 state);
void _threadSwitch(void);
void OSYieldThread(void);

#define STATUS(mask, want) ((GbaOp) { GBA_STATUS, mask, want })
#define READ() ((GbaOp) { GBA_READ })
#define RESET() ((GbaOp) { GBA_RESET })
#define WRITE(value, mask, want) ((GbaOp) { GBA_WRITE, mask, want, 0, value })

static u32 get32(const void* p)
{
    const u8* b = p;

    return (u32) b[0] << 24 | (u32) b[1] << 16 | (u32) b[2] << 8 | b[3];
}

static void put32(void* p, u32 v)
{
    u8* b = p;

    b[0] = v >> 24;
    b[1] = v >> 16;
    b[2] = v >> 8;
    b[3] = v;
}

static u32 swap(u32 v)
{
    return v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24;
}

bool ps3_gba_connected(s32 chan)
{
    return chan == GBA_CHAN && gba_link_up();
}

// The kind of question that the calls of each picture (below) have open. lock guards all of their state.
enum { ASK_NONE, ASK_KEYS, ASK_ALIVE, ASK_WORD };
static PsMutex lock = PS_MUTEX_INIT;
static int asked;

// --- Commands the game waits for ---

// Runs the game's idle function and lets the other threads run. True when the game has cancelled.
static bool idle(s32 chan)
{
    if (lbl_803B6E18[chan].func != NULL) {
        lbl_803B6E18[chan].func(chan, lbl_803B6E18[chan].arg);
    }
    OSYieldThread();
    return lbl_803B6E08[chan] != 0;
}

// Runs a batch and waits for it: GBA_OK, another state of gbalink.h, or ERR_CANCELLED. *done gets the number of commands
// completed. A batch that the game cancels or that takes too long is dropped.
static s32 run(s32 chan, GbaOp* ops, u32 count, u32 limit, unsigned* done)
{
    // The PSP's clock stops in GBAdhoc's menu, and limit with it: give up by our own clock, or the game would hang.
    u32 patience = limit + 5000, begun = gba_link_ms();
    unsigned ticket;
    s32 state;

    *done = 0;
    if (!ps3_gba_connected(chan)) {
        return GBA_LOST;
    }
    while ((ticket = gba_link_start(ops, count, limit)) == 0) {
        if (!gba_link_up()) {
            return GBA_LOST;
        }
        if (idle(chan)) {
            return ERR_CANCELLED;
        }
        if (gba_link_ms() - begun > 1000) {
            gba_link_drop();
        }
        gba_link_wait(2);
    }
    // Forget the open question: its caller may never come back, and it would hold back the keep-alive after this command.
    ps_mutex_lock(&lock);
    asked = ASK_NONE;
    ps_mutex_unlock(&lock);
    while ((state = gba_link_result(ticket, ops, done)) == GBA_BUSY) {
        if (idle(chan) || gba_link_ms() - begun > patience) {
            gba_link_drop();
            return lbl_803B6E08[chan] != 0 ? ERR_CANCELLED : GBA_TIMEOUT;
        }
        gba_link_wait(2);
    }
    return state;
}

// gbaCmdResetLink and pkjbSendCommand in one batch: the places of its commands, and how many it has.
enum { OP_KEY = 2, OP_COMMAND = 5, OP_REPLY = 7, HEAD_OPS = 8 };

static u32 head(GbaOp* o, u32 command)
{
    o[0] = RESET();
    o[1] = STATUS(SEND | RECV, SEND);
    o[OP_KEY] = READ();
    o[3] = WRITE(get32(&lbl_8047A60C), 0, 0);
    o[4] = STATUS(RECV, 0);
    o[OP_COMMAND] = WRITE(command, 0, 0);
    o[6] = STATUS(SEND | RECV, SEND);
    o[OP_REPLY] = READ();
    return HEAD_OPS;
}

// The game's number for the call that failed: gbaCmdResetLink has 1 to 10, pkjbSendCommand 11 to 15. 0 says only that
// the GBA answered: a later command of the batch can still have failed.
static s32 head_result(s32 state, const GbaOp* o, unsigned done, u32 command)
{
    static const u8 late[HEAD_OPS] = { 2, 3, 5, 8, 9, 11, 12, 14 };

    if (state == ERR_CANCELLED) {
        return state;
    }
    if (state == GBA_LOST) {
        return ERR_LINK;
    }
    if (done > OP_KEY && o[OP_KEY].word != get32(&lbl_8047A60C)) {
        return 6;
    }
    if (done < HEAD_OPS) {
        return state == GBA_NO_ANSWER && done <= OP_COMMAND ? ERR_ANSWER : late[done];
    }
    return o[OP_REPLY].word >> 24 != command ? 15 : 0;
}

static u32 add_sends(GbaOp* o, const u8* data, u32 words)
{
    u32 i;

    for (i = 0; i < words; i++) {
        o[2 * i] = WRITE(get32(data + 4 * i), 0, 0);
        o[2 * i + 1] = STATUS(RECV, 0);
    }
    return 2 * words;
}

static u32 add_receives(GbaOp* o, u32 words, u8 mask)
{
    u32 i;

    for (i = 0; i < words; i++) {
        o[2 * i] = STATUS(mask, SEND);
        o[2 * i + 1] = READ();
    }
    return 2 * words;
}

static void take_words(u8* data, const GbaOp* o, u32 words)
{
    u32 i;

    for (i = 0; i < words; i++) {
        put32(data + 4 * i, o[2 * i + 1].word);
    }
}

#define SEND_WORDS 256 // words of one datagram

static s32 command_send(s32 chan, u32 command, const u8* data, u32 size)
{
    GbaOp o[HEAD_OPS + 2 * SEND_WORDS];
    u32 words = size / 4, part = words < SEND_WORDS ? words : SEND_WORDS, n;
    unsigned done;
    s32 state, result;

    n = head(o, command);
    n += add_sends(o + n, data, part);
    state = run(chan, o, n, 100, &done);
    result = head_result(state, o, done, command);
    while (result == 0 && state == GBA_OK && part < words) {
        data += part * 4;
        words -= part;
        part = words < SEND_WORDS ? words : SEND_WORDS;
        state = run(chan, o, add_sends(o, data, part), 100, &done);
    }
    if (result == 0 && state != GBA_OK) {
        result = state == ERR_CANCELLED ? state : state == GBA_TIMEOUT ? 17 : 18;
    }
    if (result != 0) {
        ps3_log("gba: command %02x fails: %d (state %d, step %u)\n", (unsigned) command, (int) result, (int) state, done);
    }
    return result;
}

// Waits up to 100 ms for the link, then sends a command only once: after a link that was lost on the way, the GBA may
// have the data already, and a trade must not send it twice.
static s32 command_send_once(s32 chan, u32 command, const void* data, u32 size)
{
    u32 begun = gba_link_ms();
    s32 result;

    gbaCommandSetKeyState(chan + 1, 2);
    while (!ps3_gba_connected(chan) && gba_link_ms() - begun <= 100) {
        gba_link_wait(5);
    }
    result = command_send(chan, command, data, size);
    gbaCommandSetKeyState(chan + 1, result != 0 ? 1 : 3);
    return result;
}

s32 __wrap_gbaCmdUpload22(s32 chan, const u8* data)
{
    u32 packed = swap(get32(data + 12));

    return command_send_once(chan, 0x22, data, (packed & 0xFFFF) * 4 + 16 + (packed >> 16 != 0 ? 0x70 : 0));
}

// The game ignores a failure after the command's reply.
s32 __wrap_gbaCmdSendWords(s32 chan, const u32* data)
{
    s32 result = command_send_once(chan, 0x55, data, 0x78);

    if (result >= 16 && result != ERR_CANCELLED) {
        gbaCommandSetKeyState(chan + 1, 3);
        result = 0;
    }
    return result;
}

s32 __wrap_gbaCmdUpload66(s32 chan, const u32* data, s32 size)
{
    return command_send_once(chan, 0x66, data, (size + 3) & ~3);
}

s32 __wrap_gbaCmdSend77(s32 chan, u32 value)
{
    u8 word[4];

    put32(word, swap(value));
    return command_send_once(chan, 0x77, word, 4);
}

s32 __wrap_gbaCmdUpload88(s32 chan, const u32* data)
{
    s32 result;

    gbaCommandSetKeyState(chan + 1, 2);
    result = command_send(chan, 0x88, (const u8*) data, 0x780);
    gbaCommandSetKeyState(chan + 1, 1);
    return result;
}

#define HERO_WORDS (0x278 / 4)
#define ENTRY_BODY_WORDS ((0xD8 - 16) / 4) // the callers' buffer has 0xD8 bytes, 16 of them a header

s32 __wrap_gbaCmdRecv99Locked(s32 chan, u8* data)
{
    GbaOp o[HEAD_OPS + 2 * HERO_WORDS];
    unsigned done;
    s32 state, result;
    u32 n;

    gbaCommandSetKeyState(chan + 1, 2);
    n = head(o, 0x99);
    n += add_receives(o + n, HERO_WORDS, SEND);
    state = run(chan, o, n, 100, &done);
    result = head_result(state, o, done, 0x99);
    if (result == 0 && state != GBA_OK) {
        result = state == GBA_TIMEOUT ? 16 : 17;
    }
    if (result == 0) {
        take_words(data, o + HEAD_OPS, HERO_WORDS);
    }
    ps3_log("gba: trainer data: %d (state %d, step %u)\n", (int) result, (int) state, done);
    gbaCommandSetKeyState(chan + 1, 1);
    return result;
}

s32 __wrap_gbaCmdRecv33Locked(s32 chan, u8* data)
{
    GbaOp o[HEAD_OPS + 2 * ENTRY_BODY_WORDS];
    unsigned done;
    s32 state, result;
    u32 n, words;

    gbaCommandSetKeyState(chan + 1, 2);
    n = head(o, 0x33);
    n += add_receives(o + n, 4, SEND | RECV);
    state = run(chan, o, n, 100, &done);
    result = head_result(state, o, done, 0x33);
    if (result == 0 && state != GBA_OK) {
        result = 16;
    }
    if (result == 0) {
        take_words(data, o + HEAD_OPS, 4);
        words = swap(get32(data + 12)) & 0xFFFF;
        if (words > ENTRY_BODY_WORDS) {
            result = 19;
        } else if (words != 0) {
            state = run(chan, o, add_receives(o, words, SEND | RECV), 100, &done);
            if (state == GBA_OK) {
                take_words(data + 16, o, words);
            } else {
                result = state == ERR_CANCELLED ? state : 19;
            }
        }
    }
    ps3_log("gba: entry data: %d (state %d, step %u)\n", (int) result, (int) state, done);
    gbaCommandSetKeyState(chan + 1, 1);
    return result;
}

// The GBA saves its game, then sends a zero.
static s32 query44(s32 chan)
{
    GbaOp o[HEAD_OPS];
    unsigned done;
    s32 state, result;

    gbaCommandSetKeyState(chan + 1, 2);
    state = run(chan, o, head(o, 0x44), 100, &done);
    result = head_result(state, o, done, 0x44);
    if (result == 0) {
        state = run(chan, o, add_receives(o, 1, SEND | RECV), 30000, &done);
        result = state == ERR_CANCELLED ? state : state == GBA_TIMEOUT ? 16 : state != GBA_OK ? 17 : o[1].word != 0 ? 19 : 0;
    }
    ps3_log("gba: save: %d (state %d, step %u)\n", (int) result, (int) state, done);
    gbaCommandSetKeyState(chan + 1, 1);
    return result;
}

s32 __wrap_gbaCmdHandshakeA(s32 chan)
{
    return query44(chan);
}

s32 __wrap_gbaCmdHandshakeB(s32 chan)
{
    return query44(chan);
}

static s32 ping(s32 chan)
{
    GbaOp o[HEAD_OPS];
    unsigned done;
    s32 state = run(chan, o, head(o, 0xAA), 100, &done);

    return head_result(state, o, done, 0xAA);
}

s32 __wrap_gbaCmdPing60(s32 chan)
{
    GbaOp o[HEAD_OPS];
    unsigned done;
    u32 begun;
    s32 state, result;

    gbaCommandSetKeyState(chan + 1, 2);
    head(o, 0x60);
    state = run(chan, o, OP_COMMAND + 1, 100, &done);
    result = state == GBA_OK && o[OP_KEY].word == get32(&lbl_8047A60C) ? 0 : head_result(state, o, done, 0x60);
    if (result == 0) {
        for (begun = gba_link_ms(); ping(chan) != 0; _threadSwitch()) {
            if (gba_link_ms() - begun > 3000) {
                result = 16;
                break;
            }
        }
    }
    gbaCommandSetKeyState(chan + 1, 1);
    return result;
}

// --- The program's upload ---

static s32 probe(s32 chan)
{
    GbaOp o[3];
    unsigned done;
    s32 state;

    o[0] = RESET();
    o[1] = STATUS(0x3A, 0x18);
    o[2] = READ();
    state = run(chan, o, 3, 100, &done);
    if (state == GBA_OK) {
        if (o[2].word != 0x41585645) { // "AXVE", which every one of the cartridges sends
            return 6;
        }
        o[0] = WRITE(o[2].word, 0, 0);
        o[1] = STATUS(0x32, 0x10);
        state = run(chan, o, 2, 100, &done);
        if (state == GBA_OK) {
            return 0;
        }
        return state == ERR_CANCELLED ? state : 9;
    }
    return state == ERR_CANCELLED ? state : state == GBA_LOST ? ERR_LINK : state == GBA_TIMEOUT ? 3 : 4;
}

// The game tries for 5 s. A cartridge listens only for 3 s after its start, so wait longer; the B button cancels.
#define PROBE_MS 60000
s32 __wrap_pkjbResetLink(s32 chan)
{
    u32 begun = gba_link_ms();
    s32 result;

    gbaCommandSetKeyState(chan + 1, 0);
    if (chan != GBA_CHAN) {
        return ERR_LINK;
    }
    ps3_log("gba: looking for a cartridge\n");
    while ((result = probe(chan)) != 0 && result != ERR_CANCELLED && gba_link_ms() - begun < PROBE_MS) {
        if (idle(chan)) {
            return ERR_CANCELLED;
        }
        gba_link_wait(15);
    }
    ps3_log("gba: cartridge: %d after %u ms\n", (int) result, gba_link_ms() - begun);
    return result;
}

static u32 crc_step(u32 crc, u32 value)
{
    int i;

    crc ^= value;
    for (i = 0; i < 32; i++) {
        crc = crc & 1 ? crc >> 1 ^ 0xA1C1 : crc >> 1;
    }
    return crc;
}

static int bits(u32 v)
{
    int n = 0;

    for (; v != 0; v &= v - 1) {
        n++;
    }
    return n;
}

// pkjbValidateKey: uploads a program of size bytes. 0, ERR_CANCELLED, or the game's number for the call that failed.
static s32 upload(s32 chan, const u8* image, u32 size)
{
    GbaOp o[2 * SEND_WORDS];
    u32 words = ((size + 7) & ~7) / 4, challenge, key_b, crc, key, at, n, i;
    u32 begun = gba_link_ms();
    u8 toggle = 0x30;
    unsigned done;
    s32 state;

    for (i = 0; i <= 0x20; i++) {
        challenge = (gba_link_ms() * 0x9E3779B1u + i * 0x41C64E6Du) >> 8 | 0xDD000000;
        if (bits(challenge) >= 10 && bits(challenge) <= 24) {
            break;
        }
    }
    if (i > 0x20) {
        challenge = 0xDD654321;
    }
    o[0] = WRITE(swap(challenge), 0, 0);
    o[1] = STATUS(0x3A, 0x38);
    o[2] = READ();
    state = run(chan, o, 3, 100, &done);
    if (state != GBA_OK) {
        return state == ERR_CANCELLED ? state : done == 0 ? 1 : done == 1 ? 2 : 4;
    }
    key_b = swap(o[2].word);
    if ((key_b & 0xFF) != 0xEE || bits(key_b >> 8) < 7 || bits(key_b >> 8) > 14) {
        return 5;
    }
    o[0] = WRITE(swap(words / 2 - 1), 0, 0);
    o[1] = STATUS(0x32, 0x30);
    state = run(chan, o, 2, 100, &done);
    if (state != GBA_OK) {
        return state == ERR_CANCELLED ? state : done == 0 ? 6 : 7;
    }

    crc = challenge ^ (key_b & 0xFFFFFF00);
    key = crc * 0x6177614B + 1;
    for (at = 0; at < words; at += n) {
        for (n = 0; n < SEND_WORDS && at + n < words; n++) {
            u32 value = swap(get32(image + 4 * (at + n))), sent = value;

            if (at + n >= 0xA0 / 4) {
                sent = (value - crc) ^ key;
                crc = crc_step(crc, value);
                key = key * 0x6177614B + 1;
            }
            o[2 * n] = WRITE(swap(sent), 0x30, toggle);
            o[2 * n + 1] = STATUS(0x22, 0x20);
            toggle ^= 0x10;
        }
        state = run(chan, o, 2 * n, 100, &done);
        if (state != GBA_OK) {
            ps3_log("gba: upload stops at word %u of %u, status %02x\n", (unsigned) (at + done / 2), (unsigned) words,
                done < 2 * n ? o[done].stat : 0);
            return state == ERR_CANCELLED ? state : done & 1 ? 0xB : 0xA;
        }
    }

    do {
        o[0] = STATUS(0x3A, 0x38);
        o[1] = READ();
        state = run(chan, o, 2, 10000, &done);
        if (state != GBA_OK) {
            return state == ERR_CANCELLED ? state : 0xE;
        }
        if (gba_link_ms() - begun > 60000) {
            return 0xE;
        }
    } while (o[1].word >> 24 == 0xCC);
    if (o[1].word >> 24 != 0xFF) {
        return 0x14;
    }
    key_b = swap(o[1].word) >> 8;
    for (i = 0; i < 256 && crc_step((i << 24) - 1, crc) != key_b; i++) {}
    if (i == 256) {
        return 0x12;
    }
    o[0] = WRITE(swap(crc_step((i << 24) - 1, 0xBB) | 0xBB000000), 0, 0);
    state = run(chan, o, 1, 100, &done);
    if (state != GBA_OK) {
        return state == ERR_CANCELLED ? state : 0x13;
    }
    ps3_log("gba: uploaded %u words in %u ms\n", (unsigned) words, gba_link_ms() - begun);
    return 0;
}

s32 __wrap_pkjbUploadStep(s32 chan, s32 primary)
{
    s32 result = primary != 0 ? upload(chan, lbl_803B6E40, lbl_8047A604) : upload(chan, lbl_803D6E40, lbl_8047A608);
    u32 begun = gba_link_ms();

    if (result == 0) {
        while (ping(chan) != 0) {
            if (idle(chan)) {
                return ERR_CANCELLED;
            }
            if (gba_link_ms() - begun > 8000) {
                result = 0x16;
                break;
            }
            gba_link_wait(15);
        }
    }
    if (result == 0) {
        gbaCommandSetKeyState(chan + 1, 1);
    }
    ps3_log("gba: program: %d after %u ms\n", (int) result, gba_link_ms() - begun);
    return result;
}

// --- Called in each picture. They must not wait for the network: they return the last answer and ask for the next ---

enum { WAITING = -1 };

static unsigned asked_ticket, asked_at;
static u16 keys;
static bool keys_known;
static unsigned keys_at;
static bool word_missed;

// Takes the answer to the open question of this kind into o and returns its state, or WAITING without an answer yet.
// When none is open it asks this one, but it gives another kind's question 200 ms first.
static s32 ask(int kind, GbaOp* o, u32 count, u32 limit)
{
    s32 state = WAITING;
    unsigned done;

    if (asked == kind) {
        GbaOp answer[HEAD_OPS];

        state = gba_link_result(asked_ticket, answer, &done);
        if (state == GBA_BUSY) {
            return WAITING;
        }
        asked = ASK_NONE;
        // Here, because gbaCmdKeepAlive and ask_word can both take the keep-alive's answer.
        if (kind == ASK_ALIVE) {
            word_missed = false;
        }
        memcpy(o, answer, count * sizeof(*o));
        return state;
    }
    // Another kind's answer may still be wanted. After 200 ms this question takes its place.
    if (asked != ASK_NONE && gba_link_ms() - asked_at < 200) {
        return WAITING;
    }
    asked_ticket = gba_link_start(o, count, limit);
    asked = asked_ticket != 0 ? kind : ASK_NONE;
    asked_at = gba_link_ms();
    return WAITING;
}

// A dropped or replaced question is not an answer: gba_link_result says GBA_LOST for it with the link still up.
static s32 failure(s32 state)
{
    return state == GBA_LOST ? WAITING : ERR_ANSWER; // the game forgives ERR_ANSWER ten times in a row
}

s32 __wrap_gbaCmdReadKeys(s32 chan, u16* buttons)
{
    GbaOp o[HEAD_OPS];
    s32 state, result = 0;

    if (!ps3_gba_connected(chan)) {
        keys_known = false;
        return ERR_LINK;
    }
    ps_mutex_lock(&lock);
    state = ask(ASK_KEYS, o, head(o, 0xAA), 100);
    if (state == GBA_OK && o[OP_KEY].word == get32(&lbl_8047A60C) && o[OP_REPLY].word >> 24 == 0xAA) {
        keys = swap(o[OP_REPLY].word) >> 16;
        keys_at = gba_link_ms();
        keys_known = true;
    } else if (state == GBA_OK) {
        result = 15;
    } else if (state != WAITING && failure(state) != WAITING) {
        result = failure(state);
    }
    if (state != WAITING && result == 0) {
        GbaOp next[HEAD_OPS];

        ask(ASK_KEYS, next, head(next, 0xAA), 100);
    }
    *buttons = keys_known && gba_link_ms() - keys_at < 1000 ? keys : 0;
    ps_mutex_unlock(&lock);
    if (result != 0) {
        ps3_log("gba: buttons: %d (state %d)\n", (int) result, (int) state);
    }
    return result;
}

s32 __wrap_gbaCmdKeepAlive(s32 chan)
{
    GbaOp o[1] = { WRITE(0x11, 0, 0) };
    s32 state, result = 0;

    if (!ps3_gba_connected(chan)) {
        return ERR_LINK;
    }
    ps_mutex_lock(&lock);
    state = ask(ASK_ALIVE, o, 1, 100);
    if (state != WAITING && state != GBA_OK && failure(state) != WAITING) {
        result = ERR_ANSWER;
    }
    ps_mutex_unlock(&lock);
    return result;
}

// Asks the GBA for a word: 0 with the word in *word, WAITING, or the game's error. alive: send the keep-alive after a
// wait that ended without a word.
static s32 ask_word(s32 chan, u32* word, bool alive)
{
    GbaOp o[3];
    s32 state;
    u32 n = 0;

    if (!ps3_gba_connected(chan)) {
        return ERR_LINK;
    }
    ps_mutex_lock(&lock);
    if (asked != ASK_WORD && word_missed && alive) {
        // Only after a wait without a word, so the write does not cross one.
        GbaOp k[1] = { WRITE(0x11, 0, 0) };

        if (ask(ASK_ALIVE, k, 1, 100) == WAITING) {
            ps_mutex_unlock(&lock);
            return WAITING;
        }
    }
    o[n++] = STATUS(SEND, SEND);
    o[n++] = READ();
    state = ask(ASK_WORD, o, n, 100);
    if (state == GBA_OK) {
        *word = o[1].word;
        word_missed = false;
    } else if (state == GBA_TIMEOUT) {
        word_missed = true;
    }
    ps_mutex_unlock(&lock);
    return state == GBA_OK ? 0 : state == WAITING || state == GBA_TIMEOUT ? WAITING : failure(state);
}

s32 __wrap__AGB_EntryGetStatus__FlPUl(s32 chan, u32* response)
{
    return ask_word(chan, response, true);
}

s32 __wrap_gbaCmdPollWord(s32 chan, u32* response)
{
    s32 result = ask_word(chan, response, true);

    if (result >= 0) {
        gbaCommandSetKeyState(chan + 1, 1);
    }
    return result;
}

static s32 wait_ready(s32 chan)
{
    u32 word;
    s32 result;

    gba_link_wait(1);
    result = ask_word(chan, &word, false);
    if (result == 0 && word != 0) {
        result = 4;
    }
    if (result == 0 || result >= 3) {
        gbaCommandSetKeyState(chan + 1, 1);
    }
    return result;
}

s32 __wrap_gbaCmdWaitReady(s32 chan)
{
    return wait_ready(chan);
}

s32 __wrap_gbaCmdWaitReadyB(s32 chan)
{
    return wait_ready(chan);
}

// --- The SDK's calls, one round trip each: only the e-Reader link (gbaBootTransfer) still makes them ---

static s32 single(s32 chan, GbaOp o, void* word, u8* status)
{
    unsigned done;

    if (run(chan, &o, 1, 100, &done) != GBA_OK) {
        return 1;
    }
    *status = o.stat;
    if (word != NULL) {
        put32(word, o.word);
    }
    return 0;
}

void GBAInit(void) {}

s32 GBAGetStatus(s32 chan, u8* status)
{
    return single(chan, STATUS(0, 0), NULL, status);
}

s32 GBAReset(s32 chan, u8* status)
{
    return single(chan, RESET(), NULL, status);
}

s32 GBARead(s32 chan, u8* dst, u8* status)
{
    return single(chan, READ(), dst, status);
}

s32 GBAWrite(s32 chan, u8* src, u8* status)
{
    return single(chan, WRITE(get32(src), 0, 0), NULL, status);
}
