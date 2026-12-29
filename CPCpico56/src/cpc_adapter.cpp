/*
 * cpc_adapter.cpp — Glue between Caprice32 engine and carte_pico56 (RP2040, No PSRAM)
 */

#include "cpc_adapter.h"
#include "cpc_monitor.h"
#include "board_config.h"
#include "cpc_roms.h"
#include "audio.h"

#include "cap32/cap32.h"
#include "cap32/crtc.h"
#include "cap32/z80.h"
#include "cap32/disk.h"
#include "cap32/tape.h"
#include "cap32/asic.h"

#include <cstring>
#include <cstdio>

extern "C" {
#include "pico/stdlib.h"
#include "vga.h"
#include "fatfs/ff.h"
}

/* ------------------------------------------------------------------ */
/* Caprice32 Global State                                             */
/* ------------------------------------------------------------------ */
extern t_z80regs z80;
t_CPC CPC;
t_CRTC CRTC;
t_FDC FDC;
t_GateArray GateArray;
t_PPI PPI;
t_PSG PSG;
t_VDU VDU;

byte *membank_read[4];
byte *membank_write[4];

byte *pbRAM = nullptr;
byte *pbROM = nullptr;
byte *pbROMlo = nullptr;
byte *pbROMhi = nullptr;
byte *pbExpansionROM = nullptr;
byte *memmap_ROM[256];

byte keyboard_matrix[16];

extern int iTapeCycleCount;

/* Drives: Drive A uses 1-track SD streaming, Drive B is empty stub */
static t_drive s_driveA;
static t_drive s_driveB;
t_drive *driveA_p = &s_driveA;
t_drive *driveB_p = &s_driveB;

static FIL      s_dskFile;
static bool     s_dskOpen = false;
static const uint8_t *s_dskMem = nullptr;
static uint32_t s_dskMemSize = 0;
static uint8_t  s_dskTrackBuf[6144] __attribute__((aligned(4)));
static uint8_t  s_dskHeaderBuf[256] __attribute__((aligned(4)));

dword dwXScale = 1;
extern int crtc_type;
extern const dword *ModeMaps[4];
extern const dword *ModeMap;
int fb_y_start = 21;
extern int crtc_fb_y_start;

dword dwDebugFlag = 0;
FILE *pfoDebug = nullptr;

/* ------------------------------------------------------------------ */
/* Framebuffer (320x240 8-bit) & 12-bit VGA Palette LUT               */
/* ------------------------------------------------------------------ */
uint8_t g_pixels[CPC_FB_WIDTH * CPC_FB_HEIGHT] __attribute__((aligned(4)));
static uint16_t s_vgaPal[256];
static uint32_t s_rawRgb[32];
static int s_monitorMode = 0; // 0=Colour, 1=Green, 2=Grey

byte *scanline_render_target = g_pixels;
int scanline_render_stride = CPC_FB_WIDTH;
static byte scanline_buf[CPC_SCR_WIDTH] __attribute__((aligned(4)));

/* Sound buffer (unused in direct-stream mode; kept minimal for Caprice32 pointers) */
#define SND_BUFFER_SIZE 64
static byte snd_buffer_storage[SND_BUFFER_SIZE] __attribute__((aligned(4)));
byte *pbSndBuffer = snd_buffer_storage;
byte *pbSndBufferEnd = snd_buffer_storage + SND_BUFFER_SIZE;

/* CPC 32-entry hardware colour table */
static const uint32_t cpc_rgb_table[32] = {
    0x808080, 0x808080, 0x00FF80, 0xFFFF80, 0x000080, 0xFF0080, 0x008080, 0xFF8080,
    0xFF0080, 0xFFFF80, 0xFFFF00, 0xFFFFFF, 0xFF0000, 0xFF00FF, 0xFF8000, 0xFF80FF,
    0x000080, 0x00FF80, 0x00FF00, 0x00FFFF, 0x000000, 0x0000FF, 0x008000, 0x0080FF,
    0x800080, 0x80FF80, 0x80FF00, 0x80FFFF, 0x800000, 0x8000FF, 0x808000, 0x8080FF,
};

