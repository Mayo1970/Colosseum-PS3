// The SDK's VI calls on the PS3 display. Each vertical blank raises the retrace interrupt: the game's callbacks
// run around it, and a flushed frame buffer goes to the GP thread to be shown (the RSX belongs to that thread).
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include <dolphin/os.h>
#include <dolphin/vi.h>

#include "../pad/menu.h"
#include "../pad/pad.h"
#include "../gx/backend.h"
#include "../gx/gp.h"
#include "../gx/rsxdev.h"
#include "../os/diag.h"
#include "../os/intr.h"
#include "../os/options.h"
#include "../os/prof.h"
#include "../os/sync.h"
#include "../os/sys.h"

#define GP_RING_SIZE (1u << 20)

static VIRetraceCallback pre_callback;
static VIRetraceCallback post_callback;
static OSThreadQueue retrace_queue;
static volatile u32 retrace_count;
static void* next_buffer;
static bool flush_pending;
static bool black = true;

static void raise_retrace(void)
{
    ps3_diag.vblanks++;
    ps3_intr_raise(PS3_INTR_VI);
}

static void retrace(void)
{
    u32 count = ++retrace_count;

    if (count == 1) {
        OSReport("VI: first retrace\n");
    }
    ps3_diag.intr_site = "pad sampling callback";
    ps3_pad_sampled();
    ps3_diag.intr_site = "VI pre-retrace callback";
    if (pre_callback != NULL) {
        pre_callback(count);
    }
    ps3_diag.intr_site = "VI present";
    if (flush_pending) {
        flush_pending = false;
        if (!black && next_buffer != NULL) {
            gp_post_present(OSCachedToPhysical(next_buffer));
        }
    }
    ps3_diag.intr_site = "VI post-retrace callback";
    if (post_callback != NULL) {
        post_callback(count);
    }
    ps3_diag.intr_site = "VI wakeup";
    OSWakeupThread(&retrace_queue);
    ps3_diag.intr_site = "VI XMB poll";
    if (ps3_sys_poll()) {
        gp_stop();
        ps3_sys_exit();
    }
    gx_rsx_set_overlay(ps3_sys_overlay());
}

void ps3_tasks_log(u32 n); // game/tasks.c
void ps3_sounds_log(u32 n); // game/sounds.c

