// UDP log to the PC through PSL1GHT's net library, in debug builds (PS3_UDPLOG), and a log file next to
// options.txt in log file builds (PS3_LOGFILE). See udplog.h.
#include "udplog.h"
#include "sync.h"

#include <arpa/inet.h>
#include <net/net.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sysmodule/sysmodule.h>

#if defined(PS3_UDPLOG) || defined(PS3_LOGFILE)
#define PS3_LOG_ANY
static PsMutex lock = PS_MUTEX_INIT;
#endif

#ifdef PS3_UDPLOG
#ifndef PS3_LOG_IP
#define PS3_LOG_IP "192.168.178.99"
#endif
#define PS3_LOG_PORT 18194

static int sock = -1;
static struct sockaddr_in addr;
#endif

#ifdef PS3_LOGFILE
#ifndef PS3_LOG_PATH
#define PS3_LOG_PATH "/dev_hdd0/game/PKMC00001/USRDIR/log.txt"
#endif

static FILE* file;
#endif

// Called with the lock held.
#ifdef PS3_LOG_ANY
static void emit(const char* text, int len)
{
    if (len <= 0) {
        return;
    }
#ifdef PS3_UDPLOG
    if (sock >= 0) {
        sendto(sock, text, (size_t) len, 0, (struct sockaddr*) &addr, sizeof(addr));
    }
#endif
#ifdef PS3_LOGFILE
    if (file != NULL) {
        fwrite(text, 1, (size_t) len, file);
        // Each line reaches the disk, so a crash or a power cut keeps the log.
        fflush(file);
    }
#endif
}
#endif

// Retail builds start the net library only: the netplay's socket needs it (link_cell.c).
void ps3_log_init(void)
{
    sysModuleLoad(SYSMODULE_NET);
    netInitialize();
#ifdef PS3_UDPLOG
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    memset(&addr, 0, sizeof(addr));
    // PSL1GHT has a BSD sin_len; sendto fails with ENOENT when it stays 0.
    addr.sin_len = sizeof(addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PS3_LOG_PORT);
    addr.sin_addr.s_addr = inet_addr(PS3_LOG_IP);
#endif
#ifdef PS3_LOGFILE
    file = fopen(PS3_LOG_PATH, "w");
#endif
}

void ps3_log(const char* fmt, ...)
{
#ifdef PS3_LOG_ANY
    static char buf[1024];
    va_list ap;
    int len;

    ps_mutex_lock(&lock);
    va_start(ap, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (len > (int) sizeof(buf) - 1) {
        len = sizeof(buf) - 1;
    }
    emit(buf, len);
    ps_mutex_unlock(&lock);
#endif
}

void ps3_log_text(const char* text, int len)
{
#ifdef PS3_LOG_ANY
    ps_mutex_lock(&lock);
    emit(text, len);
    ps_mutex_unlock(&lock);
#endif
}
