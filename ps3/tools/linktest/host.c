// The delay test on the PC, to check its logic: both sides in one program, over 127.0.0.1.
// gcc -O2 -Wall -pthread tools/linktest/host.c sdk/linktest_cell.c; arguments: delay in us, packets lost of 100.
#include "server.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "../../os/sync.h"
#include "../../os/sys.h"
#include "../../os/udplog.h"

static void (*start_fn)(void*);

static void* start_main(void* arg)
{
    start_fn(arg);
    return NULL;
}

int ps_thread_start(void (*fn)(void*), void* arg, const char* name)
{
    pthread_t t;

    (void) name;
    start_fn = fn;
    return pthread_create(&t, NULL, start_main, arg);
}

unsigned long long ps3_sys_timebase(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long) t.tv_sec * 1000000000 + (unsigned long long) t.tv_nsec;
}

unsigned long long ps3_sys_timebase_freq(void)
{
    return 1000000000;
}

void ps3_log(const char* fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    fflush(stdout);
}

int main(int argc, char** argv)
{
    int delay = argc > 1 ? atoi(argv[1]) : 0, loss = argc > 2 ? atoi(argv[2]) : 0;
    int s = socket(AF_INET, SOCK_DGRAM, 0), silent = 0;
    struct sockaddr_in to = { 0 };
    struct timeval wait = { 0, 200000 };
    uint8_t in[LT_MAX], hello[LT_HEAD] = { 0 };
    Server server = { 0 };

    ps3_linktest_start();
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
    to.sin_family = AF_INET;
    to.sin_port = htons(LINKTEST_PORT);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    lt_put(hello, LINKTEST_MAGIC);
    lt_put(hello + 4, LT_HELLO);
    sendto(s, hello, sizeof(hello), 0, (struct sockaddr*) &to, sizeof(to));
    for (;;) {
        const char* text;
        int text_size, size = (int) recv(s, in, sizeof(in), 0);

        if (size < 0) {
            if (++silent > 15) {
                return 0;
            }
            if (server.last_type == 0) {
                sendto(s, hello, sizeof(hello), 0, (struct sockaddr*) &to, sizeof(to));
            }
            continue;
        }
        silent = 0;
        if (rand() % 100 < loss) {
            continue;
        }
        size = server_take(&server, in, size, &text, &text_size);
        if (delay > 0) {
            usleep((useconds_t) delay);
        }
        if (size > 0 && rand() % 100 >= loss) {
            sendto(s, server.answer, (size_t) size, 0, (struct sockaddr*) &to, sizeof(to));
        }
    }
}