/* 128 KB CPC RAM in internal SRAM (supports both CPC 464 and CPC 6128) */
static byte g_cpc_ram[128 * 1024] __attribute__((aligned(4)));

/* MF2 & Cartridge stubs (disabled on RP2040) */
extern "C" int cpc_mf2_read(uint16_t addr, uint8_t *val) { (void)addr; (void)val; return 0; }
extern "C" int cpc_mf2_write(uint16_t addr, uint8_t val) { (void)addr; (void)val; return 0; }
extern "C" void cpc_mf2_page_in(void) {}
extern "C" void cpc_mf2_page_out(void) {}
extern "C" uint8_t *cpc_cartridge_get_page(uint8_t page) { (void)page; return nullptr; }

/* ------------------------------------------------------------------ */
/* Palette & VGA Scanline Callback                                    */
/* ------------------------------------------------------------------ */
static inline uint16_t rgb888_to_vga12(uint32_t c)
{
    if (s_monitorMode != 0) {
        uint32_t r = (c >> 16) & 0xFFu;
        uint32_t g = (c >> 8)  & 0xFFu;
        uint32_t b = c & 0xFFu;
        uint32_t lum = (r * 77u + g * 150u + b * 29u) >> 8;
        if (s_monitorMode == 1) { // Green phosphor
            lum = (lum * 230u) / 255u;
            c = ((lum / 4u) << 16) | (lum << 8) | (lum / 5u);
        } else { // Greyscale
            c = (lum << 16) | (lum << 8) | lum;
        }
    }
    uint16_t r4 = (uint16_t)((c >> 20) & 0x0Fu);
    uint16_t g4 = (uint16_t)((c >> 12) & 0x0Fu);
    uint16_t b4 = (uint16_t)((c >> 4)  & 0x0Fu);
    return (uint16_t)((b4 << 8) | (g4 << 4) | r4);
}

extern "C" void graphics_set_palette(uint8_t idx, uint32_t rgb888)
{
    if (idx < 32) s_rawRgb[idx] = rgb888;
    s_vgaPal[idx] = rgb888_to_vga12(rgb888);
}

extern "C" uint32_t graphics_get_palette(uint8_t idx)
{
    return (idx < 32) ? s_rawRgb[idx] : 0;
}

static void setup_hw_palette(void)
{
    for (int i = 0; i < 32; i++) {
        graphics_set_palette((uint8_t)i, cpc_rgb_table[i]);
    }
    /* OSD / Monitor colors */
    s_vgaPal[252] = 0x00Fu; // Red
    s_vgaPal[253] = 0x0FFu; // Yellow
    s_vgaPal[254] = 0x611u; // Dark Blue (OSD / Monitor background)
    s_vgaPal[255] = 0xFFFu; // White
}

extern "C" void __time_critical_func(cpc_vga_scanline_cb)(uint16_t y, VgaParams *params, uint16_t *pixels)
{
    (void)params;
    if (y >= CPC_FB_HEIGHT) {
        for (int x = 0; x < CPC_FB_WIDTH; x++) pixels[x] = 0;
        return;
    }
    const uint8_t *row = g_pixels + y * CPC_FB_WIDTH;
    for (int x = 0; x < CPC_FB_WIDTH; x++) {
        pixels[x] = s_vgaPal[row[x]];
    }
}

