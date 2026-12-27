// MusyX's reverb and crosstalk in C: on the GameCube, hand-written paired-single assembly
// (src/musyx/runtime/reverb_candidate_80164520.c, which also has the structures).
#include <stddef.h>

#include <dolphin/types.h>

#define SAMPLES 160

typedef struct DelayLine {
    s32 in, out, length; // in bytes
    f32* data;
    f32 last;
} DelayLine;

typedef struct Reverb {
    DelayLine allpass[9], comb[9]; // three for each channel
    f32 allpass_coef;
    f32 comb_coef[9];
    f32 lowpass[3];
    f32 level, damping;
    s32 pre_delay;
    f32 crosstalk;
    f32* pre_line[3];
    f32* pre_ptr[3];
} Reverb;

_Static_assert(offsetof(Reverb, crosstalk) == 0x1A8 && offsetof(Reverb, pre_ptr) == 0x1B8, "MusyX's _SND_REVHI_WORK");

static f32 delay(DelayLine* d, f32 value)
{
    f32 old = d->last;

    d->data[d->in / 4] = value;
    d->last = d->data[d->out / 4];
    d->in = d->in + 4 == d->length ? 0 : d->in + 4;
    d->out = d->out + 4 == d->length ? 0 : d->out + 4;
    return old;
}

static f32 allpass(DelayLine* d, f32 k, f32 x)
{
    f32 v = k * d->last + x;

    return delay(d, v) - k * v;
}

void HandleReverb(s32* samples, Reverb* rv, s32 channel)
{
    DelayLine* comb = &rv->comb[channel * 3];
    DelayLine* ap = &rv->allpass[channel * 3];
    const f32* coef = &rv->comb_coef[channel * 3];
    f32 k = rv->allpass_coef;
    f32 wet = rv->level * 0.6f;
    f32 dry = 0.6f - wet;
    f32 low = rv->lowpass[channel];
    int i, c;

    for (i = 0; i < SAMPLES; i++) {
        f32 x = (f32) samples[i];
        f32 in = x;
        f32 y = 0.0f;

        // The original loses its advance of this pointer, so the pre-delay is one sample for every setting.
        if (rv->pre_delay != 0) {
            in = *rv->pre_ptr[channel];
            *rv->pre_ptr[channel] = x;
        }
        for (c = 0; c < 3; c++) {
            delay(&comb[c], coef[c] * comb[c].last + in);
            y += comb[c].last;
        }
        y = allpass(&ap[1], k, allpass(&ap[0], k, y));
        low = rv->damping * low + y * 0.3f;
        samples[i] = (s32) (wet * allpass(&ap[2], k, low) + dry * x);
    }
    rv->lowpass[channel] = low;
}

// Only the right side is scaled by 0.6, as in the original.
void DoCrossTalk(s32* l, s32* r, f32 cross, f32 direct)
{
    int i;

    for (i = 0; i < SAMPLES; i++) {
        f32 a = (f32) l[i];
        f32 b = (f32) r[i];

        l[i] = (s32) (a * direct + b * cross);
        r[i] = (s32) ((a * cross + b * direct) * 0.6f);
    }
}
