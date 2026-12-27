// The auxiliary RAM as a block of main memory, and the SDK's queue of transfers to and from it. A transfer is made
// at once; its callback comes as the ARAM interrupt.
#include <malloc.h>
#include <string.h>

#include <dolphin/os.h>

#include "../os/diag.h"
#include "../os/intr.h"
#include "../os/mem.h"

#define ARAM_SIZE (16u << 20)
#define ARAM_BASE 0x4000 // the SDK's own area comes first
#define CHUNK_SIZE 4096

typedef struct ARQRequest {
    struct ARQRequest* next;
    u32 owner, type, priority, source, dest, length;
    void (*callback)(u32 request);
} ARQRequest;

u8* ps3_aram;

static ARQRequest* first;
static ARQRequest** last = &first;

static void dispatch(void)
{
    ARQRequest* r;

    while ((r = first) != NULL) {
        first = r->next;
        if (first == NULL) {
            last = &first;
        }
        ps3_diag.arq_callbacks++;
        r->callback((u32) (__UINTPTR_TYPE__) r);
    }
}

u32 ARInit(u32* stack, u32 count)
{
    if (ps3_aram == NULL) {
        ps3_aram = memalign(128, ARAM_SIZE);
        if (ps3_aram == NULL) {
            OSPanic(__FILE__, __LINE__, "no memory for the ARAM\n");
        }
        memset(ps3_aram, 0, ARAM_SIZE);
        ps3_intr_set_handler(PS3_INTR_ARAM, dispatch);
    }
    return ARAM_BASE;
}

u32 ARGetBaseAddress(void)
{
    return ARAM_BASE;
}

u32 ARGetSize(void)
{
    return ARAM_SIZE;
}

u32 ARGetDMAStatus(void)
{
    return 0;
}

void ARQInit(void) {}

u32 ARQGetChunkSize(void)
{
    return CHUNK_SIZE;
}

void ARQPostRequest(ARQRequest* r, u32 owner, u32 type, u32 priority, u32 source, u32 dest, u32 length,
                    void (*callback)(u32 request))
{
    u32 aram = type == 0 ? dest : source;
    u8* mram = (u8*) (__UINTPTR_TYPE__) (type == 0 ? source : dest);
    BOOL level = OSDisableInterrupts();

    ps3_diag.arq_posts++;
    r->next = NULL;
    r->owner = owner;
    r->type = type;
    r->priority = priority;
    r->source = source;
    r->dest = dest;
    r->length = length;
    r->callback = callback;
    if (aram >= ARAM_SIZE || length > ARAM_SIZE - aram) {
        OSReport("ARQPostRequest: %x bytes at %x are outside the ARAM\n", length, aram);
    } else if (type == 0) {
        memcpy(ps3_aram + aram, mram, length);
    } else {
        memcpy(mram, ps3_aram + aram, length);
        ps3_mem_written(mram, length);
    }
    if (callback != NULL) {
        *last = r;
        last = &r->next;
        ps3_intr_raise(PS3_INTR_ARAM);
    }
    OSRestoreInterrupts(level);
}