// The share of the last second each GP and main thread phase took (prof.h), and the draw counts behind them.
static void log_profile(u32 n, const GpStats* gs, const GxRsxStats* rs)
{
    static uint64_t last_now, last[PROF_COUNT], last_bytes;
    static u32 last_draws, last_batchable, last_reuses, last_reloads, last_vp, last_uploads, last_presents;
    static u32 last_batched, last_rsx, last_hits, last_builds, last_runs, last_evictions, last_tex_hashes;
    static u32 last_tex_evictions, last_tex_waits, last_tex_failures, last_indirect, last_tev_setups, last_tev_builds;
    static u32 last_spu_jobs, last_spu_ppe, last_spu_waits;
    static uint64_t last_spu_ticks, last_tx_ticks;
    static u32 last_updates, last_update_rows, last_distortions, last_envmaps, last_cameras, last_dropped;
    uint64_t now = ps3_prof_now(), d[PROF_COUNT], span = now - last_now, other;
    u32 pm[PROF_COUNT], i;

    for (i = 0; i < PROF_COUNT; i++) {
        uint64_t v = ps3_prof.ticks[i];

        d[i] = v - last[i];
        last[i] = v;
        pm[i] = span != 0 ? (u32) (d[i] * 1000 / span) : 0;
    }
    other = d[PROF_DRAW_TEV] + d[PROF_DRAW_XF] + d[PROF_DRAW_STATE] + d[PROF_DRAW_VTX] + d[PROF_DRAW_CONST] +
            d[PROF_DRAW_TEX];
    other = d[PROF_DRAW] > other ? d[PROF_DRAW] - other : 0;
    if (last_now != 0) {
        // Per mille of the second; RSX waits partly fall inside the draw phases (ring fences, evictions).
        OSReport("heartbeat %u: GP per mille: draws %u (TEV %u, XF %u, state %u, vertices %u, constants %u, "
                 "textures %u, RSX commands %u), EFB copies %u, presents %u (flip waits %u); waits for data %u, "
                 "for RSX labels %u; main: asleep %u, ring full %u; per second: %u presents, %u draws, %u with no "
                 "register write since the last, %u batched, %u RSX draws, %u with the last draw's state, %u XF "
                 "reloads, %u VP loads, %u texture uploads of %u KB\n",
                 n, pm[PROF_DRAW], pm[PROF_DRAW_TEV], pm[PROF_DRAW_XF], pm[PROF_DRAW_STATE], pm[PROF_DRAW_VTX],
                 pm[PROF_DRAW_CONST], pm[PROF_DRAW_TEX], (u32) (span != 0 ? other * 1000 / span : 0),
                 pm[PROF_COPY], pm[PROF_PRESENT], pm[PROF_GP_FLIP], pm[PROF_GP_IDLE], pm[PROF_GP_RSX],
                 pm[PROF_MAIN_SLEEP], pm[PROF_MAIN_RING], rs->presents - last_presents, gs->draws - last_draws,
                 ps3_prof.batchable - last_batchable, ps3_prof.batched - last_batched, rs->rsx_draws - last_rsx,
                 ps3_prof.state_reuses - last_reuses,
                 ps3_prof.xf_reloads - last_reloads, rs->vp_loads - last_vp,
                 rs->texture_uploads - last_uploads, (u32) ((ps3_prof.upload_bytes - last_bytes) >> 10));
        // OSReport keeps 511 characters: the caches get their own line.
        OSReport("heartbeat %u: per second: display lists: %u drawn from the vertex cache, %u converted, %u run as "
                 "commands, %u evicted; textures: %u hashes, %u evicted, %u waits, %u not found; %u indirect TEVs; "
                 "TEV setups %u, %u built; vertex jobs: %u on the SPU, %u on the PPE, %u waits (%u per mille)\n",
                 n, ps3_prof.list_hits - last_hits, ps3_prof.list_builds - last_builds, ps3_prof.list_runs - last_runs,
                 ps3_prof.list_evictions - last_evictions, ps3_prof.tex_hashes - last_tex_hashes,
                 ps3_prof.tex_evictions - last_tex_evictions, ps3_prof.tex_waits - last_tex_waits,
                 ps3_prof.tex_failures - last_tex_failures, ps3_prof.indirect_tevs - last_indirect,
                 ps3_prof.tev_setups - last_tev_setups, ps3_prof.tev_builds - last_tev_builds,
                 ps3_prof.spu_jobs - last_spu_jobs, ps3_prof.spu_ppe - last_spu_ppe,
                 ps3_prof.spu_waits - last_spu_waits,
                 (u32) (span != 0 ? (ps3_prof.spu_wait_ticks - last_spu_ticks) * 1000 / span : 0));
        OSReport("heartbeat %u: main per mille: particles move %u, draw %u; models move %u, draw %u; distortion %u "
                 "(%u passes), environment map %u (%u passes); waits for the draws' end %u; texture updates: %u, %u "
                 "tile rows, SPU waits %u per mille; sprite cameras: %u, %u not used\n",
                 n, pm[PROF_GAME_PARTICLE_MOVE], pm[PROF_GAME_PARTICLE_DRAW], pm[PROF_GAME_MODEL_MOVE],
                 pm[PROF_GAME_MODEL_DRAW], pm[PROF_GAME_DISTORTION], ps3_prof.distortions - last_distortions,
                 pm[PROF_GAME_ENVMAP], ps3_prof.envmaps - last_envmaps, pm[PROF_MAIN_WAIT],
                 ps3_prof.tex_updates - last_updates, ps3_prof.tex_update_rows - last_update_rows,
                 (u32) (span != 0 ? (ps3_prof.tx_wait_ticks - last_tx_ticks) * 1000 / span : 0),
                 ps3_prof.cameras - last_cameras, ps3_prof.cameras_dropped - last_dropped);
    }
    last_tev_setups = ps3_prof.tev_setups;
    last_tev_builds = ps3_prof.tev_builds;
    last_spu_jobs = ps3_prof.spu_jobs;
    last_spu_ppe = ps3_prof.spu_ppe;
    last_spu_waits = ps3_prof.spu_waits;
    last_spu_ticks = ps3_prof.spu_wait_ticks;
    last_tx_ticks = ps3_prof.tx_wait_ticks;
    last_updates = ps3_prof.tex_updates;
    last_update_rows = ps3_prof.tex_update_rows;
    last_distortions = ps3_prof.distortions;
    last_envmaps = ps3_prof.envmaps;
    last_cameras = ps3_prof.cameras;
    last_dropped = ps3_prof.cameras_dropped;
    last_tex_hashes = ps3_prof.tex_hashes;
    last_tex_evictions = ps3_prof.tex_evictions;
    last_tex_waits = ps3_prof.tex_waits;
    last_tex_failures = ps3_prof.tex_failures;
    last_indirect = ps3_prof.indirect_tevs;
    last_hits = ps3_prof.list_hits;
    last_builds = ps3_prof.list_builds;
    last_runs = ps3_prof.list_runs;
    last_evictions = ps3_prof.list_evictions;
    last_now = now;
    last_draws = gs->draws;
    last_batchable = ps3_prof.batchable;
    last_batched = ps3_prof.batched;
    last_rsx = rs->rsx_draws;
    last_reuses = ps3_prof.state_reuses;
    last_reloads = ps3_prof.xf_reloads;
    last_vp = rs->vp_loads;
    last_uploads = rs->texture_uploads;
    last_presents = rs->presents;
    last_bytes = ps3_prof.upload_bytes;
}

