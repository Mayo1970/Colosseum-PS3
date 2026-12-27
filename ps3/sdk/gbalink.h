// A Game Boy Advance on the link cable, over Wi-Fi: a PSP that runs GBAdhoc's GameCube link build (gcn_wire.h).
// Commands go in batches, because one network round trip for each command is too slow. Standard C types only.
#ifndef PS3_SDK_GBALINK_H
#define PS3_SDK_GBALINK_H

#include <stdbool.h>
#include <stdint.h>

enum { GBA_STATUS = 0x00, GBA_READ = 0x14, GBA_WRITE = 0x15, GBA_RESET = 0xFF };

typedef struct GbaOp {
    // GBA_STATUS repeats until (stat & mask) == want; any other command that does not match ends the batch.
    uint8_t cmd, mask, want, stat;
    uint32_t word; // the first byte on the cable is the highest
} GbaOp;

// The first states are GBAdhoc's (joybus.h).
enum { GBA_IDLE, GBA_BUSY, GBA_OK, GBA_NO_ANSWER, GBA_TIMEOUT, GBA_MISMATCH, GBA_LOST };

void gba_link_init(void);
// True when a PSP was heard in the last few seconds.
bool gba_link_up(void);
// Sends a batch; a status may repeat for limit ms of the GBA's time. Returns its ticket, or 0: another batch runs, no
// PSP is up, or the batch is empty or too long.
unsigned gba_link_start(const GbaOp* ops, unsigned count, unsigned limit);
// Ends the running batch as GBA_LOST. The PSP does not hear of it and may still run the commands.
void gba_link_drop(void);
// The state of the batch, GBA_LOST for an old ticket. Once it is not GBA_BUSY, done has the number of commands completed
// and ops their words. New in stat are only the first GCN_STATS commands and the one that ended the batch early.
int gba_link_result(unsigned ticket, GbaOp* ops, unsigned* done);
// Sleeps for up to ms, or until the batch ends.
void gba_link_wait(unsigned ms);
unsigned gba_link_ms(void);

#endif