void __attribute__((section(".time_critical.adapter"))) scanline_complete(int scrln)
{
    int fb_y = scrln - fb_y_start;
    if ((unsigned)fb_y >= (unsigned)CPC_FB_HEIGHT) return;
    if (!scanline_render_target) return;

    extern int crtc_active_display_offset;
    uint32_t *dst = (uint32_t *)(scanline_render_target + fb_y * scanline_render_stride);
    const uint32_t *src = (const uint32_t *)(scanline_buf + crtc_active_display_offset);
    for (int i = 0; i < 80; i += 8) {
        dst[i]     = src[i];     dst[i + 1] = src[i + 1];
        dst[i + 2] = src[i + 2]; dst[i + 3] = src[i + 3];
        dst[i + 4] = src[i + 4]; dst[i + 5] = src[i + 5];
        dst[i + 6] = src[i + 6]; dst[i + 7] = src[i + 7];
    }
}

/* ------------------------------------------------------------------ */
/* Streaming .DSK Track Loader (1 track in SRAM, Drive A)             */
/* ------------------------------------------------------------------ */
t_track *dsk_get_track(t_drive *drv, unsigned int track, unsigned int side)
{
    if (!drv || !s_dskOpen || drv != &s_driveA) {
        return &s_driveB.cached_track;
    }
    if (track >= drv->tracks) track = drv->tracks ? drv->tracks - 1 : 0;
    if (side >= drv->sides) side = 0;

    if (drv->cached_track_num == (int)track && drv->cached_side_num == (int)side) {
        return &drv->cached_track;
    }

    std::memset(&drv->cached_track, 0, sizeof(t_track));
    drv->cached_track_num = (int)track;
    drv->cached_side_num  = (int)side;

    uint32_t idx = track * drv->sides + side;
    if (idx >= DSK_TRACKMAX * DSK_SIDEMAX) return &drv->cached_track;
    uint32_t off = drv->track_offsets[idx];
    if (off == 0) return &drv->cached_track;

    const uint8_t *hdr_ptr = s_dskHeaderBuf;
    if (s_dskMem != nullptr) {
        if (off + 256u > s_dskMemSize) return &drv->cached_track;
        hdr_ptr = s_dskMem + off;
    } else {
        if (f_lseek(&s_dskFile, off) != FR_OK) return &drv->cached_track;
        UINT br = 0;
        if (f_read(&s_dskFile, s_dskHeaderBuf, 256, &br) != FR_OK || br != 256) {
            return &drv->cached_track;
        }
    }
    const t_track_header *th = (const t_track_header *)hdr_ptr;
    if (memcmp(th->id, "Track-Info", 10) != 0) {
        return &drv->cached_track;
    }

    unsigned int nsec = th->sectors;
    if (nsec > DSK_SECTORMAX) nsec = DSK_SECTORMAX;
    drv->cached_track.sectors = nsec;

    uint32_t data_pos = 0;
    for (unsigned int s = 0; s < nsec; s++) {
        const uint8_t *se = th->sector[s];
        t_sector *sec = &drv->cached_track.sector[s];
        sec->CHRN[0] = se[0];
        sec->CHRN[1] = se[1];
        sec->CHRN[2] = se[2];
        sec->CHRN[3] = se[3];
        sec->flags[0] = se[4];
        sec->flags[1] = se[5];
        uint32_t sz = (uint32_t)(se[6] | ((uint32_t)se[7] << 8));
        if (sz == 0) sz = 128u << (se[3] & 7u);
        if (data_pos + sz <= sizeof(s_dskTrackBuf)) {
            sec->data = s_dskTrackBuf + data_pos;
            t_sector_setSizes(sec, sz, sz);
            data_pos += sz;
        } else {
            sec->data = s_dskTrackBuf;
            t_sector_setSizes(sec, 0, 0);
        }
    }

    if (data_pos > 0) {
        if (s_dskMem != nullptr) {
            if (off + 256u + data_pos <= s_dskMemSize) {
                memcpy(s_dskTrackBuf, s_dskMem + off + 256u, data_pos);
            }
        } else {
            UINT br = 0;
            f_read(&s_dskFile, s_dskTrackBuf, data_pos, &br);
        }
    }
    drv->cached_track.size = data_pos;
    drv->cached_track.data = s_dskTrackBuf;
    return &drv->cached_track;
}

