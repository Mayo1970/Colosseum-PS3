// MusyX's DSP program: runs one 5 ms command list and leaves its sound in the AI's next block. MusyX keeps the voices
// in the AX layout, so this is the mixer of the Melee port (audio/ax_spu.c), here on the PPU.
#include <stddef.h>
#include <string.h>

#include <dolphin/os.h>

#include "../os/diag.h"
#include "dsp.h"

#define FRAME_SAMPLES 160
#define MS_SAMPLES 32
#define ARAM_MASK 0xFFFFFF // ARAM addresses wrap at 16 MB

enum {
    CMD_SETUP = 0,
    CMD_DL_AND_VOL_MIX = 1,
    CMD_PB_ADDR = 2,
    CMD_PROCESS = 3,
    CMD_MIX_AUXA = 4,
    CMD_MIX_AUXB = 5,
    CMD_UPLOAD_LRS = 6,
    CMD_ADD_MAIN = 9,
    CMD_MORE = 13,
    CMD_OUTPUT = 14,
    CMD_END = 15,
    CMD_MIX_AUXB_LR = 16,
    CMD_SET_OPPOSITE_LR = 17,
};

enum { MIXER_AUXA = 1, MIXER_AUXB = 2, MIXER_SURROUND = 4, MIXER_RAMP = 8, MIXER_DPL2 = 0x10 };
enum { FORMAT_ADPCM = 0x00, FORMAT_PCM16 = 0x0A, FORMAT_PCM8 = 0x19 };
enum { SRC_NEAREST = 2 };
enum { MAIN = 0, AUXA = 3, AUXB = 6 }; // the first of a group's left, right and surround buffers

// MusyX's _PB; the fields of the AX layout that this mixer does not read are the pads.
typedef struct Voice {
    u16 next_hi, next_lo, this_hi, this_lo;
    u16 src_type, coef_select, mixer, running, is_stream;
    struct {
        u16 l, dl, r, dr, al, dal, ar, dar, bl, dbl, br, dbr, bs, dbs, s, ds, as, das;
    } vol;
    struct {
        u16 on, history_hi, history_lo; // 32 samples
        u16 shift[2], target[2];        // left and right, 0 to 32 samples
    } itd;
    u16 updates[5], update_hi, update_lo;
    struct {
        s16 l, al, bl, r, ar, br, s, as, bs;
    } dpop;
    u16 envelope, envelope_delta;
    u16 fir[3];
    u16 looping, format, loop_hi, loop_lo, end_hi, end_lo, cur_hi, cur_lo;
    s16 coefs[16];
    u16 gain, pred_scale;
    s16 yn1, yn2;
    u16 ratio_hi, ratio_lo, frac;
    s16 last[4];
    u16 loop_pred_scale;
    s16 loop_yn1, loop_yn2;
    u16 loop_count;
} Voice;

_Static_assert(offsetof(Voice, envelope) == 0x32 * 2, "MusyX patches the envelope as word 0x32");
_Static_assert(offsetof(Voice, ratio_hi) == 0x53 * 2, "MusyX patches the pitch as word 0x53");
_Static_assert(sizeof(Voice) == 0xBC, "the size of MusyX's _PB");

extern u8* ps3_aram;

static s32 buf[9][FRAME_SAMPLES];

static s32 clamp16(s32 v)
{
    return v < -0x7FFF ? -0x7FFF : v > 0x7FFF ? 0x7FFF : v;
}

static void* pointer(const u16* w)
{
    return (void*) (__UINTPTR_TYPE__) ((u32) w[0] << 16 | w[1]);
}