// The words of the size bytes below top that can be return addresses or links to other frames, lowest first, for
// ppu-addr2line on colosseum.elf. Dead frames show up too.
static void log_stack_words(const char* name, const void* top, u32 size)
{
    extern char __etext[];
    u32 end = (u32) (uintptr_t) top, at;
    char line[200];
    int len = 0;

    for (at = (end - size) & ~7u; at < end; at += 8) {
        u64 v = *(const volatile u64*) (uintptr_t) at;

        if ((v & 3) != 0 || !((v >= 0x10200 && v < (u32) (uintptr_t) __etext) || (v > at && v < end))) {
            continue;
        }
        len += snprintf(line + len, sizeof(line) - (size_t) len, " %x:%x", end - at, (u32) v);
        if (len > 160) {
            OSReport("stack %s %08x:%s\n", name, end, line);
            len = 0;
        }
    }
    if (len != 0) {
        OSReport("stack %s %08x:%s\n", name, end, line);
    }
}

// A main thread with no interrupt disable or retrace wait for five heartbeats, on no queue, has stopped (a long parse
// takes 2-3 s on the host): once per stop, the return addresses at its last OSDisableInterrupts, as the OSPanic stack.
static void log_main_stop(u32 n)
{
    static unsigned last_disables, last_waits, still;
    unsigned disables = ps3_diag.main_disables, waits = ps3_diag.retrace_waits;
    u32 top = (u32) (uintptr_t) ps3_diag.main_stack;
    char line[260];
    int len, i;

    if (disables != last_disables || waits != last_waits || ps3_diag.main_sleep != NULL) {
        last_disables = disables;
        last_waits = waits;
        still = 0;
        return;
    }
    if (++still != 5) {
        return;
    }
    len = snprintf(line, sizeof(line), "heartbeat %u: main stopped after OSDisableInterrupts from", n);
    for (i = 0; i < PS3_MAIN_WHERE && ps3_diag.main_where[i] != NULL; i++) {
        len += snprintf(line + len, sizeof(line) - (size_t) len, " %08x", (u32) (uintptr_t) ps3_diag.main_where[i]);
    }
    OSReport("%s\n", line);
    if (ps3_diag.game_stack != NULL) {
        log_stack_words("game thread", ps3_diag.game_stack, 32 << 10);
    }
    // Up to 1 KB more, for the frames of main and OSInit above it, but not past the page: the stack can end there.
    top = (top & 0xFFF) + 1024 > 0x1000 ? (top | 0xFFF) + 1 : top + 1024;
    log_stack_words("main", (const void*) (uintptr_t) top, 12 << 10);
}

