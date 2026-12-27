// Between thread.c and intr.c, which owns the interrupt lock.
#ifndef PS3_OS_THREAD_H
#define PS3_OS_THREAD_H

#include <stdbool.h>

// With interrupts disabled: gives the lock up until any thread queue, suspend count or thread changes, or usec pass
// (0 for no limit). The caller checks its condition again.
void ps3_intr_wait_any(unsigned long long usec);
void ps3_intr_wake_all(void);

// True once another thread has cancelled the calling one, which must then end at its next wait.
bool ps3_thread_cancelled(void);
// With interrupts disabled; does not return.
void ps3_thread_end_cancelled(void);

#endif
