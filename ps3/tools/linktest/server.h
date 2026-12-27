// The PSP's side of the delay test without its sockets, so that host.c can run it on the PC. See sdk/linktest.h.
#ifndef LINKTEST_SERVER_H
#define LINKTEST_SERVER_H

#include <string.h>

#include "../../sdk/linktest.h"

typedef struct Server {
    uint32_t words;
    uint32_t sum;
    uint32_t last_type;
    uint32_t last_number;
    int load;
    uint8_t answer[LT_ANSWER];
} Server;

// The size of the answer in s->answer, 0 for none. text is set when the packet holds a new line to show.
static int server_take(Server* s, const uint8_t* in, int size, const char** text, int* text_size)
{
    uint32_t type, number, value;
    int i, count;

    *text = NULL;
    if (size < LT_HEAD || lt_get(in) != LINKTEST_MAGIC) {
        return 0;
    }
    type = lt_get(in + 4);
    number = lt_get(in + 8);
    value = lt_get(in + 12);
    if (type >= LT_HELLO) {
        return 0;
    }
    // The PS3 asks again when an answer is lost: the word must not count twice.
    if (number == s->last_number && type == s->last_type) {
        return LT_ANSWER;
    }
    s->last_number = number;
    s->last_type = type;
    switch (type) {
    case LT_RESET:
        s->words = 0;
        s->sum = 0;
        break;
    case LT_WRITE:
        s->sum = lt_sum(s->sum, value);
        s->words++;
        break;
    case LT_BLOCK:
        count = (size - LT_HEAD) / 4;
        // A block after a lost one waits until the PS3 sends the lost one again.
        if (value == s->words) {
            for (i = 0; i < count; i++) {
                s->sum = lt_sum(s->sum, lt_get(in + LT_HEAD + i * 4));
            }
            s->words += (uint32_t) count;
        }
        break;
    case LT_LOAD:
        s->load = value != 0;
        break;
    case LT_TEXT:
        *text = (const char*) in + LT_HEAD;
        *text_size = size - LT_HEAD;
        break;
    }
    lt_put(s->answer, LINKTEST_MAGIC);
    lt_put(s->answer + 4, type);
    lt_put(s->answer + 8, number);
    lt_put(s->answer + 12, s->words);
    lt_put(s->answer + 16, s->sum);
    return LT_ANSWER;
}

#endif
