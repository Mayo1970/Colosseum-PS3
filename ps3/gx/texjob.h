// Texture hashing and decoding on an SPU (txspu.c), or on the PPE when the SPU program does not run. GP thread only.
#ifndef PS3_GX_TEXJOB_H
#define PS3_GX_TEXJOB_H

#include "texdec.h"
#include "tx_shared.h"

void tx_init(void);
// The hash of each tile row (tx_row_hash), done on return. The array is valid until the next call.
const u32* tx_scan(const u8* src, u32 row_bytes, u32 rows);
// Queues the decoding of whole tile rows into out (16-byte aligned). Written once tx_drain returns, which every move
// of the RSX's PUT waits for.
void tx_decode(u32* out, u32 pitch, const u8* src, u32 fmt, u32 width, u32 row_bytes, u32 lines, u32 rows);
void tx_drain(void);

// The start of the program (vxjob_cell.c).
bool tx_start(TxShared* shared);

#endif
