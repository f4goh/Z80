/* Caprice32 - Amstrad CPC Emulator — Streaming CDT Tape (1KB cache, RP2040-safe) */

#include "tape.h"
#include "z80.h"
extern "C" {
#include "fatfs/ff.h"
}

#define TAPE_PILOT_STAGE 1
#define TAPE_SYNC_STAGE  2
#define TAPE_DATA_STAGE  3
#define TAPE_SAMPLE_DATA_STAGE 4
#define TAPE_PAUSE_STAGE 5
#define TAPE_END 6

#define CYCLE_SCALE ((40 << 16) / 35)
#define CYCLE_ADJUST(p) ((static_cast<dword>(p) * CYCLE_SCALE) >> 16)
#define MS_TO_CYCLES(p) (static_cast<dword>(p) * 4000)

extern t_CPC CPC;

byte bTapeLevel = TAPE_LEVEL_LOW;
byte bTapeData = 0;
dword dwTapeImageSize = 0;

static FIL      s_tapeFile;
static bool     s_tapeOpen = false;
static uint8_t  s_tapeBuf[1024] __attribute__((aligned(4)));
static uint32_t s_tapeWinStart = 0xFFFFFFFFu;
static uint32_t s_tapeWinLen   = 0;

static uint32_t s_tapeBlockOff = 0;
static uint32_t s_tapeDataOff  = 0;
static uint32_t s_tapePulseOff = 0;
static uint32_t s_tapePulseEnd = 0;

dword dwTapePulseCycles = 0;
dword dwTapeZeroPulseCycles = 0;
dword dwTapeOnePulseCycles = 0;
dword dwTapePulseCount = 0;
dword dwTapeDataCount = 0;
dword dwTapeBitsToShift = 0;
dword dwTapeStage = TAPE_END;
int iTapeCycleCount = 0;

static uint8_t tape_rd8(uint32_t off)
{
    if (!s_tapeOpen || off >= dwTapeImageSize) return 0;
    if (off < s_tapeWinStart || off >= s_tapeWinStart + s_tapeWinLen) {
        uint32_t aligned = off & ~511u;
        if (f_lseek(&s_tapeFile, aligned) != FR_OK) return 0;
        UINT br = 0;
        if (f_read(&s_tapeFile, s_tapeBuf, sizeof(s_tapeBuf), &br) != FR_OK) return 0;
        s_tapeWinStart = aligned;
        s_tapeWinLen   = br;
    }
    if (off < s_tapeWinStart + s_tapeWinLen) {
        return s_tapeBuf[off - s_tapeWinStart];
    }
    return 0;
}

static uint16_t tape_rd16(uint32_t off)
{
    return (uint16_t)(tape_rd8(off) | ((uint16_t)tape_rd8(off + 1) << 8));
}

static uint32_t tape_rd24(uint32_t off)
{
    return (uint32_t)(tape_rd8(off) | ((uint32_t)tape_rd8(off + 1) << 8) | ((uint32_t)tape_rd8(off + 2) << 16));
}

static uint32_t tape_rd32(uint32_t off)
{
    return (uint32_t)(tape_rd8(off) | ((uint32_t)tape_rd8(off + 1) << 8) |
                      ((uint32_t)tape_rd8(off + 2) << 16) | ((uint32_t)tape_rd8(off + 3) << 24));
}

bool Tape_OpenSD(const char *path)
{
    Tape_CloseSD();
    if (!path || !*path) return false;
    if (f_open(&s_tapeFile, path, FA_READ) != FR_OK) return false;
    dwTapeImageSize = (dword)f_size(&s_tapeFile);
    if (dwTapeImageSize < 10) {
        f_close(&s_tapeFile);
        dwTapeImageSize = 0;
        return false;
    }
    s_tapeOpen = true;
    s_tapeWinStart = 0xFFFFFFFFu;
    s_tapeWinLen = 0;

    // Verify CDT/TZX header "ZXTape!"
    if (tape_rd8(0) != 'Z' || tape_rd8(1) != 'X' || tape_rd8(2) != 'T') {
        Tape_CloseSD();
        return false;
    }
    Tape_Rewind();
    return true;
}

