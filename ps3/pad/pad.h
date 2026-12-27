#ifndef PS3_PAD_PAD_H
#define PS3_PAD_PAD_H

// Whether the last PADRead found a controller on the channel.
int ps3_pad_connected(int chan);
// Once per retrace: runs the game's sampling callback (sdk/si.c).
void ps3_pad_sampled(void);

#endif
