// In-between pictures, after the Dusklight PS3 port's twin frames: the game runs at 30 Hz, and the RSX draws each
// picture's recorded commands twice, first with the matrices half way from the last picture (twinspu.c, on an SPU).
#ifndef PS3_GX_TWIN_SHARED_H
#define PS3_GX_TWIN_SHARED_H

#include <stdint.h>

#define TWIN_ROWS 227      // vertex program constants (xfgen.h, C_COUNT)
#define TWIN_MAX_RECS 4096 // draw setups in a picture; a battle has about 1000
#define TWIN_CKPT 32       // draw setups from one copy of all constants to the next
#define TWIN_CKPT_BYTES ((TWIN_MAX_RECS / TWIN_CKPT) * TWIN_ROWS * 16)
#define TWIN_LOG_BYTES (640u << 10)
#define TWIN_STREAM_BYTES (1u << 20)
#define TWIN_SURFACE_BYTES (8192u * 1296u) // DEV_SURFACE_PITCH * DEV_SURFACE_LINES
// The signature of a draw setup, to find the same draw in the last picture: the three rows of its position matrix, its
// 16 rows of colours, and a row with the matrix's first row number.
#define TWIN_SIG_ROWS 20
#define TWIN_SIG_BYTES (TWIN_MAX_RECS * TWIN_SIG_ROWS * 16)
#define TWIN_JOBS 4        // more than the streams in use

// The labels (rsxdev_cell.c) that tell the PPE of finished work: only the picture itself, which runs last, writes them.
#define TWIN_LABEL_RING 201
#define TWIN_LABEL_SMOOTH 202
#define TWIN_LABEL_FENCE 203
#define TWIN_LABEL_AWAY 4  // the in-between picture's own are this much higher

// One draw setup. at: the word of the stream where its constants begin (TWIN_AT), and above it the number of its camera.
// In key, NAMED: the game said which object it is; COPY: it samples a copy of the screen; SKINNED: its vertices choose
// their matrices.
#define TWIN_KEY_NAMED 0x80000000u
#define TWIN_KEY_COPY 0x40000000u
#define TWIN_KEY_SKINNED 0x20000000u
#define TWIN_AT 0xFFFFFFu
#define TWIN_VIEW_SHIFT 24
#define TWIN_VIEWS 12 // the scene, six shadows and some more; the last one stands for none
typedef struct TwinRec {
    uint32_t key, at;
} TwinRec;

// A picture's constants. Record i has the 16-byte units of log from pos[i] to pos[i + 1]: a byte n and n row numbers (at
// most 15), then n rows, and again. ckpt: all rows after records 0, 32, 64... sig: TWIN_SIG_ROWS a record.
typedef struct TwinHist {
    uint32_t recs_ea, pos_ea, log_ea, ckpt_ea;
    uint32_t count;
    uint32_t main_view; // the number of the camera in view; draws under another one do not follow it
    uint32_t sig_ea;
    uint32_t views_ea; // all TWIN_VIEWS cameras, three rows each
    float view[3][4];
} TwinHist; // 80 bytes

enum { TWIN_OK = 1, TWIN_E_STREAM, TWIN_E_LOG, TWIN_E_OUT, TWIN_E_RECS };

typedef struct TwinJob {
    uint32_t stream_ea, words;
    uint32_t out_ea, out_bytes; // out_ea 0: only the history
    // As the RSX sees them. out_io: the output, whose first word is a jump to itself until the SPU is done. fail_io: what
    // the RSX runs instead after a failure.
    uint32_t out_io, fail_io;
    // Surfaces in the RSX's memory. In the in-between picture's commands, from0 (this picture's) becomes to0 (its own),
    // and from1 (the next picture's) becomes to1 (this picture's).
    uint32_t from0, to0, from1, to1;
    // Antialiasing: this picture's number and the ring's copy of it. The in-between picture has the ones before.
    uint32_t smooth_number, smooth_io;
    // Squared, in the game's units. A draw that moved more than far_named (far_other without a name) is another object.
    // A camera that moved more than cut is a new shot.
    float far_named, far_other, cut;
    uint32_t pad0[1];
    TwinHist now, before; // before.count 0: no earlier picture
    uint32_t pad[8];
} __attribute__((aligned(128))) TwinJob;

typedef struct TwinResult {
    uint32_t status, out_words;
    uint32_t moved, camera, still; // draw setups: matched, moved with the camera only, left as they were
    uint32_t seeks, targets, labels, log_units;
    uint32_t cut, picks, ticks;
    float shift, turn; // the camera's move since the last picture: units squared, and the matrix trace (3: no turn)
    uint32_t pad[2];
    uint32_t failed_at; // the word of the stream, for TWIN_E_STREAM
    uint32_t failed_word;
    uint32_t pick_ticks, blend_ticks, emit_ticks; // parts of ticks
    uint32_t boxes, new_boxes; // shadow textures looked at, and those that went to somebody else
    uint32_t pad2[9];
} __attribute__((aligned(128))) TwinResult;

typedef struct TwinShared {
    uint32_t asked, stop; // from the PPE. asked: the jobs so far; job n is in job[n % TWIN_JOBS]
    uint32_t ppu_pad[30];
    uint32_t done;        // from the SPU: the jobs that it finished
    uint32_t spu_pad[31];
    TwinJob job[TWIN_JOBS];
    TwinResult result[TWIN_JOBS];
} __attribute__((aligned(128))) TwinShared;

_Static_assert(sizeof(TwinHist) == 80 && sizeof(TwinJob) == 256 && sizeof(TwinResult) == 128, "twin layout");

#endif