void Tape_CloseSD(void)
{
    if (s_tapeOpen) {
        f_close(&s_tapeFile);
        s_tapeOpen = false;
    }
    dwTapeImageSize = 0;
    s_tapeWinStart = 0xFFFFFFFFu;
    s_tapeWinLen = 0;
    dwTapeStage = TAPE_END;
    CPC.tape_play_button = 0;
}

bool Tape_IsInserted(void)
{
    return s_tapeOpen && dwTapeImageSize > 10;
}

void Tape_SwitchLevel()
{
    bTapeLevel = (bTapeLevel == TAPE_LEVEL_LOW) ? TAPE_LEVEL_HIGH : TAPE_LEVEL_LOW;
}

void Tape_GetCycleCount()
{
    dwTapePulseCycles = CYCLE_ADJUST(tape_rd16(s_tapePulseOff));
    s_tapePulseOff += 2;
}

int Tape_ReadDataBit()
{
    if (dwTapeDataCount) {
        if (!dwTapeBitsToShift) {
            bTapeData = tape_rd8(s_tapeDataOff++);
            dwTapeBitsToShift = 8;
        }
        byte bBit = bTapeData & 0x80;
        bTapeData <<= 1;
        dwTapeBitsToShift--;
        dwTapeDataCount--;
        dwTapePulseCycles = bBit ? dwTapeOnePulseCycles : dwTapeZeroPulseCycles;
        iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
        return 1;
    }
    return 0;
}

int Tape_ReadSampleDataBit()
{
    if (dwTapeDataCount) {
        if (!dwTapeBitsToShift) {
            bTapeData = tape_rd8(s_tapeDataOff++);
            dwTapeBitsToShift = 8;
        }
        byte bBit = bTapeData & 0x80;
        bTapeData <<= 1;
        dwTapeBitsToShift--;
        dwTapeDataCount--;
        bTapeLevel = bBit ? TAPE_LEVEL_HIGH : TAPE_LEVEL_LOW;
        iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
        return 1;
    }
    return 0;
}

int Tape_GetNextBlock()
{
    while (s_tapeBlockOff < dwTapeImageSize) {
        byte id = tape_rd8(s_tapeBlockOff);
        switch (id) {
            case 0x10: // standard speed data block
                dwTapeStage = TAPE_PILOT_STAGE;
                dwTapePulseCycles = CYCLE_ADJUST(2168);
                iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                dwTapePulseCount = 3220;
                return 1;

            case 0x11: // turbo loading data block
                dwTapeStage = TAPE_PILOT_STAGE;
                dwTapePulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 0x01));
                iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                dwTapePulseCount = tape_rd16(s_tapeBlockOff + 0x0B);
                return 1;

            case 0x12: // pure tone
                dwTapeStage = TAPE_PILOT_STAGE;
                dwTapePulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 0x01));
                iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                dwTapePulseCount = tape_rd16(s_tapeBlockOff + 0x03);
                return 1;

            case 0x13: // sequence of pulses
                dwTapeStage = TAPE_SYNC_STAGE;
                dwTapePulseCount = tape_rd8(s_tapeBlockOff + 0x01);
                s_tapePulseOff = s_tapeBlockOff + 2;
                s_tapePulseEnd = s_tapePulseOff + dwTapePulseCount * 2;
                Tape_GetCycleCount();
                iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                return 1;

            case 0x14: // pure data block
                dwTapeStage = TAPE_DATA_STAGE;
                dwTapeZeroPulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 0x01));
                dwTapeOnePulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 0x03));
                dwTapeDataCount = (tape_rd24(s_tapeBlockOff + 0x08) - 1) << 3;
                dwTapeDataCount += tape_rd8(s_tapeBlockOff + 0x05);
                s_tapeDataOff = s_tapeBlockOff + 0x0B;
                dwTapeBitsToShift = 0;
                dwTapePulseCount = 2;
                Tape_ReadDataBit();
                return 1;

            case 0x15: // direct recording
                dwTapeStage = TAPE_SAMPLE_DATA_STAGE;
                dwTapePulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 0x01));
                dwTapeDataCount = (tape_rd24(s_tapeBlockOff + 0x06) - 1) << 3;
                dwTapeDataCount += tape_rd8(s_tapeBlockOff + 0x05);
                s_tapeDataOff = s_tapeBlockOff + 0x09;
                dwTapeBitsToShift = 0;
                Tape_ReadSampleDataBit();
                return 1;

            case 0x20: // pause
                if (tape_rd16(s_tapeBlockOff + 0x01)) {
                    dwTapeStage = TAPE_PAUSE_STAGE;
                    dwTapePulseCycles = MS_TO_CYCLES(1);
                    iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                    dwTapePulseCycles = MS_TO_CYCLES(tape_rd16(s_tapeBlockOff + 0x01) - 1);
                    dwTapePulseCount = 2;
                    return 1;
                }
                s_tapeBlockOff += 3;
                break;

            case 0x21: // group start
                s_tapeBlockOff += tape_rd8(s_tapeBlockOff + 1) + 2;
                break;
            case 0x22: // group end
                s_tapeBlockOff += 1;
                break;
            case 0x2B: // set signal level
                bTapeLevel = tape_rd8(s_tapeBlockOff + 5) ? TAPE_LEVEL_HIGH : TAPE_LEVEL_LOW;
                s_tapeBlockOff += 6;
                break;
            case 0x30: // text description
                s_tapeBlockOff += tape_rd8(s_tapeBlockOff + 1) + 2;
                break;
            case 0x31: // message
                s_tapeBlockOff += tape_rd8(s_tapeBlockOff + 2) + 3;
                break;
            case 0x32: // archive info
                s_tapeBlockOff += tape_rd16(s_tapeBlockOff + 1) + 3;
                break;
            case 0x33: // hardware type
                s_tapeBlockOff += tape_rd8(s_tapeBlockOff + 1) * 3 + 2;
                break;
            case 0x34: // emulation info
                s_tapeBlockOff += 9;
                break;
            case 0x35: // custom info
                s_tapeBlockOff += tape_rd32(s_tapeBlockOff + 0x11) + 0x15;
                break;
            case 0x40: // snapshot
                s_tapeBlockOff += tape_rd24(s_tapeBlockOff + 2) + 5;
                break;
            case 0x5A: // glue block
                s_tapeBlockOff += 10;
                break;
            default:
                s_tapeBlockOff = dwTapeImageSize;
                break;
        }
    }
    return 0;
}

