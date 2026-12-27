/* The GameCube link over UDP (joybus.h). The GameCube's side sends one batch of JOY Bus commands
 * a datagram and repeats it until its answer comes; the GBA's side runs each batch once. */
#ifndef GCN_WIRE_H
#define GCN_WIRE_H

#define GCN_PORT    18196    /* the GameCube's side: hellos come here */
#define GCN_GBA_PORT 18197   /* the GBA's side: requests come here */
#define GCN_MAX     1400u    /* a datagram: below any Wi-Fi MTU, so never in fragments */
#define GCN_OPS     1024u    /* commands a batch may expand to */

/* Numbers are big endian. A word is the 4 bytes as they pass on the cable. */

/* Hello, the GBA's side to everyone, twice a second: "GCJh", then the version. */
#define GCN_HELLO   0x47434A68u
#define GCN_HELLO_SIZE 8u
#define GCN_VERSION 1u

/* Request: "GCJq", session (4), number (2), limit in ms (2), then records to the end.
 * A new session may start at any number; then each request is the last number + 1. */
#define GCN_REQUEST 0x47434A71u
#define GCN_REQUEST_HEAD 12u

/* Records. mask and want: see joybus_op. */
/* reset 0xFF, status 0x00, read 0x14: command, mask, want, 0 */
/* write 0x15: command, mask, want, 0, word */
#define GCN_SEND    0x16     /* command, count (2), write mask, write want, toggle, status mask, */
#define GCN_SEND_HEAD 8u     /* status want, words: each a write, then a status until it matches */
#define GCN_RECV    0x17     /* command, count, mask, want: each a status until it matches, a read */
/* toggle is XORed into the write's want after each word. */

/* Answer: "GCJa", session (4), number (2), state (1, joybus_state or GCN_RUNNING), last status (1),
* commands done (2), status count (1), 0, that many statuses, then the word of each read done. */
#define GCN_ANSWER  0x47434A61u
#define GCN_ANSWER_HEAD 16u
#define GCN_STATS   32u      /* statuses of the first commands; an upload needs none */
#define GCN_RUNNING 0x80     /* the batch still runs: repeat the request */

#endif
