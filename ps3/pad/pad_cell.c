// DS3 pads through PSL1GHT's ioPad. See pad_cell.h.
#include "pad_cell.h"

#include <string.h>

#include <io/pad.h>

#include "../os/diag.h"
#include "../os/sync.h"

#define PORTS 7
#define MAX_READ 4

static PsMutex lock = PS_MUTEX_INIT;
static padData last[PORTS];
static bool pressure_on[PORTS];
static int read_port[MAX_READ] = { -1, -1, -1, -1 };
static int chan_port[MAX_READ] = { -1, -1, -1, -1 };

void ps3_pad_init(void)
{
    ioPadInit(PORTS);
}

#ifdef PS3_PADLOG
#include <stdlib.h>

#include "../os/udplog.h"

// Raw ioPad state per port: a line on connect, then on a button change or a move past PADLOG_STEP.
#define PADLOG_STEP 24

static padData logged[PORTS];
static bool log_seen[PORTS];

static bool moved(unsigned a, unsigned b)
{
    return abs((int) a - (int) b) >= PADLOG_STEP;
}

static void log_connect(int port, const padInfo* info)
{
    padInfo2 info2;
    padCapabilityInfo cap;

    memset(&info2, 0, sizeof(info2));
    memset(&cap, 0, sizeof(cap));
    ioPadGetInfo2(&info2);
    ioPadGetCapabilityInfo((u32) port, &cap);
    ps3_log("padlog: ioPad port %d connected: vid %04x pid %04x type %u cap %#x setting %#x capinfo %08x %08x\n",
            port, info->vendor_id[port], info->product_id[port], (unsigned) info2.device_type[port],
            (unsigned) info2.device_capability[port], (unsigned) info2.port_setting[port],
            (unsigned) cap.info[0], (unsigned) cap.info[1]);
}

static void log_data(int port, const padData* d)
{
    const padData* o = &logged[port];

    if (log_seen[port] && d->button[2] == o->button[2] && d->button[3] == o->button[3] &&
        !moved(d->ANA_L_H, o->ANA_L_H) && !moved(d->ANA_L_V, o->ANA_L_V) && !moved(d->ANA_R_H, o->ANA_R_H) &&
        !moved(d->ANA_R_V, o->ANA_R_V) && !moved(d->PRE_L1, o->PRE_L1) && !moved(d->PRE_R1, o->PRE_R1) &&
        !moved(d->PRE_L2, o->PRE_L2) && !moved(d->PRE_R2, o->PRE_R2))
    {
        return;
    }
    log_seen[port] = true;
    logged[port] = *d;
    ps3_log("padlog: ioPad port %d len %d btn %04x %04x L %3u,%3u R %3u,%3u pre L1 %3u R1 %3u L2 %3u R2 %3u "
            "X %3u Sq %3u\n",
            port, (int) d->len, d->button[2], d->button[3], d->ANA_L_H, d->ANA_L_V, d->ANA_R_H, d->ANA_R_V,
            d->PRE_L1, d->PRE_R1, d->PRE_L2, d->PRE_R2, d->PRE_CROSS, d->PRE_SQUARE);
}
#endif

static unsigned char digital(unsigned pressed)
{
    return pressed ? 255 : 0;
}

