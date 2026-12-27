// CodeWarrior's varargs over ELFv1's: every argument sits in its own 8-byte slot, a 32-bit value in the low half.
#include <stdio.h>

typedef struct {
    char gpr, fpr, reserved[2];
    char* args;
    char* unused;
} Ps3Va;

void* __va_arg(Ps3Va* list, unsigned char type)
{
    char* slot = list->args;

    list->args = slot + 8;
    return type == 1 ? slot + 4 : slot;
}

int ps3_vsprintf(char* buf, const char* fmt, Ps3Va* list)
{
    return vsprintf(buf, fmt, (__builtin_va_list) list->args);
}

int ps3_vsnprintf(char* buf, unsigned int size, const char* fmt, Ps3Va* list)
{
    return vsnprintf(buf, size, fmt, (__builtin_va_list) list->args);
}