static int dsk_parse_header(const uint8_t *hdr, const char *name)
{
    const t_DSK_header *dh = (const t_DSK_header *)hdr;
    bool extended = (memcmp(dh->id, "EXTENDED", 8) == 0);
    bool standard = (memcmp(dh->id, "MV - CPC", 8) == 0);
    if (!extended && !standard) {
        return -1;
    }

    std::memset(&s_driveA, 0, sizeof(s_driveA));
    s_driveA.tracks = dh->tracks;
    s_driveA.sides  = dh->sides;
    if (s_driveA.tracks > DSK_TRACKMAX) s_driveA.tracks = DSK_TRACKMAX;
    if (s_driveA.sides > DSK_SIDEMAX) s_driveA.sides = DSK_SIDEMAX;
    s_driveA.cached_track_num = -1;
    s_driveA.cached_side_num  = -1;
    s_driveA.write_protected  = 1;
    if (name) {
        strncpy(s_driveA.filename, name, sizeof(s_driveA.filename) - 1);
    }

    uint32_t offset = 256;
    uint16_t std_trk_sz = (uint16_t)(hdr[0x32] | (hdr[0x33] << 8));
    for (unsigned int t = 0; t < s_driveA.tracks; t++) {
        for (unsigned int s = 0; s < s_driveA.sides; s++) {
            uint32_t idx = t * s_driveA.sides + s;
            uint32_t tsz = extended ? ((uint32_t)dh->track_size[idx] * 256u) : std_trk_sz;
            if (tsz > 0) {
                s_driveA.track_offsets[idx] = offset;
                offset += tsz;
            } else {
                s_driveA.track_offsets[idx] = 0;
            }
        }
    }

    s_dskOpen = true;
    return 0;
}

int cpc_disk_insert(int drive, const char *path)
{
    if (drive != 0 || !path || !*path) return -1;
    cpc_disk_eject(0);

    if (f_open(&s_dskFile, path, FA_READ) != FR_OK) return -1;
    UINT br = 0;
    if (f_read(&s_dskFile, s_dskHeaderBuf, 256, &br) != FR_OK || br != 256) {
        f_close(&s_dskFile);
        return -1;
    }

    if (dsk_parse_header(s_dskHeaderBuf, path) != 0) {
        f_close(&s_dskFile);
        return -1;
    }
    return 0;
}

int cpc_disk_insert_mem(const uint8_t *data, uint32_t size, const char *name)
{
    if (!data || size < 256u) return -1;
    cpc_disk_eject(0);
    s_dskMem = data;
    s_dskMemSize = size;
    if (dsk_parse_header(data, name ? name : "FLASH.DSK") != 0) {
        s_dskMem = nullptr;
        s_dskMemSize = 0;
        return -1;
    }
    return 0;
}

void cpc_disk_eject(int drive)
{
    if (drive != 0) return;
    if (s_dskOpen) {
        if (s_dskMem == nullptr) {
            f_close(&s_dskFile);
        }
        s_dskOpen = false;
    }
    s_dskMem = nullptr;
    s_dskMemSize = 0;
    std::memset(&s_driveA, 0, sizeof(s_driveA));
    s_driveA.cached_track_num = -1;
    s_driveA.cached_side_num  = -1;
}

int cpc_disk_is_inserted(int drive)
{
    return (drive == 0 && s_dskOpen) ? 1 : 0;
}

const char *cpc_disk_filename(int drive)
{
    return (drive == 0 && s_dskOpen) ? s_driveA.filename : "";
}

/* ------------------------------------------------------------------ */
/* Audio Flush (no-op: Synthesizer_Mono16 streams directly to PWM)    */
/* ------------------------------------------------------------------ */
static void flush_audio(void)
{
}

