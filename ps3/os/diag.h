// Counters and states that the VI heartbeat logs once a second. Defined in intr.c.
#ifndef PS3_OS_DIAG_H
#define PS3_OS_DIAG_H

#define PS3_MAIN_WHERE 16

// 4-byte pointers in both pointer modes: the *_cell.c files are built without tools/ptr32.
typedef const char* Ps3Name __attribute__((mode(SI)));
typedef const void* Ps3Addr __attribute__((mode(SI)));

typedef struct Ps3Diag {
    // OSDisableInterrupts calls made by the main thread.
    volatile unsigned main_disables;
    // The return addresses up the main thread's stack at its last OSDisableInterrupts, innermost first: where a
    // stop happened (vi.c logs them once the main thread stops).
    volatile Ps3Addr main_where[PS3_MAIN_WHERE];
    volatile unsigned alarms, pad_reads, retrace_waits, card_calls;
    volatile unsigned dvd_reads, dvd_callbacks, arq_posts, arq_callbacks;
    // The DSP program: command lists run, voices mixed and the loudest sample; 32 kHz frames the AI had no data for.
    volatile unsigned dsp_lists, dsp_voices, dsp_peak, ai_missed;
    // The thread that holds the interrupt lock, by name; NULL when none does.
    volatile Ps3Name intr_owner;
    // The handler step that runs, by name; NULL outside the handlers.
    volatile Ps3Name intr_site;
    // What the GP thread waits for: 0 nothing, 1 ring data, 2 a display flip, 3 an RSX label.
    volatile unsigned gp_wait;
    // The GP thread's step (a name), the last opcode it read, and the backend's last draw: where it stopped.
    volatile Ps3Name gp_site;
    volatile unsigned gp_op, gp_draw;
    // The thread queue the main thread sleeps on (OSSleepThread), NULL while it runs.
    volatile Ps3Addr main_sleep;
    // Near the start of the main thread's stack, and the end of the running game thread's (NULL between them): vi.c
    // logs their return addresses once the main thread stops.
    volatile Ps3Addr main_stack, game_stack;
    // 1 while the GX producer waits for ring space.
    volatile unsigned ring_space_wait;
    volatile unsigned vblanks;
    // Connected pads, and the first one's PS3_PAD_* buttons (ps3/pad/pad_cell.h).
    volatile unsigned pads, pad0_buttons;
    // A/B switches of the renderer (gx/backend.c); 0 in normal play.
    volatile unsigned gx_ab;
    // Log each interrupt taken.
    volatile unsigned trace;
} Ps3Diag;

extern Ps3Diag ps3_diag;

#endif
