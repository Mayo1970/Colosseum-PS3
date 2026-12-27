#ifndef PS3_AUDIO_AIOUT_H
#define PS3_AUDIO_AIOUT_H

#define PS3_AI_BLOCK 256 // stereo frames per block of the audio port, at 48 kHz

// Opens the audio port and starts the thread that feeds it from ps3_ai_mix. Returns 0 when there is no port.
int ps3_ai_out_start(void);
// Writes PS3_AI_BLOCK stereo frames in -1..1; called once per block (ai.c).
void ps3_ai_mix(float* out);

#endif
