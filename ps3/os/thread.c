// OS threads on lv2 threads. They run side by side here: the GameCube's priorities do not hold the others back.
// Interrupts, thread queues and the lock that both use are in intr.c.
#include <stdbool.h>
#include <stdlib.h>

#include <dolphin/os.h>

#include "prof.h"
#include "sync.h"
#include "thread.h"

typedef struct Record {
    struct Record* next;
    OSThread* thread;
    void* (*func)(void*);
    void* param;
    bool started, cancelled, ended;
} Record;

static OSThread main_thread = { .state = OS_THREAD_STATE_RUNNING, .priority = 16, .base = 16 };
static __thread Record* current;
static Record* records;

OSThread* OSGetCurrentThread(void)
{
    return current != NULL ? current->thread : &main_thread;
}

bool ps3_thread_cancelled(void)
{
    return current != NULL && current->cancelled;
}

// With interrupts disabled.
static Record* find(const OSThread* thread)
{
    Record* r;

    for (r = records; r != NULL; r = r->next) {
        if (r->thread == thread && !r->cancelled && !r->ended) {
            return r;
        }
    }
    return NULL;
}

static void finish(Record* r, void* value)
{
    Record** p;

    OSDisableInterrupts();
    r->ended = true;
    if (!r->cancelled) {
        r->thread->val = value;
        r->thread->state = r->thread->attr & OS_THREAD_ATTR_DETACH ? 0 : OS_THREAD_STATE_MORIBUND;
    }
    for (p = &records; *p != r; p = &(*p)->next) {}
    *p = r->next;
    ps3_intr_wake_all();
    current = NULL;
    OSEnableInterrupts();
    free(r);
    ps_thread_exit();
}

void ps3_thread_end_cancelled(void)
{
    finish(current, NULL);
}

void OSExitThread(void* value)
{
    if (current != NULL) {
        finish(current, value);
    }
}

static void entry(void* arg)
{
    current = arg;
    finish(current, current->func(current->param));
}

// The thread runs on its own lv2 stack; stack and priority are the GameCube's.
int OSCreateThread(OSThread* thread, void* (*func)(void*), void* param, void* stack, unsigned int stackSize,
                   int priority, unsigned short attr)
{
    Record* r = calloc(1, sizeof(*r));
    BOOL level;

    if (r == NULL) {
        return FALSE;
    }
    r->thread = thread;
    r->func = func;
    r->param = param;
    thread->state = OS_THREAD_STATE_READY;
    thread->attr = attr;
    thread->suspend = 1;
    thread->priority = thread->base = priority;
    thread->val = NULL;
    thread->mutex = NULL;
    thread->queueMutex.head = thread->queueMutex.tail = NULL;
    level = OSDisableInterrupts();
    r->next = records;
    records = r;
    OSRestoreInterrupts(level);
    return TRUE;
}

s32 OSResumeThread(OSThread* thread)
{
    BOOL level = OSDisableInterrupts();
    s32 old = thread->suspend;
    Record* r;

    if (old > 0 && --thread->suspend == 0) {
        r = find(thread);
        if (r != NULL && !r->started) {
            r->started = true;
            thread->state = OS_THREAD_STATE_RUNNING;
            if (ps_thread_start(entry, r, "OSThread") != 0) {
                OSReport("OSResumeThread: the thread did not start\n");
            }
        }
        ps3_intr_wake_all();
    }
    OSRestoreInterrupts(level);
    return old;
}

// A thread stops itself here. Another one goes on until it sleeps or suspends itself.
s32 OSSuspendThread(OSThread* thread)
{
    BOOL level = OSDisableInterrupts();
    s32 old = thread->suspend++;

    while (current != NULL && current->thread == thread && thread->suspend > 0) {
        ps3_intr_wait_any(0);
    }
    OSRestoreInterrupts(level);
    return old;
}

BOOL OSIsThreadSuspended(OSThread* thread)
{
    return thread->suspend > 0;
}

BOOL OSIsThreadTerminated(OSThread* thread)
{
    return thread->state == 0 || thread->state == OS_THREAD_STATE_MORIBUND;
}

// Waits for the end of the thread: its caller frees what the thread reads and writes.
void OSCancelThread(OSThread* thread)
{
    BOOL level = OSDisableInterrupts();
    Record* r = find(thread);
    Record** p;
    int tries;

    thread->state = 0;
    if (r != NULL) {
        r->cancelled = true;
        if (r == current) {
            ps3_thread_end_cancelled();
        }
        if (!r->started) {
            for (p = &records; *p != r; p = &(*p)->next) {}
            *p = r->next;
            free(r);
            OSRestoreInterrupts(level);
            return;
        }
        ps3_intr_wake_all();
        for (tries = 0; tries < 2000; tries++) {
            for (p = &records; *p != NULL && *p != r; p = &(*p)->next) {}
            if (*p == NULL) {
                break;
            }
            ps3_intr_wait_any(1000);
        }
        if (tries == 2000) {
            OSReport("OSCancelThread: the thread does not stop\n");
        }
    }
    OSRestoreInterrupts(level);
}