// The accelerator: decodes the next sample and acts on the end address as the DSP program did.
static s32 next_sample(Voice* v, u32* cur, u32 end)
{
    u32 step = 2;
    s32 s;

    switch (v->format) {
    case FORMAT_ADPCM: {
        const s16* c;
        s32 n;

        if ((*cur & 15) == 0) {
            v->pred_scale = ps3_aram[(*cur >> 1) & ARAM_MASK];
            *cur += 2;
        }
        step = (end & 15) == 0 ? 1 : (end & 15) == 1 ? 0 : 2;
        n = ps3_aram[(*cur >> 1) & ARAM_MASK];
        n = (*cur & 1) ? n & 15 : n >> 4;
        n = (n ^ 8) - 8;
        c = &v->coefs[((v->pred_scale >> 4) & 7) * 2];
        s = clamp16(n * (1 << (v->pred_scale & 15)) + ((0x400 + c[0] * v->yn1 + c[1] * v->yn2) >> 11));
        break;
    }
    case FORMAT_PCM16:
        s = (s16) (ps3_aram[(*cur * 2) & ARAM_MASK] << 8 | ps3_aram[(*cur * 2 + 1) & ARAM_MASK]);
        break;
    case FORMAT_PCM8:
        s = (s16) (ps3_aram[*cur & ARAM_MASK] << 8);
        break;
    default:
        return 0;
    }
    v->yn2 = v->yn1;
    v->yn1 = (s16) s;
    *cur += 1;
    if (*cur == end + step - 1) {
        *cur = (u32) v->loop_hi << 16 | v->loop_lo;
        if (!v->looping) {
            v->running = 0;
        } else {
            v->pred_scale = v->loop_pred_scale;
            if (v->is_stream) {
                // The history goes on over a stream's loop; MusyX reads the count to follow a virtual sample.
                v->loop_count++;
            } else {
                v->yn1 = v->loop_yn1;
                v->yn2 = v->loop_yn2;
            }
        }
    }
    return s;
}

// Resamples with linear interpolation, also for the DSP's 4-tap filters, as Dolphin's AX does.
static void read_samples(Voice* v, s32* out)
{
    u32 cur = (u32) v->cur_hi << 16 | v->cur_lo;
    u32 end = (u32) v->end_hi << 16 | v->end_lo;
    int i;

    if (v->src_type == SRC_NEAREST) {
        for (i = 0; i < MS_SAMPLES; i++) {
            out[i] = next_sample(v, &cur, end);
        }
        for (i = 0; i < 4; i++) {
            v->last[i] = (s16) out[MS_SAMPLES - 4 + i];
        }
    } else {
        u32 ratio = (u32) v->ratio_hi << 16 | v->ratio_lo;
        u32 pos = v->frac;
        s32 h[4] = { v->last[0], v->last[1], v->last[2], v->last[3] };

        for (i = 0; i < MS_SAMPLES; i++) {
            pos += ratio;
            while (pos >= 0x10000) {
                h[0] = h[1];
                h[1] = h[2];
                h[2] = h[3];
                h[3] = next_sample(v, &cur, end);
                pos -= 0x10000;
            }
            out[i] = h[0] + (((h[1] - h[0]) * (s32) (pos >> 1)) >> 15);
        }
        for (i = 0; i < 4; i++) {
            v->last[i] = (s16) h[i];
        }
        v->frac = (u16) pos;
    }
    v->cur_hi = (u16) (cur >> 16);
    v->cur_lo = (u16) cur;
}

static void mix(s32* out, const s32* in, u16* vol, s16* dpop, int ramp)
{
    u16 level = vol[0];
    u16 delta = ramp ? vol[1] : 0;
    s32 s = 0;
    int i;

    for (i = 0; i < MS_SAMPLES; i++) {
        s = clamp16((in[i] * (s32) level) >> 15);
        out[i] += s;
        level += delta;
    }
    vol[0] = level;
    *dpop = (s16) s;
}

