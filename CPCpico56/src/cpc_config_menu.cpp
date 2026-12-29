/*
 * cpc_config_menu.cpp - Menu OSD Amstrad CPC pour carte_pico56 (RP2040 VGA)
 */

#include "cpc_config_menu.h"
#include "cpc_adapter.h"
#include "cpc_monitor.h"
#include "cpc_disk_ui.h"
#include "cpc_sna.h"
#include "cpc_builtin_media.h"
#include "board_config.h"
#include "audio.h"
#include "cap32/cap32.h"

#include <stdio.h>
#include <string.h>

extern t_CPC CPC;
extern uint8_t g_pixels[CPC_FB_WIDTH * CPC_FB_HEIGHT];
extern const uint8_t font_6x8[][8];

static bool s_menuOpen = false;
static bool s_menuDirty = false;
static int  s_sel = 0;
static int  s_demoIdx = 0;

#define CPC_MENU_ITEMS 15

static void draw_text(int x, int y, const char *str, uint8_t fg, uint8_t bg)
{
    uint8_t *fb = g_pixels;
    int cx = x;
    while (*str && cx < 308) {
        char ch = *str++;
        if (ch < 32 || ch > 126) ch = ' ';
        const uint8_t *glyph = font_6x8[(unsigned char)ch - 32];
        for (int r = 0; r < 8; r++) {
            uint8_t bits = glyph[r];
            uint8_t *dst = fb + (y + r) * CPC_FB_WIDTH + cx;
            for (int c = 0; c < 6; c++) {
                dst[c] = (bits & (0x80 >> c)) ? fg : bg;
            }
        }
        cx += 6;
    }
}

void cpc_config_menu_open(void)
{
    s_menuOpen = true;
    s_menuDirty = true;
}

void cpc_config_menu_close(void)
{
    s_menuOpen = false;
    s_menuDirty = false;
}

bool cpc_config_menu_is_open(void)
{
    return s_menuOpen;
}

void cpc_config_menu_render(void)
{
    if (!s_menuOpen || !s_menuDirty) return;
    s_menuDirty = false;

    int wx = 12, wy = 10, ww = 296, wh = 220;
    for (int y = wy; y < wy + wh; y++) {
        memset(g_pixels + y * CPC_FB_WIDTH + wx, 254, ww);
    }
    for (int x = wx; x < wx + ww; x++) {
        g_pixels[wy * CPC_FB_WIDTH + x] = 253;
        g_pixels[(wy + wh - 1) * CPC_FB_WIDTH + x] = 253;
    }
    for (int y = wy; y < wy + wh; y++) {
        g_pixels[y * CPC_FB_WIDTH + wx] = 253;
        g_pixels[y * CPC_FB_WIDTH + wx + ww - 1] = 253;
    }

    extern volatile uint32_t g_cpc_actual_fps;
    extern volatile uint32_t g_cpc_render_ms;
    extern volatile uint32_t g_cpc_skip_ms;
    char hdr[52];
    snprintf(hdr, sizeof(hdr), "CPC PICO56 [%luHz R:%lums S:%lums]",
             (unsigned long)g_cpc_actual_fps,
             (unsigned long)g_cpc_render_ms,
             (unsigned long)g_cpc_skip_ms);
    draw_text(wx + 24, wy + 6, hdr, 253, 254);

    static const char *mon_names[3] = { "Colour", "Green Phosphor", "Greyscale" };
    char line[52];
    int itemY = wy + 20;
    int stepY = 12;

    for (int i = 0; i < CPC_MENU_ITEMS; i++) {
        uint8_t fg = (s_sel == i) ? 254 : 255;
        uint8_t bg = (s_sel == i) ? 253 : 254;
        switch (i) {
            case 0:
                snprintf(line, sizeof(line), "Fast Load: Fruity Frank (Flash)");
                break;
            case 1:
                snprintf(line, sizeof(line), "BASIC Demo <%02d/%02d>: %-22.22s",
                         s_demoIdx + 1, CPC_BASIC_DEMO_COUNT,
                         g_cpcBasicDemos[s_demoIdx].title);
                break;
            case 2:
                snprintf(line, sizeof(line), "SD Browser (.DSK/.CDT/.SNA) F11");
                break;
            case 3:
                snprintf(line, sizeof(line), "Save Snapshot (/cpc/QUICK.SNA)");
                break;
            case 4:
                snprintf(line, sizeof(line), "Load Snapshot (/cpc/QUICK.SNA)");
                break;
            case 5:
                snprintf(line, sizeof(line), "CPC Model: %s",
                         cpc_get_model_type() == 0 ? "CPC 464 (64K)" : "CPC 6128 (128K)");
                break;
            case 6:
                snprintf(line, sizeof(line), "Monitor: %s", mon_names[cpc_get_monitor_mode()]);
                break;
            case 7: {
                int d = cpc_get_render_div();
                static const char *rnames[5] = { "", "1/1 (50fps)", "1/2 (25fps)", "1/3 (17fps)", "1/4 (12fps)" };
                snprintf(line, sizeof(line), "Video Render: %s", rnames[(d >= 1 && d <= 4) ? d : 3]);
                break;
            }
            case 8:
                snprintf(line, sizeof(line), "Tape Play: %s (%s)",
                         CPC.tape_play_button ? "PLAYING" : "STOPPED",
                         cpc_tape_is_loaded() ? "CDT OK" : "Empty");
                break;
            case 9:
                snprintf(line, sizeof(line), "Rewind Tape (CDT)");
                break;
            case 10:
                snprintf(line, sizeof(line), "Eject Disk A / Tape");
                break;
            case 11:
                snprintf(line, sizeof(line), "Audio Volume: %s (%d%%)",
                         audioGetMute() ? "MUTE" : "ON", audioGetVolume());
                break;
            case 12:
                snprintf(line, sizeof(line), "Audio DC Filter: %s",
                         audioGetDcFilter() ? "ON" : "OFF");
                break;
            case 13:
                snprintf(line, sizeof(line), "Z80 Monitor / Asm (F9)");
                break;
            case 14:
                snprintf(line, sizeof(line), "Reset Amstrad CPC (F12)");
                break;
        }
        draw_text(wx + 10, itemY + i * stepY, line, fg, bg);
    }

    draw_text(wx + 10, wy + wh - 12, "Up/Dn:Nav L/R:Val Enter/A:OK F10:Exit", 253, 254);
}