static void convert(const padData* d, Ps3Pad* p)
{
    // With pressure mode on, the pad sends the pressures after the sticks.
    bool pressures = d->len >= 20;

    p->connected = true;
    p->buttons = (d->BTN_LEFT ? PS3_PAD_LEFT : 0) | (d->BTN_RIGHT ? PS3_PAD_RIGHT : 0) |
                 (d->BTN_UP ? PS3_PAD_UP : 0) | (d->BTN_DOWN ? PS3_PAD_DOWN : 0) |
                 (d->BTN_CROSS ? PS3_PAD_CROSS : 0) | (d->BTN_CIRCLE ? PS3_PAD_CIRCLE : 0) |
                 (d->BTN_SQUARE ? PS3_PAD_SQUARE : 0) | (d->BTN_TRIANGLE ? PS3_PAD_TRIANGLE : 0) |
                 (d->BTN_L1 ? PS3_PAD_L1 : 0) | (d->BTN_R1 ? PS3_PAD_R1 : 0) | (d->BTN_L2 ? PS3_PAD_L2 : 0) |
                 (d->BTN_R2 ? PS3_PAD_R2 : 0) | (d->BTN_START ? PS3_PAD_START : 0) |
                 (d->BTN_SELECT ? PS3_PAD_SELECT : 0);
    p->lx = (unsigned char) d->ANA_L_H;
    p->ly = (unsigned char) d->ANA_L_V;
    p->rx = (unsigned char) d->ANA_R_H;
    p->ry = (unsigned char) d->ANA_R_V;
    p->l2 = pressures ? (unsigned char) d->PRE_L2 : digital(d->BTN_L2);
    p->r2 = pressures ? (unsigned char) d->PRE_R2 : digital(d->BTN_R2);
    p->cross = pressures ? (unsigned char) d->PRE_CROSS : digital(d->BTN_CROSS);
    p->square = pressures ? (unsigned char) d->PRE_SQUARE : digital(d->BTN_SQUARE);
}

void ps3_pad_read(Ps3Pad* pads, int n)
{
    padInfo info;
    int port, c, used = 0;

    memset(pads, 0, sizeof(*pads) * (size_t) n);
    ps_mutex_lock(&lock);
    if (ioPadGetInfo(&info) == 0) {
        // A GameCube channel is a fixed port: a pad keeps its channel while others come and go.
        for (c = 0; c < MAX_READ; c++) {
            if (chan_port[c] >= 0 && !info.status[chan_port[c]]) {
                chan_port[c] = -1;
            }
        }
        for (port = 0; port < PORTS; port++) {
            padData d;

            if (!info.status[port]) {
#ifdef PS3_PADLOG
                if (pressure_on[port]) {
                    ps3_log("padlog: ioPad port %d disconnected\n", port);
                }
                log_seen[port] = false;
#endif
                pressure_on[port] = false;
                memset(&last[port], 0, sizeof(last[port]));
                continue;
            }
            if (!pressure_on[port]) {
#ifdef PS3_PADLOG
                log_connect(port, &info);
#endif
                ioPadSetPressMode((u32) port, 1);
                pressure_on[port] = true;
            }
            // len 0: nothing changed since the last read.
            if (ioPadGetData((u32) port, &d) == 0 && d.len > 0) {
                last[port] = d;
#ifdef PS3_PADLOG
                log_data(port, &d);
#endif
            }
            for (c = 0; c < MAX_READ && chan_port[c] != port; c++) {
            }
            if (c == MAX_READ) {
                for (c = 0; c < MAX_READ && chan_port[c] >= 0; c++) {
                }
                if (c < MAX_READ) {
                    chan_port[c] = port;
                }
            }
        }
    }
    for (c = 0; c < MAX_READ; c++) {
        read_port[c] = c < n ? chan_port[c] : -1;
        if (read_port[c] >= 0) {
            convert(&last[read_port[c]], &pads[c]);
            used++;
        }
    }
    ps3_diag.pads = (unsigned) used;
    ps3_diag.pad0_buttons = n > 0 ? pads[0].buttons : 0;
    ps_mutex_unlock(&lock);
}

void ps3_pad_rumble(int index, bool on)
{
    padActParam act;
    int port;

    ps_mutex_lock(&lock);
    port = index >= 0 && index < MAX_READ ? read_port[index] : -1;
    if (port >= 0) {
        memset(&act, 0, sizeof(act));
        act.small_motor = on ? 1 : 0;
        act.large_motor = on ? 160 : 0;
        ioPadSetActDirect((u32) port, &act);
    }
    ps_mutex_unlock(&lock);
}