void Tape_BlockDone()
{
    if (s_tapeBlockOff < dwTapeImageSize) {
        byte id = tape_rd8(s_tapeBlockOff);
        switch (id) {
            case 0x10: s_tapeBlockOff += tape_rd16(s_tapeBlockOff + 3) + 5; break;
            case 0x11: s_tapeBlockOff += tape_rd24(s_tapeBlockOff + 0x10) + 0x13; break;
            case 0x12: s_tapeBlockOff += 5; break;
            case 0x13: s_tapeBlockOff += tape_rd8(s_tapeBlockOff + 1) * 2 + 2; break;
            case 0x14: s_tapeBlockOff += tape_rd24(s_tapeBlockOff + 0x08) + 0x0B; break;
            case 0x15: s_tapeBlockOff += tape_rd24(s_tapeBlockOff + 0x06) + 0x09; break;
            case 0x20: s_tapeBlockOff += 3; break;
            default:   s_tapeBlockOff = dwTapeImageSize; break;
        }
        if (!Tape_GetNextBlock()) {
            dwTapeStage = TAPE_END;
            CPC.tape_play_button = 0;
        }
    }
}

void Tape_UpdateLevel()
{
    switch (dwTapeStage) {
        case TAPE_PILOT_STAGE:
            Tape_SwitchLevel();
            dwTapePulseCount--;
            if (dwTapePulseCount > 0) {
                iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
            } else {
                byte id = tape_rd8(s_tapeBlockOff);
                switch (id) {
                    case 0x10:
                        dwTapeStage = TAPE_SYNC_STAGE;
                        dwTapePulseCount = 2;
                        dwTapePulseCycles = CYCLE_ADJUST(667);
                        iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                        break;
                    case 0x11:
                        dwTapeStage = TAPE_SYNC_STAGE;
                        dwTapePulseCount = 2;
                        dwTapePulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 3));
                        iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                        break;
                    case 0x12:
                        Tape_BlockDone();
                        break;
                }
            }
            break;

        case TAPE_SYNC_STAGE:
            Tape_SwitchLevel();
            dwTapePulseCount--;
            if (dwTapePulseCount > 0) {
                byte id = tape_rd8(s_tapeBlockOff);
                switch (id) {
                    case 0x10:
                        dwTapePulseCycles = CYCLE_ADJUST(735);
                        iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                        break;
                    case 0x11:
                        dwTapePulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 5));
                        iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                        break;
                    case 0x13:
                        Tape_GetCycleCount();
                        iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                        break;
                }
            } else {
                byte id = tape_rd8(s_tapeBlockOff);
                switch (id) {
                    case 0x10:
                        dwTapeStage = TAPE_DATA_STAGE;
                        dwTapeZeroPulseCycles = CYCLE_ADJUST(855);
                        dwTapeOnePulseCycles = CYCLE_ADJUST(1710);
                        dwTapeDataCount = tape_rd16(s_tapeBlockOff + 3) << 3;
                        s_tapeDataOff = s_tapeBlockOff + 5;
                        dwTapeBitsToShift = 0;
                        dwTapePulseCount = 2;
                        Tape_ReadDataBit();
                        break;
                    case 0x11:
                        dwTapeStage = TAPE_DATA_STAGE;
                        dwTapeZeroPulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 7));
                        dwTapeOnePulseCycles = CYCLE_ADJUST(tape_rd16(s_tapeBlockOff + 9));
                        dwTapeDataCount = (tape_rd24(s_tapeBlockOff + 0x10) - 1) << 3;
                        dwTapeDataCount += tape_rd8(s_tapeBlockOff + 0x0D);
                        s_tapeDataOff = s_tapeBlockOff + 0x13;
                        dwTapeBitsToShift = 0;
                        dwTapePulseCount = 2;
                        Tape_ReadDataBit();
                        break;
                    case 0x13:
                        Tape_BlockDone();
                        break;
                }
            }
            break;

        case TAPE_DATA_STAGE:
            Tape_SwitchLevel();
            dwTapePulseCount--;
            if (dwTapePulseCount > 0) {
                iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
            } else {
                dwTapePulseCount = 2;
                if (!Tape_ReadDataBit()) {
                    word pause_ms = 0;
                    byte id = tape_rd8(s_tapeBlockOff);
                    if (id == 0x10) pause_ms = tape_rd16(s_tapeBlockOff + 1);
                    else if (id == 0x11) pause_ms = tape_rd16(s_tapeBlockOff + 0x0E);
                    else if (id == 0x14) pause_ms = tape_rd16(s_tapeBlockOff + 0x06);

                    if (pause_ms) {
                        dwTapeStage = TAPE_PAUSE_STAGE;
                        dwTapePulseCycles = MS_TO_CYCLES(1);
                        iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                        dwTapePulseCycles = MS_TO_CYCLES(pause_ms - 1);
                        dwTapePulseCount = 2;
                    } else {
                        Tape_BlockDone();
                    }
                }
            }
            break;

        case TAPE_SAMPLE_DATA_STAGE:
            if (!Tape_ReadSampleDataBit()) {
                word pause_ms = tape_rd16(s_tapeBlockOff + 3);
                if (pause_ms) {
                    dwTapeStage = TAPE_PAUSE_STAGE;
                    dwTapePulseCycles = MS_TO_CYCLES(1);
                    iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
                    dwTapePulseCycles = MS_TO_CYCLES(pause_ms - 1);
                    dwTapePulseCount = 2;
                } else {
                    Tape_BlockDone();
                }
            }
            break;

        case TAPE_PAUSE_STAGE:
            bTapeLevel = TAPE_LEVEL_LOW;
            dwTapePulseCount--;
            if (dwTapePulseCount > 0) {
                iTapeCycleCount += static_cast<int>(dwTapePulseCycles);
            } else {
                Tape_BlockDone();
            }
            break;

        case TAPE_END:
            CPC.tape_play_button = 0;
            break;
    }
}

void Tape_Rewind()
{
    s_tapeBlockOff = 10; // skip 10-byte CDT header
    bTapeLevel = TAPE_LEVEL_LOW;
    iTapeCycleCount = 0;
    dwTapeStage = TAPE_END;
    if (s_tapeOpen && dwTapeImageSize > 10) {
        if (!Tape_GetNextBlock()) {
            dwTapeStage = TAPE_END;
            CPC.tape_play_button = 0;
        }
    }
}