/* ------------------------------------------------------------------ */
/* Engine Init / Reset / Frame                                        */
/* ------------------------------------------------------------------ */
static void apply_rom_pointers(void)
{
    const uint8_t *base_rom = (CPC.model == 0) ? cpc464_rom : cpc6128_rom;
    pbROMlo = const_cast<byte *>(base_rom);
    pbROMhi = const_cast<byte *>(base_rom + 16384);
    pbExpansionROM = pbROMhi;
    std::memset(memmap_ROM, 0, sizeof(memmap_ROM));
    memmap_ROM[0] = pbROMhi;
    if (CPC.model != 0) {
        memmap_ROM[7] = const_cast<byte *>(amsdos_rom);
    }
}

int cpc_engine_init(void)
{
    std::memset(&z80, 0, sizeof(z80));
    std::memset(&CPC, 0, sizeof(CPC));
    std::memset(&CRTC, 0, sizeof(CRTC));
    std::memset(&FDC, 0, sizeof(FDC));
    std::memset(&GateArray, 0, sizeof(GateArray));
    std::memset(&PPI, 0, sizeof(PPI));
    std::memset(&PSG, 0, sizeof(PSG));
    std::memset(&VDU, 0, sizeof(VDU));
    std::memset(&s_driveA, 0, sizeof(s_driveA));
    std::memset(&s_driveB, 0, sizeof(s_driveB));
    s_driveA.cached_track_num = -1;
    s_driveA.cached_side_num  = -1;
    s_driveB.cached_track_num = -1;
    s_driveB.cached_side_num  = -1;
    std::memset(keyboard_matrix, 0xff, sizeof(keyboard_matrix));
    std::memset(g_pixels, 0, sizeof(g_pixels));
    std::memset(g_cpc_ram, 0, sizeof(g_cpc_ram));

    CPC.model = 2; // CPC 6128 par defaut
    CPC.ram_size = 128;
    CPC.speed = DEF_SPEED_SETTING;
    CPC.jumpers = 0x1e;
    CPC.scr_bpp = 8;
    CPC.snd_enabled = 1;
    CPC.snd_playback_rate = 5; // 15734 Hz (matches audioUpdateScanline)
    CPC.snd_bits = 1;          // 16-bit
    CPC.snd_stereo = 0;        // MONO
    CPC.snd_volume = 100;
    CPC.snd_buffersize = SND_BUFFER_SIZE;
    CPC.snd_bufferptr = pbSndBuffer;
    CPC.snd_ready = true;
    CPC.max_tracksize = 6144;
    CPC.limit_speed = 1;

    std::memset(scanline_buf, 0, sizeof(scanline_buf));
    CPC.scr_bps = CPC_SCR_WIDTH;
    CPC.scr_line_offs = 0;
    CPC.scr_base = scanline_buf;
    CPC.scr_pos = scanline_buf;
    CPC.scr_line_complete = scanline_complete;
    CPC.dwYScale = 1;

    fb_y_start = 21;
    crtc_fb_y_start = fb_y_start;

    pbRAM = g_cpc_ram;
    apply_rom_pointers();

    emulator_init();
    emulator_reset();
    setup_hw_palette();

    return 0;
}

void cpc_engine_reset(void)
{
    apply_rom_pointers();
    emulator_reset();
    setup_hw_palette();
}

bool g_cpc_skip_render = false;
volatile uint32_t g_cpc_render_ms = 0;
volatile uint32_t g_cpc_skip_ms = 0;
static uint8_t s_renderDiv = 3; // Default 1/3 (~17fps video / 50Hz CPU+Audio) to hit 50Hz on RP2040
static uint8_t s_renderFrameCnt = 0;

