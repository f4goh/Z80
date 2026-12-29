#include "cpc_sna.h"
#include "cpc_adapter.h"
#include "cap32/cap32.h"
#include "cap32/z80.h"

extern "C" {
#include "fatfs/ff.h"
}

#include <cstring>

extern t_CPC       CPC;
extern t_CRTC      CRTC;
extern t_GateArray GateArray;
extern t_PPI       PPI;
extern t_PSG       PSG;
extern t_z80regs   z80;
extern byte       *pbRAM;
extern void        ga_memory_manager(void);
extern void        SetAYRegister(int Num, byte Value);

int cpc_sna_save(const char *path)
{
    if (!path || !*path || !pbRAM) return -1;

    f_mkdir("/cpc");

    FIL f;
    if (f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
        return -1;
    }

    uint8_t hdr[256];
    std::memset(hdr, 0, sizeof(hdr));
    std::memcpy(hdr, "MV - SNA", 8);
    hdr[0x10] = 2; // Snapshot v2

    // Z80 registers
    hdr[0x11] = z80.AF.b.l;
    hdr[0x12] = z80.AF.b.h;
    hdr[0x13] = z80.BC.b.l;
    hdr[0x14] = z80.BC.b.h;
    hdr[0x15] = z80.DE.b.l;
    hdr[0x16] = z80.DE.b.h;
    hdr[0x17] = z80.HL.b.l;
    hdr[0x18] = z80.HL.b.h;
    hdr[0x19] = (uint8_t)((z80.R & 0x7Fu) | (z80.Rb7 & 0x80u));
    hdr[0x1A] = z80.I;
    hdr[0x1B] = z80.IFF1 ? 1 : 0;
    hdr[0x1C] = z80.IFF2 ? 1 : 0;
    hdr[0x1D] = z80.IX.b.l;
    hdr[0x1E] = z80.IX.b.h;
    hdr[0x1F] = z80.IY.b.l;
    hdr[0x20] = z80.IY.b.h;
    hdr[0x21] = z80.SP.b.l;
    hdr[0x22] = z80.SP.b.h;
    hdr[0x23] = z80.PC.b.l;
    hdr[0x24] = z80.PC.b.h;
    hdr[0x25] = z80.IM;
    hdr[0x26] = z80.AFx.b.l;
    hdr[0x27] = z80.AFx.b.h;
    hdr[0x28] = z80.BCx.b.l;
    hdr[0x29] = z80.BCx.b.h;
    hdr[0x2A] = z80.DEx.b.l;
    hdr[0x2B] = z80.DEx.b.h;
    hdr[0x2C] = z80.HLx.b.l;
    hdr[0x2D] = z80.HLx.b.h;

    // Gate Array
    hdr[0x2E] = GateArray.pen;
    for (int i = 0; i < 17; i++) {
        hdr[0x2F + i] = GateArray.ink_values[i];
    }
    hdr[0x40] = GateArray.ROM_config;
    hdr[0x41] = GateArray.RAM_config;

    // CRTC
    hdr[0x42] = CRTC.reg_select;
    for (int i = 0; i < 18; i++) {
        hdr[0x43 + i] = CRTC.registers[i];
    }

    // Upper ROM
    hdr[0x55] = GateArray.upper_ROM;

    // PPI 8255
    hdr[0x56] = PPI.portA;
    hdr[0x57] = PPI.portB;
    hdr[0x58] = PPI.portC;
    hdr[0x59] = PPI.control;

    // PSG AY-3-8912
    hdr[0x5A] = PSG.reg_select;
    for (int i = 0; i < 16; i++) {
        hdr[0x5B + i] = PSG.RegisterAY.Index[i];
    }

    uint16_t ram_kb = (uint16_t)(CPC.ram_size ? CPC.ram_size : 64);
    hdr[0x6B] = (uint8_t)(ram_kb & 0xFF);
    hdr[0x6C] = (uint8_t)(ram_kb >> 8);

    UINT bw = 0;
    if (f_write(&f, hdr, 256, &bw) != FR_OK || bw != 256) {
        f_close(&f);
        return -1;
    }

    uint32_t total = (uint32_t)ram_kb * 1024u;
    uint32_t pos = 0;
    while (pos < total) {
        uint32_t chunk = total - pos;
        if (chunk > 4096u) chunk = 4096u;
        if (f_write(&f, pbRAM + pos, chunk, &bw) != FR_OK || bw != chunk) {
            f_close(&f);
            return -1;
        }
        pos += chunk;
    }

    f_close(&f);
    return 0;
}

