// The PSP's side of the delay test: joins the Wi-Fi, answers the PS3's calls and shows its results.
// See ps3/sdk/linktest.h. The results also go to linktest.txt beside the EBOOT.
#include "../server.h"

#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspkernel.h>
#include <pspnet.h>
#include <pspnet_apctl.h>
#include <pspnet_inet.h>
#include <pspnet_resolver.h>
#include <psppower.h>
#include <psputility.h>
#include <psputility_netmodules.h>
#include <psputility_sysparam.h>
#include <pspwlan.h>

#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

PSP_MODULE_INFO("LinkTest", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(4096);

#define PROFILES 10
#define JOIN_STEP_US 50000
#define JOIN_STEPS 300
#define LINES 32
#define LINE_SIZE 96
// The stack's own threads, then ours, all above the main thread (0x20) and the load (0x30).
#define NET_PRIORITY 0x18
#define SERVER_PRIORITY 0x19
#define LOAD_PRIORITY 0x30

static char log_path[256];
static volatile int leave;
static int sock = -1;
static Server server;
static volatile int calling = 1;

// The server thread only stores its lines: the screen and the Memory Stick are slow.
static char lines[LINES][LINE_SIZE];
static volatile unsigned line_in, line_out;

static int on_exit(int a, int b, void* c)
{
    leave = 1;
    return 0;
}

static int exit_main(SceSize size, void* arg)
{
    sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", on_exit, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

static void start_thread(const char* name, SceKernelThreadEntry fn, int priority)
{
    int id = sceKernelCreateThread(name, fn, priority, 0x4000, PSP_THREAD_ATTR_USER, NULL);

    if (id >= 0) {
        sceKernelStartThread(id, 0, NULL);
    }
}

static void show(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void show(const char* fmt, ...)
{
    char line[LINE_SIZE + 1];
    va_list ap;
    SceUID f;

    va_start(ap, fmt);
    vsnprintf(line, LINE_SIZE, fmt, ap);
    va_end(ap);
    strcat(line, "\n");
    pspDebugScreenPrintf("%s", line);
    // Closed after each line, as only that keeps it when the PSP stops.
    f = sceIoOpen(log_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (f >= 0) {
        sceIoWrite(f, line, strlen(line));
        sceIoClose(f);
    }
}

static int apctl_state(void)
{
    int state = PSP_NET_APCTL_STATE_DISCONNECTED;

    sceNetApctlGetState(&state);
    return state;
}

static void hang_up(void)
{
    int i;

    sceNetApctlDisconnect();
    for (i = 0; i < 40 && apctl_state() != PSP_NET_APCTL_STATE_DISCONNECTED; i++) {
        sceKernelDelayThread(JOIN_STEP_US);
    }
}

// The first saved connection that gives an address. The slots can have gaps.
static int join(void)
{
    int profile, i;

    for (profile = 1; profile <= PROFILES && !leave; profile++) {
        int moved = 0;

        hang_up();
        if (sceNetApctlConnect(profile) != 0) {
            continue;
        }
        show("Connection %d ...", profile);
        for (i = 0; i < JOIN_STEPS && !leave; i++) {
            int state = apctl_state();

            if (state == PSP_NET_APCTL_STATE_GOT_IP) {
                return profile;
            }
            // WPA goes 2, 6, 3, 4: only the way back to 0 is a failure.
            if (state != PSP_NET_APCTL_STATE_DISCONNECTED) {
                moved = 1;
            } else if (moved) {
                break;
            }
            sceKernelDelayThread(JOIN_STEP_US);
        }
        show("  no address");
    }
    return 0;
}

static int start_network(void)
{
    union SceNetApctlInfo info;
    int save = 0, err;

    if (!sceWlanGetSwitchState()) {
        show("The WLAN switch is off. Turn it on, then start again.");
        return 0;
    }
    if ((err = sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON)) < 0
        || (err = sceUtilityLoadNetModule(PSP_NET_MODULE_INET)) < 0
        || (err = sceNetInit(0x20000, NET_PRIORITY, 0x2000, NET_PRIORITY, 0x2000)) < 0
        || (err = sceNetInetInit()) < 0 || (err = sceNetApctlInit(0x1600, 0x42)) < 0) {
        show("The network does not start: %08X", err);
        return 0;
    }
    if (sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_WLAN_POWERSAVE, &save) == 0) {
        show("WLAN Power Save: %s", save ? "ON - turn it off, it adds delay" : "off");
    }
    if (join() == 0) {
        show("No saved connection works.");
        return 0;
    }
    if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_IP, &info) == 0) {
        show("Address: %s", info.ip);
    }
    if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_STRENGTH, &info) == 0) {
        show("Signal: %d%%", info.strength);
    }
    return 1;
}