// s delayed for one ear, from line: the 32 samples before s, then s. The delay moves by up to 1 sample in a
// millisecond, over all of it, so it makes no click.
static void delay(const s32* line, s32* out, u16* shift, u16 target)
{
    s32 d = *shift > MS_SAMPLES ? MS_SAMPLES : *shift;
    s32 to = target > MS_SAMPLES ? MS_SAMPLES : target;
    s32 step = to > d ? 1 : to < d ? -1 : 0;
    const s32* from = line + MS_SAMPLES - d;
    int i;

    for (i = 0; i < MS_SAMPLES; i++) {
        out[i] = from[i] + (from[i - step] - from[i]) * (i + 1) / MS_SAMPLES;
    }
    *shift = (u16) (d + step);
}

static void mix_voice_ms(Voice* v, int at)
{
    s32 line[2 * MS_SAMPLES], ears[2][MS_SAMPLES];
    s32* const s = line + MS_SAMPLES;
    const s32 *l = s, *r = s;
    int ramp = v->mixer & MIXER_RAMP;
    int i;

    if (!v->running) {
        return;
    }
    read_samples(v, s);
    for (i = 0; i < MS_SAMPLES; i++) {
        s[i] = clamp16((s[i] * (s32) v->envelope) >> 15);
        v->envelope += v->envelope_delta;
    }
    if (v->itd.on) {
        s16* history = pointer(&v->itd.history_hi);

        for (i = 0; i < MS_SAMPLES; i++) {
            line[i] = history[i];
            history[i] = (s16) s[i];
        }
        delay(line, ears[0], &v->itd.shift[0], v->itd.target[0]);
        delay(line, ears[1], &v->itd.shift[1], v->itd.target[1]);
        l = ears[0];
        r = ears[1];
    }
    mix(buf[MAIN] + at, l, &v->vol.l, &v->dpop.l, ramp);
    mix(buf[MAIN + 1] + at, r, &v->vol.r, &v->dpop.r, ramp);
    if (v->mixer & MIXER_SURROUND) {
        mix(buf[MAIN + 2] + at, s, &v->vol.s, &v->dpop.s, ramp);
    }
    if (v->mixer & MIXER_AUXA) {
        mix(buf[AUXA] + at, l, &v->vol.al, &v->dpop.al, ramp);
        mix(buf[AUXA + 1] + at, r, &v->vol.ar, &v->dpop.ar, ramp);
        if (v->mixer & (MIXER_SURROUND | MIXER_DPL2)) {
            mix(buf[AUXA + 2] + at, s, &v->vol.as, &v->dpop.as, ramp);
        }
    }
    if (v->mixer & (MIXER_AUXB | MIXER_DPL2)) {
        mix(buf[AUXB] + at, l, &v->vol.bl, &v->dpop.bl, ramp);
        mix(buf[AUXB + 1] + at, r, &v->vol.br, &v->dpop.br, ramp);
        if (v->mixer & MIXER_SURROUND) {
            mix(buf[AUXB + 2] + at, s, &v->vol.bs, &v->dpop.bs, ramp);
        }
    }
}

static void mix_voices(Voice* v)
{
    while (v != NULL) {
        const u16* update = pointer(&v->update_hi);
        int ms;

        for (ms = 0; ms < 5; ms++) {
            int n;

            // An update names a word of the voice and its new value for this millisecond.
            for (n = v->updates[ms]; n > 0; n--, update += 2) {
                if (update[0] < sizeof(Voice) / 2) {
                    ((u16*) v)[update[0]] = update[1];
                }
            }
            mix_voice_ms(v, ms * MS_SAMPLES);
        }
        ps3_diag.dsp_voices++;
        v = pointer(&v->next_hi);
    }
}

// Each buffer starts from what stopped voices left, faded out to prevent a click.
static void setup(const u16* start)
{
    int b, i;

    for (b = 0; b < 9; b++, start += 3) {
        s32 value = (s32) ((u32) start[0] << 16 | start[1]);
        s32 delta = value != 0 ? (s16) start[2] : 0;

        for (i = 0; i < FRAME_SAMPLES; i++) {
            buf[b][i] = value;
            value += delta;
        }
    }
}

