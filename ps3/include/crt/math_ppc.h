// In place of the decomp's header of this name: MSL's float functions, on the PPE's own instructions and sdk/trig.c.
#ifndef CRT_MATH_PPC_H
#define CRT_MATH_PPC_H

#include "crt/math.h"
#include "dolphin/types.h"

#define FP_NAN       1
#define FP_INFINITE  2
#define FP_ZERO      3
#define FP_NORMAL    4
#define FP_SUBNORMAL 5

#define NAN (*(f32*) lbl_80478AC0)

f64 acos(f64 x);
f64 cos(f64 x);
f64 sin(f64 x);
f64 tan(f64 x);
f64 fmod(f64 x, f64 y);
f64 pow(f64 x, f64 y);
f32 ps3_sinf(f32 x);
f32 ps3_cosf(f32 x);

#define sinf ps3_sinf
#define cosf ps3_cosf
#define fabs(x) __builtin_fabs(x)
#define fabsf(x) __builtin_fabsf(x)

static inline f32 acosf(f32 x)
{
    return (f32) acos(x);
}

static inline f32 atan2f(f32 y, f32 x)
{
    return (f32) atan2(y, x);
}

static inline f32 fmodf(f32 x, f32 y)
{
    return (f32) fmod(x, y);
}

static inline f32 powf(f32 x, f32 y)
{
    return (f32) pow(x, y);
}

static inline f32 tanf(f32 x)
{
    return (f32) tan(x);
}

static inline s32 __fpclassifyf(f32 x)
{
    u32 bits;

    __builtin_memcpy(&bits, &x, sizeof(bits));
    switch (bits & 0x7F800000) {
    case 0x7F800000:
        return bits & 0x007FFFFF ? FP_NAN : FP_INFINITE;
    case 0:
        return bits & 0x007FFFFF ? FP_SUBNORMAL : FP_ZERO;
    }
    return FP_NORMAL;
}

#define fpclassify(x) __fpclassifyf((f32) (x))
#define isnan(x) ((x) != (x))

// MSL's: zero stays zero, and a negative x gives NaN, as fsqrts does.
static inline f32 sqrtf(f32 x)
{
    return __builtin_sqrtf(x);
}

#endif