static int server_main(SceSize size, void* arg)
{
    static uint8_t in[LT_MAX];

    while (!leave) {
        struct sockaddr_in from;
        socklen_t from_size = sizeof(from);
        const char* text;
        int text_size;
        int got = (int) sceNetInetRecvfrom(sock, in, sizeof(in), 0, (struct sockaddr*) &from, &from_size);

        if (got <= 0) {
            sceKernelDelayThread(10000);
            continue;
        }
        got = server_take(&server, in, got, &text, &text_size);
        if (got == 0) {
            continue;
        }
        calling = 0;
        sceNetInetSendto(sock, server.answer, (size_t) got, 0, (struct sockaddr*) &from, sizeof(from));
        if (text != NULL && line_in - line_out < LINES) {
            char* line = lines[line_in % LINES];

            if (text_size > LINE_SIZE - 1) {
                text_size = LINE_SIZE - 1;
            }
            memcpy(line, text, (size_t) text_size);
            line[text_size] = '\0';
            line_in++;
        }
    }
    return 0;
}

// Stands in for the emulator: it takes all the time that the threads above leave, and fills the data cache.
static int load_main(SceSize size, void* arg)
{
    static volatile uint32_t memory[64 * 1024];
    uint32_t i = 0;

    while (!leave) {
        if (server.load) {
            i = (i + 16) % (64 * 1024);
            memory[i] = memory[i] * 31 + i;
        } else {
            sceKernelDelayThread(10000);
        }
    }
    return 0;
}

static void call_ps3(void)
{
    uint8_t hello[LT_HEAD] = { 0 };
    struct sockaddr_in to = { 0 };

    lt_put(hello, LINKTEST_MAGIC);
    lt_put(hello + 4, LT_HELLO);
    to.sin_len = sizeof(to);
    to.sin_family = AF_INET;
    to.sin_port = htons(LINKTEST_PORT);
    to.sin_addr.s_addr = 0xFFFFFFFF;
    sceNetInetSendto(sock, hello, sizeof(hello), 0, (struct sockaddr*) &to, sizeof(to));
}

static int open_socket(void)
{
    int on = 1;

    sock = sceNetInetSocket(AF_INET, SOCK_DGRAM, 0);
    return sock >= 0 && sceNetInetSetsockopt(sock, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on)) == 0;
}

int main(int argc, char** argv)
{
    SceCtrlData pad;
    unsigned before = 0;
    int ready, frame = 0;
    char* slash;

    start_thread("exit", exit_main, 0x11);
    pspDebugScreenInit();
    scePowerSetClockFrequency(333, 333, 166);
    snprintf(log_path, sizeof(log_path) - 16, "%s", argc > 0 ? argv[0] : "ms0:/");
    slash = strrchr(log_path, '/');
    strcpy(slash != NULL ? slash + 1 : log_path, "linktest.txt");
    show("Link delay test, PSP side (" __DATE__ " " __TIME__ ")");
    ready = start_network() && open_socket();
    if (ready) {
        // Without a port of its own yet, the socket cannot receive: the first call gives it one.
        call_ps3();
        start_thread("server", server_main, SERVER_PRIORITY);
        start_thread("load", load_main, LOAD_PRIORITY);
        show("Start the game on the PS3. X: test again. HOME: quit.\n");
    }
    while (!leave) {
        while (line_out != line_in) {
            show("%s", lines[line_out % LINES]);
            line_out++;
        }
        sceCtrlPeekBufferPositive(&pad, 1);
        if (ready && (pad.Buttons & ~before & PSP_CTRL_CROSS) && !calling) {
            pspDebugScreenClear();
            server.load = 0;
            calling = 1;
        }
        before = pad.Buttons;
        if (ready && calling && frame++ % 30 == 0) {
            call_ps3();
        }
        // The PSP must not go to sleep in the test.
        scePowerTick(0);
        sceDisplayWaitVblankStart();
    }
    if (ready) {
        sceNetInetClose(sock);
        sceNetApctlDisconnect();
    }
    sceKernelExitGame();
    return 0;
}