void cpc_config_menu_key(uint8_t key)
{
    if (!s_menuOpen) return;

    if (key == 0x0B) {
        s_sel = (s_sel + CPC_MENU_ITEMS - 1) % CPC_MENU_ITEMS;
        s_menuDirty = true;
    } else if (key == 0x0A) {
        s_sel = (s_sel + 1) % CPC_MENU_ITEMS;
        s_menuDirty = true;
    } else if (key == 0x08) {
        if (s_sel == 1) s_demoIdx = (s_demoIdx + CPC_BASIC_DEMO_COUNT - 1) % CPC_BASIC_DEMO_COUNT;
        else if (s_sel == 5) cpc_set_model_type(cpc_get_model_type() == 0 ? 2 : 0);
        else if (s_sel == 6) cpc_set_monitor_mode((cpc_get_monitor_mode() + 2) % 3);
        else if (s_sel == 7) {
            int d = cpc_get_render_div();
            cpc_set_render_div(d <= 1 ? 4 : d - 1);
        }
        else if (s_sel == 8) cpc_tape_set_motor(!CPC.tape_play_button);
        else if (s_sel == 11) {
            int v = audioGetVolume();
            if (v > 0) audioSetVolume((uint8_t)(v - 25));
            if (audioGetVolume() == 0) audioSetMute(true);
        } else if (s_sel == 12) audioSetDcFilter(!audioGetDcFilter());
        s_menuDirty = true;
    } else if (key == 0x15) {
        if (s_sel == 1) s_demoIdx = (s_demoIdx + 1) % CPC_BASIC_DEMO_COUNT;
        else if (s_sel == 5) cpc_set_model_type(cpc_get_model_type() == 0 ? 2 : 0);
        else if (s_sel == 6) cpc_set_monitor_mode((cpc_get_monitor_mode() + 1) % 3);
        else if (s_sel == 7) {
            int d = cpc_get_render_div();
            cpc_set_render_div(d >= 4 ? 1 : d + 1);
        }
        else if (s_sel == 8) cpc_tape_set_motor(!CPC.tape_play_button);
        else if (s_sel == 11) {
            audioSetMute(false);
            int v = audioGetVolume();
            if (v < 100) audioSetVolume((uint8_t)(v + 25));
        } else if (s_sel == 12) audioSetDcFilter(!audioGetDcFilter());
        s_menuDirty = true;
    } else if (key == 0x0D) {
        switch (s_sel) {
            case 0:
                cpc_disk_insert_mem(k_fruity_frank_dsk, (uint32_t)sizeof(k_fruity_frank_dsk), "FRUITY.DSK");
                cpc_engine_reset();
                cpc_type_string("\x01RUN\"FRUITY\r");
                cpc_config_menu_close();
                break;
            case 1: {
                char cmd[32];
                cpc_disk_insert_mem(k_basic_demos_dsk, (uint32_t)sizeof(k_basic_demos_dsk), "DEMOS.DSK");
                cpc_engine_reset();
                snprintf(cmd, sizeof(cmd), "\x01RUN\"%s\r", g_cpcBasicDemos[s_demoIdx].code);
                cpc_type_string(cmd);
                cpc_config_menu_close();
                break;
            }
            case 2:
                cpc_config_menu_close();
                cpc_disk_ui_show();
                break;
            case 3:
                cpc_sna_save("/cpc/QUICK.SNA");
                cpc_config_menu_close();
                break;
            case 4:
                cpc_sna_load("/cpc/QUICK.SNA");
                cpc_config_menu_close();
                break;
            case 5:
                cpc_set_model_type(cpc_get_model_type() == 0 ? 2 : 0);
                s_menuDirty = true;
                break;
            case 6:
                cpc_set_monitor_mode((cpc_get_monitor_mode() + 1) % 3);
                s_menuDirty = true;
                break;
            case 7: {
                int d = cpc_get_render_div();
                cpc_set_render_div(d >= 4 ? 1 : d + 1);
                s_menuDirty = true;
                break;
            }
            case 8:
                cpc_tape_set_motor(!CPC.tape_play_button);
                s_menuDirty = true;
                break;
            case 9:
                cpc_tape_rewind();
                s_menuDirty = true;
                break;
            case 10:
                cpc_disk_eject(0);
                cpc_tape_eject();
                s_menuDirty = true;
                break;
            case 11:
                audioSetMute(!audioGetMute());
                s_menuDirty = true;
                break;
            case 12:
                audioSetDcFilter(!audioGetDcFilter());
                s_menuDirty = true;
                break;
            case 13:
                cpc_config_menu_close();
                cpc_monitor_open();
                break;
            case 14:
                cpc_engine_reset();
                cpc_config_menu_close();
                break;
        }
    }
}