static void add(int first, int count, const s32* in)
{
    int b, i;

    for (b = first; b < first + count; b++, in += FRAME_SAMPLES) {
        for (i = 0; i < FRAME_SAMPLES; i++) {
            buf[b][i] += in[i];
        }
    }
}

static void add_scaled(const s32* in, const u16* volumes)
{
    int b, i;

    for (b = 0; b < 9; b++) {
        const s32* from = in + (b % 3) * FRAME_SAMPLES;
        s64 volume = volumes[b / 3];

        for (i = 0; i < FRAME_SAMPLES; i++) {
            buf[b][i] += (s32) ((from[i] * volume) >> 15);
        }
    }
}

static void set_opposite_lr(const s32* surround)
{
    int i;

    for (i = 0; i < FRAME_SAMPLES; i++) {
        buf[MAIN][i] = -surround[i];
        buf[MAIN + 1][i] = surround[i];
        buf[MAIN + 2][i] = 0;
    }
}

static void output(s32* surround, s16* out)
{
    u32 peak = ps3_diag.dsp_peak;
    int i;

    memcpy(surround, buf[MAIN + 2], sizeof(buf[0]));
    // The AI takes right, then left.
    for (i = 0; i < FRAME_SAMPLES; i++) {
        s32 r = clamp16(buf[MAIN + 1][i]);
        s32 l = clamp16(buf[MAIN][i]);

        out[i * 2] = (s16) r;
        out[i * 2 + 1] = (s16) l;
        r = r < 0 ? -r : r;
        l = l < 0 ? -l : l;
        peak = (u32) r > peak ? (u32) r : peak;
        peak = (u32) l > peak ? (u32) l : peak;
    }
    ps3_diag.dsp_peak = peak;
}

void ps3_dsp_run(const u16* cmd)
{
    Voice* voices = NULL;

    for (;;) {
        switch (*cmd++) {
        case CMD_SETUP:
            setup(pointer(cmd));
            cmd += 2;
            break;
        case CMD_DL_AND_VOL_MIX:
            add_scaled(pointer(cmd), cmd + 2);
            cmd += 5;
            break;
        case CMD_PB_ADDR:
            voices = pointer(cmd);
            cmd += 2;
            break;
        case CMD_PROCESS:
            mix_voices(voices);
            break;
        case CMD_MIX_AUXA:
            memcpy(pointer(cmd), buf[AUXA], 3 * sizeof(buf[0]));
            add(MAIN, 3, pointer(cmd + 2));
            cmd += 4;
            break;
        case CMD_MIX_AUXB:
            memcpy(pointer(cmd), buf[AUXB], 3 * sizeof(buf[0]));
            add(MAIN, 3, pointer(cmd + 2));
            cmd += 4;
            break;
        case CMD_MIX_AUXB_LR:
            memcpy(pointer(cmd), buf[AUXB], 2 * sizeof(buf[0]));
            add(MAIN, 2, pointer(cmd + 2));
            cmd += 4;
            break;
        case CMD_UPLOAD_LRS:
            memcpy(pointer(cmd), buf[MAIN], 3 * sizeof(buf[0]));
            cmd += 2;
            break;
        case CMD_SET_OPPOSITE_LR:
            set_opposite_lr(pointer(cmd));
            cmd += 2;
            break;
        case CMD_ADD_MAIN:
            add(MAIN, 3, pointer(cmd));
            cmd += 2;
            break;
        case CMD_MORE:
            cmd = pointer(cmd);
            break;
        case CMD_OUTPUT:
            output(pointer(cmd), pointer(cmd + 2));
            cmd += 4;
            break;
        case CMD_END:
            ps3_diag.dsp_lists++;
            return;
        default:
            OSReport("dsp: unknown command %u\n", cmd[-1]);
            return;
        }
    }
}
