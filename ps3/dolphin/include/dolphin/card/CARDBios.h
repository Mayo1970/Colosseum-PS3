#ifndef _DOLPHIN_CARDBIOS_H_
#define _DOLPHIN_CARDBIOS_H_

void CARDInit(void);
s32 CARDGetResultCode(s32 chan);
s32 CARDFreeBlocks(s32 chan, s32* byteNotUsed, s32* filesNotUsed);
int CARDGetEncoding(int chan, unsigned short* encode);
int CARDGetMemSize(int chan, unsigned short* size);
s32 CARDGetSectorSize(s32 chan, u32* size);

#endif // _DOLPHIN_CARDBIOS_H_