BOOL OSJoinThread(OSThread* thread, void* val)
{
    BOOL level = OSDisableInterrupts();
    BOOL ok;

    while (find(thread) != NULL) {
        ps3_intr_wait_any(0);
    }
    ok = thread->state == OS_THREAD_STATE_MORIBUND;
    if (ok) {
        thread->state = 0;
        if (val != NULL) {
            *(void**) val = thread->val;
        }
    }
    OSRestoreInterrupts(level);
    return ok;
}

void OSDetachThread(OSThread* thread)
{
    BOOL level = OSDisableInterrupts();

    thread->attr |= OS_THREAD_ATTR_DETACH;
    if (thread->state == OS_THREAD_STATE_MORIBUND) {
        thread->state = 0;
    }
    OSRestoreInterrupts(level);
}

void OSYieldThread(void)
{
    uint64_t t;

    if (ps3_thread_cancelled()) {
        OSDisableInterrupts();
        ps3_thread_end_cancelled();
    }
    t = ps3_prof_now();
    ps_thread_yield();
    ps3_prof_lap(PROF_MAIN_WAIT, &t);
}

BOOL OSSetThreadPriority(OSThread* thread, int priority)
{
    thread->priority = thread->base = priority;
    return TRUE;
}

int OSGetThreadPriority(OSThread* thread)
{
    return thread->base;
}

// The idle function (the crash screen's and the reset's) has no use without an idle thread.
OSThread* OSSetIdleFunction(void* func, void* param, void* stack, u32 size)
{
    return NULL;
}

s32 OSEnableScheduler(void)
{
    return 0;
}

s32 OSDisableScheduler(void)
{
    return 0;
}

int OSCheckActiveThreads(void)
{
    const Record* r;
    int n = 1;

    for (r = records; r != NULL; r = r->next) {
        n++;
    }
    return n;
}

// --- Mutexes, condition variables and message queues, over the thread queues ---

void OSInitMutex(struct OSMutex* m)
{
    OSInitThreadQueue(&m->queue);
    m->thread = NULL;
    m->count = 0;
}

void OSLockMutex(struct OSMutex* m)
{
    BOOL level = OSDisableInterrupts();
    OSThread* self = OSGetCurrentThread();

    while (m->thread != NULL && m->thread != self) {
        OSSleepThread(&m->queue);
    }
    m->thread = self;
    m->count++;
    OSRestoreInterrupts(level);
}

void OSUnlockMutex(struct OSMutex* m)
{
    BOOL level = OSDisableInterrupts();

    if (m->thread == OSGetCurrentThread() && --m->count == 0) {
        m->thread = NULL;
        OSWakeupThread(&m->queue);
    }
    OSRestoreInterrupts(level);
}

BOOL OSTryLockMutex(struct OSMutex* m)
{
    BOOL level = OSDisableInterrupts();
    OSThread* self = OSGetCurrentThread();
    BOOL ok = m->thread == NULL || m->thread == self;

    if (ok) {
        m->thread = self;
        m->count++;
    }
    OSRestoreInterrupts(level);
    return ok;
}

void OSInitCond(struct OSCond* c)
{
    OSInitThreadQueue(&c->queue);
}

void OSWaitCond(struct OSCond* c, struct OSMutex* m)
{
    BOOL level = OSDisableInterrupts();

    if (m->thread == OSGetCurrentThread()) {
        s32 count = m->count;

        m->count = 0;
        m->thread = NULL;
        OSWakeupThread(&m->queue);
        OSSleepThread(&c->queue);
        OSLockMutex(m);
        m->count = count;
    }
    OSRestoreInterrupts(level);
}

void OSSignalCond(struct OSCond* c)
{
    OSWakeupThread(&c->queue);
}

void OSInitMessageQueue(struct OSMessageQueue* q, void* messages, int count)
{
    OSInitThreadQueue(&q->queueSend);
    OSInitThreadQueue(&q->queueReceive);
    q->msgArray = messages;
    q->msgCount = count;
    q->firstIndex = 0;
    q->usedCount = 0;
}

int OSSendMessage(struct OSMessageQueue* q, void* message, int flags)
{
    BOOL level = OSDisableInterrupts();

    while (q->usedCount >= q->msgCount) {
        if (!(flags & 1)) {
            OSRestoreInterrupts(level);
            return FALSE;
        }
        OSSleepThread(&q->queueSend);
    }
    ((void**) q->msgArray)[(q->firstIndex + q->usedCount) % q->msgCount] = message;
    q->usedCount++;
    OSWakeupThread(&q->queueReceive);
    OSRestoreInterrupts(level);
    return TRUE;
}

int OSReceiveMessage(struct OSMessageQueue* q, void* message, int flags)
{
    BOOL level = OSDisableInterrupts();

    while (q->usedCount == 0) {
        if (!(flags & 1)) {
            OSRestoreInterrupts(level);
            return FALSE;
        }
        OSSleepThread(&q->queueReceive);
    }
    if (message != NULL) {
        *(void**) message = ((void**) q->msgArray)[q->firstIndex];
    }
    q->firstIndex = (q->firstIndex + 1) % q->msgCount;
    q->usedCount--;
    OSWakeupThread(&q->queueSend);
    OSRestoreInterrupts(level);
    return TRUE;
}