int cpc_sna_load(const char *path)
{
    if (!path || !*path || !pbRAM) return -1;

    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) {
        return -1;
    }

    uint8_t hdr[256];
    UINT br = 0;
    if (f_read(&f, hdr, 256, &br) != FR_OK || br != 256) {
        f_close(&f);
        return -1;
    }

    if (std::memcmp(hdr, "MV - SNA", 8) != 0) {
        f_close(&f);
        return -1;
    }

    uint16_t ram_kb = (uint16_t)(hdr[0x6B] | ((uint16_t)hdr[0x6C] << 8));
    if (ram_kb == 0) ram_kb = 64;
    if (ram_kb > CPC.ram_size) ram_kb = (uint16_t)CPC.ram_size;

    uint32_t total = (uint32_t)ram_kb * 1024u;
    uint32_t pos = 0;
    while (pos < total) {
        uint32_t chunk = total - pos;
        if (chunk > 4096u) chunk = 4096u;
        if (f_read(&f, pbRAM + pos, chunk, &br) != FR_OK || br == 0) {
            f_close(&f);
            return -1;
        }
        pos += br;
    }
    f_close(&f);

    // Z80 registers
    z80.AF.b.l  = hdr[0x11]; z80.AF.b.h  = hdr[0x12];
    z80.BC.b.l  = hdr[0x13]; z80.BC.b.h  = hdr[0x14];
    z80.DE.b.l  = hdr[0x15]; z80.DE.b.h  = hdr[0x16];
    z80.HL.b.l  = hdr[0x17]; z80.HL.b.h  = hdr[0x18];
    z80.R       = hdr[0x19] & 0x7Fu;
    z80.Rb7     = hdr[0x19] & 0x80u;
    z80.I       = hdr[0x1A];
    z80.IFF1    = hdr[0x1B] ? 1 : 0;
    z80.IFF2    = hdr[0x1C] ? 1 : 0;
    z80.IX.b.l  = hdr[0x1D]; z80.IX.b.h  = hdr[0x1E];
    z80.IY.b.l  = hdr[0x1F]; z80.IY.b.h  = hdr[0x20];
    z80.SP.b.l  = hdr[0x21]; z80.SP.b.h  = hdr[0x22];
    z80.PC.b.l  = hdr[0x23]; z80.PC.b.h  = hdr[0x24];
    z80.IM      = hdr[0x25] & 3u;
    z80.AFx.b.l = hdr[0x26]; z80.AFx.b.h = hdr[0x27];
    z80.BCx.b.l = hdr[0x28]; z80.BCx.b.h = hdr[0x29];
    z80.DEx.b.l = hdr[0x2A]; z80.DEx.b.h = hdr[0x2B];
    z80.HLx.b.l = hdr[0x2C]; z80.HLx.b.h = hdr[0x2D];
    z80.HALT    = 0;

    // Gate Array
    GateArray.pen = hdr[0x2E] & 0x1Fu;
    for (int i = 0; i < 17; i++) {
        GateArray.ink_values[i] = hdr[0x2F + i] & 0x1Fu;
    }
    GateArray.ROM_config = hdr[0x40];
    GateArray.RAM_config = hdr[0x41];
    GateArray.scr_mode   = GateArray.ROM_config & 3u;
    GateArray.requested_scr_mode = GateArray.scr_mode;

    // CRTC
    CRTC.reg_select = hdr[0x42] & 0x1Fu;
    for (int i = 0; i < 18; i++) {
        CRTC.registers[i] = hdr[0x43 + i];
    }

    // Upper ROM
    GateArray.upper_ROM = hdr[0x55];

    // PPI 8255
    PPI.portA   = hdr[0x56];
    PPI.portB   = hdr[0x57];
    PPI.portC   = hdr[0x58];
    PPI.control = hdr[0x59];

    // PSG AY-3-8912
    for (int i = 0; i < 16; i++) {
        SetAYRegister(i, hdr[0x5B + i]);
    }
    PSG.reg_select = hdr[0x5A] & 0x0Fu;

    ga_memory_manager();
    z80_invalidate_read_cache();
    cpc_set_monitor_mode(cpc_get_monitor_mode()); // refresh palette
    return 0;
}