// Once a second, apart from the interrupts: a log that stops means the process is gone, counts that stop
// name the part that is stuck.
static void heartbeat_main(void* arg)
{
    static PsMutex lock = PS_MUTEX_INIT;
    static PsCond cond = PS_COND_INIT;
    u32 n;

    ps_mutex_lock(&lock);
    for (n = 1;; n++) {
        static const char* const waits[] = { "nothing", "ring data", "a flip", "an RSX label" };
        const char* owner;
        char rsx[320];
        GpStats gs;
        GxRsxStats rs;

        ps_cond_timedwait(&cond, &lock, 1000000);
        ps3_options_write();
        owner = ps3_diag.intr_owner;
        gp_get_stats(&gs);
        gx_rsx_get_stats(&rs);
        OSReport("heartbeat %u: %u retraces; GP %u commands, %u draws; %u presents, %u dropped draws\n", n,
                 retrace_count, gs.commands, gs.draws, rs.presents, rs.dropped_draws);
        OSReport("heartbeat %u: main %u disables, %u retrace waits; %u alarms, %u pad reads, %u CARD calls; "
                 "DVD %u reads, %u callbacks; ARQ %u posts, %u callbacks\n",
                 n, ps3_diag.main_disables, ps3_diag.retrace_waits, ps3_diag.alarms, ps3_diag.pad_reads,
                 ps3_diag.card_calls, ps3_diag.dvd_reads, ps3_diag.dvd_callbacks, ps3_diag.arq_posts,
                 ps3_diag.arq_callbacks);
        OSReport("heartbeat %u: DSP %u lists, %u voices, peak %u; AI missed %u frames\n", n, ps3_diag.dsp_lists,
                 ps3_diag.dsp_voices, ps3_diag.dsp_peak, ps3_diag.ai_missed);
        ps3_diag.dsp_peak = 0;
        dev_debug_state(rsx, sizeof(rsx));
        dev_debug_dump_stall();
        OSReport("heartbeat %u: %u vblanks; GP waits for %s; producer waits for ring space %u; "
                 "interrupt lock: %s, at %s; %s; %u pads, buttons %#x\n",
                 n, ps3_diag.vblanks, waits[ps3_diag.gp_wait & 3], ps3_diag.ring_space_wait,
                 owner != NULL ? owner : "free", ps3_diag.intr_site != NULL ? ps3_diag.intr_site : "no handler",
                 rsx, ps3_diag.pads, ps3_diag.pad0_buttons);
        log_profile(n, &gs, &rs);
        ps3_tasks_log(n);
        ps3_sounds_log(n);
        {
            const void* q = ps3_diag.main_sleep;
            const char* site = ps3_diag.gp_site;

            OSReport("heartbeat %u: GP at %s, opcode %#x, draw %u; main sleeps on %s %p\n", n,
                     site != NULL ? site : "start", ps3_diag.gp_op, ps3_diag.gp_draw,
                     q == NULL ? "nothing" : q == &retrace_queue ? "the retrace queue" : "the queue at", q);
        }
        log_main_stop(n);
    }
}

void VIInit(void)
{
    static bool done;

    if (done) {
        return;
    }
    done = true;
    OSInitThreadQueue(&retrace_queue);
    // GXInit writes to the GP ring, so the GP starts here, before it.
    if (!gx_rsx_init()) {
        OSPanic(__FILE__, __LINE__, "the RSX did not start\n");
    }
    ps3_options_init();
    ps3_menu_init();
    gp_init(gx_rsx_backend(), GP_RING_SIZE);
    ps3_intr_set_handler(PS3_INTR_VI, retrace);
    dev_set_vblank(raise_retrace);
    ps_thread_start(heartbeat_main, NULL, "heartbeat");
}

VIRetraceCallback VISetPreRetraceCallback(VIRetraceCallback cb)
{
    BOOL enabled = OSDisableInterrupts();
    VIRetraceCallback old = pre_callback;

    pre_callback = cb;
    OSRestoreInterrupts(enabled);
    return old;
}

VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback cb)
{
    BOOL enabled = OSDisableInterrupts();
    VIRetraceCallback old = post_callback;

    post_callback = cb;
    OSRestoreInterrupts(enabled);
    return old;
}

void VIWaitForRetrace(void)
{
    ps3_diag.retrace_waits++;
    OSSleepThread(&retrace_queue);
}

// The RSX output mode is the XMB's; the backend scales the frame buffer to it.
void VIConfigure(GXRenderModeObj* rm) {}

void VIFlush(void)
{
    BOOL enabled = OSDisableInterrupts();

    flush_pending = true;
    OSRestoreInterrupts(enabled);
}

void VISetNextFrameBuffer(void* fb)
{
    BOOL enabled = OSDisableInterrupts();

    next_buffer = fb;
    OSRestoreInterrupts(enabled);
}

// Black keeps the last frame on the screen; no frame is shown before the game turns it off.
void VISetBlack(BOOL value)
{
    BOOL enabled = OSDisableInterrupts();

    black = value;
    gx_rsx_set_black(value != 0);
    OSRestoreInterrupts(enabled);
}

u32 VIGetRetraceCount(void)
{
    return retrace_count;
}

u32 VIGetNextField(void)
{
    return 0;
}

u32 VIGetTvFormat(void)
{
    return VI_NTSC;
}

// No component cable: the game does not offer progressive scan.
u32 VIGetDTVStatus(void)
{
    return 0;
}