void cpc_engine_run_frame(void)
{
    int exit_code;
    if (s_renderDiv <= 1) {
        g_cpc_skip_render = false;
    } else {
        g_cpc_skip_render = (s_renderFrameCnt != 0);
        if (++s_renderFrameCnt >= s_renderDiv) s_renderFrameCnt = 0;
    }
    CPC.scr_base = scanline_buf;
    CPC.scr_pos = scanline_buf;

    uint32_t t0 = time_us_32();
    do {
        exit_code = z80_execute();
        if (exit_code == EC_SOUND_BUFFER) {
            flush_audio();
        } else if (exit_code == EC_BREAKPOINT) {
            cpc_monitor_break_hit(z80.PC.w.l);
            return;
        }
    } while (exit_code != EC_FRAME_COMPLETE);
    uint32_t dt_ms = (time_us_32() - t0) / 1000u;
    if (g_cpc_skip_render) g_cpc_skip_ms = dt_ms;
    else g_cpc_render_ms = dt_ms;
}

void cpc_key_matrix_set(int row, int bit, int pressed)
{
    if ((unsigned)row >= 16u || (unsigned)bit >= 8u) return;
    if (pressed) {
        keyboard_matrix[row] &= (byte)~(1u << bit);
    } else {
        keyboard_matrix[row] |= (byte)(1u << bit);
    }
}

uint8_t *cpc_get_keyboard_matrix(void)
{
    return keyboard_matrix;
}

int cpc_tape_insert(const char *path)
{
    return Tape_OpenSD(path) ? 0 : -1;
}

void cpc_tape_eject(void)
{
    Tape_CloseSD();
}

int cpc_tape_is_loaded(void)
{
    return Tape_IsInserted() ? 1 : 0;
}

void cpc_tape_set_motor(int on)
{
    CPC.tape_play_button = on ? 1 : 0;
}

void cpc_tape_rewind(void)
{
    Tape_Rewind();
}

void cpc_set_model_type(int model)
{
    CPC.model = (model == 0) ? 0 : 2;
    CPC.ram_size = (CPC.model == 0) ? 64 : 128;
    cpc_engine_reset();
}

int cpc_get_model_type(void)
{
    return CPC.model;
}

void cpc_set_monitor_mode(int mode)
{
    if (mode < 0 || mode > 2) mode = 0;
    s_monitorMode = mode;
    setup_hw_palette();
    // Refresh active Gate Array pens
    for (int i = 0; i < 17; i++) {
        graphics_set_palette((uint8_t)i, cpc_rgb_table[GateArray.ink_values[i] & 0x1F]);
    }
}

int cpc_get_monitor_mode(void)
{
    return s_monitorMode;
}

void cpc_set_fast_render(bool en)
{
    s_renderDiv = en ? 3 : 1;
    s_renderFrameCnt = 0;
    if (!en) g_cpc_skip_render = false;
}

bool cpc_get_fast_render(void)
{
    return s_renderDiv > 1;
}

void cpc_set_render_div(int div)
{
    if (div < 1) div = 1;
    if (div > 4) div = 4;
    s_renderDiv = (uint8_t)div;
    s_renderFrameCnt = 0;
    if (div == 1) g_cpc_skip_render = false;
}

int cpc_get_render_div(void)
{
    return (int)s_renderDiv;
}

/* Monitor / Z80 Bridge */
uint8_t cpc_mon_peek(int bank, uint16_t addr)
{
    if (bank == 1 && pbRAM) {
        return pbRAM[addr];
    } else if (bank == 2) {
        if (addr < 0x4000 && pbROMlo) return pbROMlo[addr];
        if (addr >= 0xC000 && pbROMhi) return pbROMhi[addr - 0xC000];
    }
    return membank_read[addr >> 14][addr & 0x3FFF];
}

void cpc_mon_poke(int bank, uint16_t addr, uint8_t val)
{
    if (bank == 1 && pbRAM) {
        pbRAM[addr] = val;
    } else {
        membank_write[addr >> 14][addr & 0x3FFF] = val;
    }
}

void cpc_mon_step_one(void)
{
    extern volatile bool g_cpc_single_step;
    g_cpc_single_step = true;
    int exit_code = z80_execute();
    g_cpc_single_step = false;
    if (exit_code == EC_SOUND_BUFFER) {
        flush_audio();
    }
}
