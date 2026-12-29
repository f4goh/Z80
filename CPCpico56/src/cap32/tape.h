#ifndef TAPE_H
#define TAPE_H

#include "cap32.h"

#define TAPE_LEVEL_LOW 0
#define TAPE_LEVEL_HIGH 0x80

extern byte bTapeLevel;
extern dword dwTapeImageSize;

void Tape_UpdateLevel();
void Tape_Rewind();
void Tape_GetCycleCount();
void Tape_SwitchLevel();
int  Tape_ReadDataBit();
int  Tape_ReadSampleDataBit();
int  Tape_GetNextBlock();
void Tape_BlockDone();

bool Tape_OpenSD(const char *path);
void Tape_CloseSD(void);
bool Tape_IsInserted(void);

#endif
