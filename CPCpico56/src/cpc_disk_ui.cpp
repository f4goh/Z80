/*
 * cpc_disk_ui.cpp - Navigateur MicroSD (.DSK / .CDT) pour CPCpico56
 */

#include "cpc_disk_ui.h"
#include "cpc_adapter.h"
#include "cpc_sna.h"
#include "board_config.h"

extern "C" {
#include "fatfs/ff.h"
}

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

extern uint8_t g_pixels[CPC_FB_WIDTH * CPC_FB_HEIGHT];
extern const uint8_t font_6x8[][8];

#define MAX_FILES 32
#define MAX_NAME  40

typedef struct {
    char    name[MAX_NAME];
    uint8_t type; // 0=DSK, 1=CDT, 2=DIR
} CpcFileEntry;

static CpcFileEntry s_entries[MAX_FILES];
static int  s_count = 0;
static int  s_sel = 0;
static int  s_scroll = 0;
static bool s_visible = false;
static bool s_dirty = false;
static char s_curPath[128] = "/cpc";
static char s_statusMsg[48] = "";

static void draw_text(int x, int y, const char *str, uint8_t fg, uint8_t bg)
{
    uint8_t *fb = g_pixels;
    int cx = x;
    while (*str && cx < 304) {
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

static int cmp_entries(const void *a, const void *b)
{
    const CpcFileEntry *ea = (const CpcFileEntry *)a;
    const CpcFileEntry *eb = (const CpcFileEntry *)b;
    if (ea->type == 2 && eb->type != 2) return -1;
    if (ea->type != 2 && eb->type == 2) return 1;
    return strcasecmp(ea->name, eb->name);
}

static void scan_dir(const char *path)
{
    s_count = 0;
    s_sel = 0;
    s_scroll = 0;
    s_statusMsg[0] = '\0';

    DIR dir;
    FILINFO fno;
    if (f_opendir(&dir, path) != FR_OK) {
        if (strcmp(path, "/") != 0) {
            strcpy(s_curPath, "/");
            if (f_opendir(&dir, "/") != FR_OK) {
                snprintf(s_statusMsg, sizeof(s_statusMsg), "SD card not found");
                return;
            }
        } else {
            snprintf(s_statusMsg, sizeof(s_statusMsg), "SD card not found");
            return;
        }
    }

    if (strcmp(s_curPath, "/") != 0) {
        strcpy(s_entries[s_count].name, "..");
        s_entries[s_count].type = 2;
        s_count++;
    }

    while (s_count < MAX_FILES) {
        if (f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == 0) break;
        if (fno.fname[0] == '.') continue;
        if (fno.fattrib & AM_DIR) {
            strncpy(s_entries[s_count].name, fno.fname, MAX_NAME - 1);
            s_entries[s_count].name[MAX_NAME - 1] = '\0';
            s_entries[s_count].type = 2;
            s_count++;
        } else {
            const char *ext = strrchr(fno.fname, '.');
            if (!ext) continue;
            uint8_t t = 255;
            if (strcasecmp(ext, ".dsk") == 0) t = 0;
            else if (strcasecmp(ext, ".cdt") == 0) t = 1;
            else if (strcasecmp(ext, ".sna") == 0) t = 3;
            if (t != 255) {
                strncpy(s_entries[s_count].name, fno.fname, MAX_NAME - 1);
                s_entries[s_count].name[MAX_NAME - 1] = '\0';
                s_entries[s_count].type = t;
                s_count++;
            }
        }
    }
    f_closedir(&dir);

    int sort_start = (s_count > 0 && strcmp(s_entries[0].name, "..") == 0) ? 1 : 0;
    if (s_count - sort_start > 1) {
        qsort(&s_entries[sort_start], s_count - sort_start, sizeof(CpcFileEntry), cmp_entries);
    }
}

void cpc_disk_ui_init(void)
{
    s_visible = false;
    s_dirty = false;
}

void cpc_disk_ui_show(void)
{
    s_visible = true;
    s_dirty = true;
    scan_dir(s_curPath);
}

void cpc_disk_ui_hide(void)
{
    s_visible = false;
    s_dirty = false;
}

bool cpc_disk_ui_is_visible(void)
{
    return s_visible;
}

void cpc_disk_ui_render(void)
{
    if (!s_visible || !s_dirty) return;
    s_dirty = false;

    int wx = 12, wy = 12, ww = 296, wh = 216;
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

    char hdr[48];
    snprintf(hdr, sizeof(hdr), "SD BROWSER: %.32s", s_curPath);
    draw_text(wx + 10, wy + 8, hdr, 253, 254);

    if (s_count == 0) {
        draw_text(wx + 12, wy + 34, s_statusMsg[0] ? s_statusMsg : "No .DSK / .CDT files found", 255, 254);
    } else {
        const int max_vis = 14;
        if (s_sel < s_scroll) s_scroll = s_sel;
        if (s_sel >= s_scroll + max_vis) s_scroll = s_sel - max_vis + 1;

        for (int i = 0; i < max_vis && (s_scroll + i) < s_count; i++) {
            int idx = s_scroll + i;
            uint8_t fg = (idx == s_sel) ? 254 : 255;
            uint8_t bg = (idx == s_sel) ? 253 : 254;
            const char *tag = (s_entries[idx].type == 2) ? "[DIR]" :
                              (s_entries[idx].type == 0) ? "[DSK]" :
                              (s_entries[idx].type == 3) ? "[SNA]" : "[CDT]";
            char line[48];
            snprintf(line, sizeof(line), "%s %-36s", tag, s_entries[idx].name);
            draw_text(wx + 10, wy + 26 + i * 12, line, fg, bg);
        }
    }

    draw_text(wx + 10, wy + wh - 14, "Up/Dn:Nav  Enter:Mount/Open  ESC/F11:Exit", 253, 254);
}

void cpc_disk_ui_key(uint8_t scancode, bool extended)
{
    if (!s_visible) return;
    if (extended) {
        if (scancode == 0x75 && s_sel > 0) { s_sel--; s_dirty = true; }
        else if (scancode == 0x72 && s_sel < s_count - 1) { s_sel++; s_dirty = true; }
        else if (scancode == 0x5A) goto do_select;
    } else {
        if (scancode == 0x76) { cpc_disk_ui_hide(); }
        else if (scancode == 0x5A) {
        do_select:
            if (s_count <= 0) return;
            CpcFileEntry *e = &s_entries[s_sel];
            if (e->type == 2) {
                if (strcmp(e->name, "..") == 0) {
                    char *sl = strrchr(s_curPath, '/');
                    if (sl && sl != s_curPath) *sl = '\0';
                    else strcpy(s_curPath, "/");
                } else {
                    if (strcmp(s_curPath, "/") == 0) snprintf(s_curPath, sizeof(s_curPath), "/%s", e->name);
                    else { strncat(s_curPath, "/", sizeof(s_curPath) - strlen(s_curPath) - 1); strncat(s_curPath, e->name, sizeof(s_curPath) - strlen(s_curPath) - 1); }
                }
                scan_dir(s_curPath);
                s_dirty = true;
            } else {
                char full[160];
                if (strcmp(s_curPath, "/") == 0) snprintf(full, sizeof(full), "/%s", e->name);
                else snprintf(full, sizeof(full), "%s/%s", s_curPath, e->name);

                if (e->type == 0) {
                    cpc_disk_insert(0, full);
                } else if (e->type == 1) {
                    cpc_tape_insert(full);
                    cpc_tape_set_motor(1);
                } else if (e->type == 3) {
                    cpc_sna_load(full);
                }
                cpc_disk_ui_hide();
            }
        }
    }
}
