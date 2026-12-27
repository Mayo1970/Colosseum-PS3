// The audio port behind the AI: 2 channels, 48 kHz float, fed one block per event of the port.
#include <string.h>

#include <audio/audio.h>
#include <sys/event_queue.h>

#include "../os/sync.h"
#include "../os/udplog.h"
#include "aiout.h"

#define LEAD 4 // blocks written ahead of the one that plays

static audioPortConfig config;
static sys_event_queue_t queue;
static u32 port;

static void feed(void* arg)
{
    u32 next = 0;
    int started = 0;

    for (;;) {
        sys_event_t ev;
        u32 playing;

        if (sysEventQueueReceive(queue, &ev, 20000) != 0) {
            continue;
        }
        playing = (u32) *(volatile u64*) (uintptr_t) config.readIndex;
        if (!started) {
            next = (playing + 1) % config.numBlocks;
            started = 1;
        }
        while ((next + config.numBlocks - playing) % config.numBlocks <= LEAD && next != playing) {
            float block[PS3_AI_BLOCK * 2];

            ps3_ai_mix(block);
            memcpy((float*) (uintptr_t) config.audioDataStart + next * PS3_AI_BLOCK * 2, block, sizeof(block));
            next = (next + 1) % config.numBlocks;
        }
        if (next == playing) {
            started = 0;
        }
    }
}

int ps3_ai_out_start(void)
{
    audioPortParam params;
    sys_ipc_key_t key;

    memset(&params, 0, sizeof(params));
    params.numChannels = AUDIO_PORT_2CH;
    params.numBlocks = AUDIO_BLOCK_8;
    params.level = 1.0f;
    if (audioInit() != 0 || audioPortOpen(&params, &port) != 0 || audioGetPortConfig(port, &config) != 0 ||
        audioCreateNotifyEventQueue(&queue, &key) != 0 || audioSetNotifyEventQueue(key) != 0 ||
        audioPortStart(port) != 0)
    {
        ps3_log("ai: the audio port did not open\n");
        return 0;
    }
    return ps_thread_start(feed, NULL, "ai") == 0;
}
