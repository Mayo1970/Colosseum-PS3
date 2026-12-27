// Forced into every decompiled source (Makefile): what CodeWarrior provides and GCC does not.
#ifndef PS3_GAME_H
#define PS3_GAME_H

typedef __SIZE_TYPE__ size_t;

// CodeWarrior's va_list keeps its layout; its argument area pointer holds GCC's va_list (os/va.c has __va_arg).
typedef struct {
    char gpr, fpr, reserved[2];
    char* args;
    char* unused;
} __Ps3Va;

#ifdef __cplusplus
static inline int __ps3_va_type(const double*) { return 3; }
static inline int __ps3_va_type(const void*) { return 1; }
#define _var_arg_typeof(T) (sizeof(T) == 8 && __ps3_va_type((T*) 0) == 1 ? 2 : __ps3_va_type((T*) 0))
#else
#define _var_arg_typeof(T) \
    (__builtin_types_compatible_p(T, double) || __builtin_types_compatible_p(T, float) ? 3 : sizeof(T) == 8 ? 2 : 1)
#endif
#define vsprintf ps3_vsprintf
#define vsnprintf ps3_vsnprintf
#define vprintf ps3_vprintf

// CodeWarrior's intrinsics (tools/cc.py renames the calls). __cntlzw(0) is 32.
static inline double __ps3_frsqrte(double x)
{
    double y;

    __asm__("frsqrte %0,%1" : "=d"(y) : "d"(x));
    return y;
}
static inline double __ps3_fabs(double x) { return __builtin_fabs(x); }
static inline float __ps3_fabsf(float x) { return __builtin_fabsf(x); }
static inline int __ps3_abs(int x) { return __builtin_abs(x); }
static inline int __ps3_cntlzw(unsigned int x)
{
    int n;

    __asm__("cntlzw %0,%1" : "=r"(n) : "r"(x));
    return n;
}

// The bus clock at 0x800000F8 (tools/cc.py turns both spellings of it into this variable).
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned int __OSBusClock;

// The write-gather pipe (gx_pipe.h): tools/cc.py turns "GXWGFifo.T = x" into __GXPut_T(x).
extern unsigned char* __GXPipeWp;
extern unsigned char* __GXPipeLimit;
extern void __GXPipeMakeRoom(void);
#ifdef __cplusplus
}
#endif

#define PS3_GX_PUT(name, T)                                    \
    static inline void __GXPut_##name(T x)                     \
    {                                                          \
        if (__builtin_expect(__GXPipeWp >= __GXPipeLimit, 0)) { \
            __GXPipeMakeRoom();                                \
        }                                                      \
        __builtin_memcpy(__GXPipeWp, &x, sizeof(T));           \
        __GXPipeWp += sizeof(T);                               \
    }
PS3_GX_PUT(u8, unsigned char)
PS3_GX_PUT(s8, signed char)
PS3_GX_PUT(u16, unsigned short)
PS3_GX_PUT(s16, short)
PS3_GX_PUT(u32, unsigned int)
PS3_GX_PUT(s32, int)
PS3_GX_PUT(f32, float)

#endif
