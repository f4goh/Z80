/*
 * cpc_input.cpp - Clavier PS/2 QWERTY (+ Pave Numerique) + Manette NES unique
 * pour Amstrad CPC sur carte_pico56 (RP2040).
 *
 * Raccourcis :
 *   F9  : Moniteur / Desassembleur Z80
 *   F10 (ou Select+Start NES) : Menu Configuration OSD
 *   F11 : Navigateur MicroSD (.DSK / .CDT)
 *   F12 : Reset Amstrad CPC
 */

#include "cpc_input.h"
#include "cpc_adapter.h"
#include "cpc_monitor.h"
#include "cpc_config_menu.h"
#include "cpc_disk_ui.h"
#include "ps2_kbd.h"
#include "nes_ctrl.h"

#include <cstring>

#define K(row, bit) (int8_t)((((row) & 0x0F) << 3) | ((bit) & 7))

/* Auto-typer queue for fast-load RUN"..." commands */
static char     s_autoBuf[96];
static uint8_t  s_autoLen = 0;
static uint8_t  s_autoIdx = 0;
static uint8_t  s_autoTimer = 0;
static int8_t   s_autoHeldKey = -1;
static bool     s_autoHeldShift = false;

static int8_t ascii_to_cpc_key(char c, bool *need_shift)
{
    *need_shift = false;
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    switch (c) {
        case 'A': return K(8,5); case 'B': return K(6,6); case 'C': return K(7,6);
        case 'D': return K(7,5); case 'E': return K(7,2); case 'F': return K(6,5);
        case 'G': return K(6,4); case 'H': return K(5,4); case 'I': return K(4,3);
        case 'J': return K(5,5); case 'K': return K(4,5); case 'L': return K(4,4);
        case 'M': return K(4,6); case 'N': return K(5,6); case 'O': return K(4,2);
        case 'P': return K(3,3); case 'Q': return K(8,3); case 'R': return K(6,2);
        case 'S': return K(7,4); case 'T': return K(6,3); case 'U': return K(5,2);
        case 'V': return K(6,7); case 'W': return K(7,3); case 'X': return K(7,7);
        case 'Y': return K(5,3); case 'Z': return K(8,7);
        case '0': return K(4,0); case '1': return K(8,0); case '2': return K(8,1);
        case '3': return K(7,1); case '4': return K(7,0); case '5': return K(6,1);
        case '6': return K(6,0); case '7': return K(5,1); case '8': return K(5,0);
        case '9': return K(4,1);
        case '"': *need_shift = true; return K(8,1);
        case ' ': return K(5,7);
        case '.': return K(3,7);
        case ',': return K(4,7);
        case '/': return K(3,6);
        case '-': return K(3,1);
        case '\r': case '\n': return K(2,2);
        default: return -1;
    }
}

void cpc_type_string(const char *str)
{
    if (!str) return;
    if (s_autoHeldKey >= 0) {
        cpc_key_matrix_set((s_autoHeldKey >> 3) & 0x0F, s_autoHeldKey & 7, 0);
        s_autoHeldKey = -1;
    }
    if (s_autoHeldShift) {
        cpc_key_matrix_set(2, 5, 0);
        s_autoHeldShift = false;
    }
    size_t len = strlen(str);
    if (len >= sizeof(s_autoBuf)) len = sizeof(s_autoBuf) - 1;
    memcpy(s_autoBuf, str, len);
    s_autoBuf[len] = '\0';
    s_autoLen = (uint8_t)len;
    s_autoIdx = 0;
    s_autoTimer = 0;
}

static void auto_type_tick(void)
{
    if (s_autoIdx >= s_autoLen) return;
    if (s_autoTimer > 0) {
        s_autoTimer--;
        if (s_autoTimer == 0 && s_autoHeldKey >= 0) {
            cpc_key_matrix_set((s_autoHeldKey >> 3) & 0x0F, s_autoHeldKey & 7, 0);
            s_autoHeldKey = -1;
            if (s_autoHeldShift) {
                cpc_key_matrix_set(2, 5, 0);
                s_autoHeldShift = false;
            }
            s_autoTimer = 2; // 2-frame gap before next key
        }
        return;
    }

    char c = s_autoBuf[s_autoIdx++];
    if (c == '\x01') {
        s_autoTimer = 75; // ~1.5s boot wait after reset
        return;
    }
    bool sh = false;
    int8_t k = ascii_to_cpc_key(c, &sh);
    if (k >= 0) {
        if (sh) {
            cpc_key_matrix_set(2, 5, 1);
            s_autoHeldShift = true;
        }
        cpc_key_matrix_set((k >> 3) & 0x0F, k & 7, 1);
        s_autoHeldKey = k;
        s_autoTimer = 2; // hold 2 frames
    }
}

// PS/2 Set-2 non-extended scancodes -> Amstrad CPC matrix (row<<3 | bit)
// Numpad 0..9 -> CPC F0..F9 (or digits), KP Enter -> CPC Enter
static const int8_t ps2_to_cpc[128] = {
    -1,       -1,       -1,       -1,       // 00-03
    -1,       -1,       -1,       -1,       // 04-07
    -1,       -1,       -1,       -1,       // 08-0B
    -1,       K(8, 4),  K(3, 0),  -1,       // 0C-0F: -, Tab, `(^), -
    -1,       K(1, 1),  K(2, 5),  -1,       // 10-13: -, LAlt(COPY), LShift, -
    K(2, 7),  K(8, 3),  K(8, 0),  -1,       // 14-17: LCtrl, Q, 1, -
    -1,       -1,       K(8, 7),  K(7, 4),  // 18-1B: -, -, Z, S
    K(8, 5),  K(7, 3),  K(8, 1),  -1,       // 1C-1F: A, W, 2, -
    -1,       K(7, 6),  K(7, 7),  K(7, 5),  // 20-23: -, C, X, D
    K(7, 2),  K(7, 0),  K(7, 1),  -1,       // 24-27: E, 4, 3, -
    -1,       K(5, 7),  K(6, 7),  K(6, 5),  // 28-2B: -, Space, V, F
    K(6, 3),  K(6, 2),  K(6, 1),  -1,       // 2C-2F: T, R, 5, -
    -1,       K(5, 6),  K(6, 6),  K(5, 4),  // 30-33: -, N, B, H
    K(6, 4),  K(5, 3),  K(6, 0),  -1,       // 34-37: G, Y, 6, -
    -1,       -1,       K(4, 6),  K(5, 5),  // 38-3B: -, -, M, J
    K(5, 2),  K(5, 1),  K(5, 0),  -1,       // 3C-3F: U, 7, 8, -
    -1,       K(4, 7),  K(4, 5),  K(4, 3),  // 40-43: -, ,, K, I
    K(4, 2),  K(4, 0),  K(4, 1),  -1,       // 44-47: O, 0, 9, -
    -1,       K(3, 7),  K(3, 6),  K(4, 4),  // 48-4B: -, ., /, L
    K(3, 5),  K(3, 3),  K(3, 1),  -1,       // 4C-4F: ;, P, -, -
    -1,       -1,       K(3, 2),  -1,       // 50-53: -, -, ', -
    K(2, 1),  K(3, 4),  -1,       -1,       // 54-57: [, =, -, -
    K(8, 6),  K(2, 5),  K(2, 2),  K(2, 3),  // 58-5B: CapsLock, RShift, Return, ]
    -1,       K(2, 6),  -1,       -1,       // 5C-5F: -, \, -, -
    -1,       -1,       -1,       -1,       // 60-63: -
    -1,       -1,       K(9, 7),  -1,       // 64-67: -, -, Backspace(DEL), -
    -1,       K(1, 5),  -1,       K(2, 4),  // 68-6B: -, KP1(F1), -, KP4(F4)
    K(1, 2),  -1,       -1,       -1,       // 6C-6F: KP7(F7), -, -, -
    K(1, 7),  K(0, 7),  K(1, 6),  K(1, 4),  // 70-73: KP0(F0), KP., KP2(F2), KP5(F5)
    K(0, 4),  K(1, 3),  K(8, 2),  -1,       // 74-77: KP6(F6), KP8(F8), Esc, -
    -1,       K(3, 4),  K(0, 5),  K(3, 1),  // 78-7B: -, KP+, KP3(F3), KP-
    K(3, 5),  K(0, 3),  -1,       -1        // 7C-7F: KP*, KP9(F9), -, -
};

static inline int8_t get_extended_cpc_key(uint8_t code)
{
    switch (code) {
        case 0x11: return K(1, 1); // RAlt -> COPY
        case 0x14: return K(2, 7); // RCtrl -> CTRL
        case 0x4A: return K(3, 6); // KP /
        case 0x5A: return K(0, 6); // KP Enter -> CPC ENTER
        case 0x6B: return K(1, 0); // Left
        case 0x72: return K(0, 2); // Down
        case 0x74: return K(0, 1); // Right
        case 0x75: return K(0, 0); // Up
        case 0x70: return K(1, 1); // Insert -> COPY
        case 0x71: return K(2, 0); // Delete -> CLR
        default:   return -1;
    }
}

static uint8_t ps2_to_ascii_monitor(uint8_t code, bool extended, bool shift)
{
    if (extended) {
        if (code == 0x5A) return '\r';
        if (code == 0x4A) return '/';
        return 0;
    }
    if (code == 0x5A) return '\r';
    if (code == 0x66) return 0x08;
    if (code == 0x76) return 0x1B;
    if (code == 0x29) return ' ';

    switch (code) {
        case 0x70: return '0'; case 0x69: return '1'; case 0x72: return '2';
        case 0x7A: return '3'; case 0x6B: return '4'; case 0x73: return '5';
        case 0x74: return '6'; case 0x6C: return '7'; case 0x75: return '8';
        case 0x7D: return '9'; case 0x71: return '.'; case 0x79: return '+';
        case 0x7B: return '-'; case 0x7C: return '*';
    }

    switch (code) {
        case 0x1C: return shift ? 'A' : 'a'; case 0x32: return shift ? 'B' : 'b';
        case 0x21: return shift ? 'C' : 'c'; case 0x23: return shift ? 'D' : 'd';
        case 0x24: return shift ? 'E' : 'e'; case 0x2B: return shift ? 'F' : 'f';
        case 0x34: return shift ? 'G' : 'g'; case 0x33: return shift ? 'H' : 'h';
        case 0x43: return shift ? 'I' : 'i'; case 0x3B: return shift ? 'J' : 'j';
        case 0x42: return shift ? 'K' : 'k'; case 0x4B: return shift ? 'L' : 'l';
        case 0x3A: return shift ? 'M' : 'm'; case 0x31: return shift ? 'N' : 'n';
        case 0x44: return shift ? 'O' : 'o'; case 0x4D: return shift ? 'P' : 'p';
        case 0x15: return shift ? 'Q' : 'q'; case 0x2D: return shift ? 'R' : 'r';
        case 0x1B: return shift ? 'S' : 's'; case 0x2C: return shift ? 'T' : 't';
        case 0x3C: return shift ? 'U' : 'u'; case 0x2A: return shift ? 'V' : 'v';
        case 0x1D: return shift ? 'W' : 'w'; case 0x22: return shift ? 'X' : 'x';
        case 0x35: return shift ? 'Y' : 'y'; case 0x1A: return shift ? 'Z' : 'z';
        case 0x45: return shift ? ')' : '0'; case 0x16: return shift ? '!' : '1';
        case 0x1E: return shift ? '@' : '2'; case 0x26: return shift ? '#' : '3';
        case 0x25: return shift ? '$' : '4'; case 0x2E: return shift ? '%' : '5';
        case 0x36: return shift ? '^' : '6'; case 0x3D: return shift ? '&' : '7';
        case 0x3E: return shift ? '*' : '8'; case 0x46: return shift ? '(' : '9';
        case 0x4E: return shift ? '_' : '-'; case 0x55: return shift ? '+' : '=';
        case 0x54: return shift ? '{' : '['; case 0x5B: return shift ? '}' : ']';
        case 0x4C: return shift ? ':' : ';'; case 0x52: return shift ? '"' : '\'';
        case 0x41: return shift ? '<' : ','; case 0x49: return shift ? '>' : '.';
        case 0x4A: return shift ? '?' : '/'; case 0x5D: return shift ? '|' : '\\';
        default: return 0;
    }
}

static Ps2Decoder s_ps2Dec;
static bool s_lshift = false;
static bool s_rshift = false;
static uint8_t s_kbdJoyMask = 0;

void cpc_input_reset_keys(void)
{
    uint8_t *m = cpc_get_keyboard_matrix();
    memset(m, 0xFF, 16);
    s_lshift = false;
    s_rshift = false;
    s_kbdJoyMask = 0;
}

void cpc_input_init(void)
{
    cpc_input_reset_keys();
    ps2_decoder_reset(&s_ps2Dec);
    ps2kbd_begin();
    nes_begin();
    nes_read_start();
    cpc_disk_ui_init();
}

static void apply_cpc_key(int8_t key, bool pressed)
{
    if (key < 0) return;
    int row = (key >> 3) & 0x0F;
    int bit = key & 7;
    cpc_key_matrix_set(row, bit, pressed ? 1 : 0);
}

static void handle_key_event(const Ps2KeyEvent *ev)
{
    uint8_t code = ev->code;
    bool pressed = ev->pressed;

    if (!ev->extended && code == 0x12) s_lshift = pressed;
    if (!ev->extended && code == 0x59) s_rshift = pressed;

    // F9 (0x01) : Moniteur Z80
    if (code == 0x01 && !ev->extended) {
        if (pressed) {
            cpc_input_reset_keys();
            if (cpc_monitor_is_open()) cpc_monitor_close();
            else {
                if (cpc_config_menu_is_open()) cpc_config_menu_close();
                if (cpc_disk_ui_is_visible()) cpc_disk_ui_hide();
                cpc_monitor_open();
            }
        }
        return;
    }

    // F10 (0x09) : Menu Configuration OSD
    if (code == 0x09 && !ev->extended) {
        if (pressed) {
            cpc_input_reset_keys();
            if (cpc_config_menu_is_open()) cpc_config_menu_close();
            else {
                if (cpc_monitor_is_open()) cpc_monitor_close();
                if (cpc_disk_ui_is_visible()) cpc_disk_ui_hide();
                cpc_config_menu_open();
            }
        }
        return;
    }

    // F11 (0x78) : Selecteur MicroSD (.DSK / .CDT)
    if (code == 0x78 && !ev->extended) {
        if (pressed) {
            cpc_input_reset_keys();
            if (cpc_disk_ui_is_visible()) cpc_disk_ui_hide();
            else {
                if (cpc_monitor_is_open()) cpc_monitor_close();
                if (cpc_config_menu_is_open()) cpc_config_menu_close();
                cpc_disk_ui_show();
            }
        }
        return;
    }

    // F12 (0x07) : Reset Amstrad CPC
    if (code == 0x07 && !ev->extended) {
        if (pressed) {
            cpc_input_reset_keys();
            cpc_engine_reset();
        }
        return;
    }

    if (cpc_monitor_is_open()) {
        if (pressed) {
            uint8_t ascii = ps2_to_ascii_monitor(code, ev->extended, s_lshift || s_rshift);
            if (ascii != 0) cpc_monitor_key(ascii);
        }
        return;
    }

    if (cpc_config_menu_is_open()) {
        if (pressed) {
            if (ev->extended) {
                if (code == 0x75) cpc_config_menu_key(0x0B);
                else if (code == 0x72) cpc_config_menu_key(0x0A);
                else if (code == 0x6B) cpc_config_menu_key(0x08);
                else if (code == 0x74) cpc_config_menu_key(0x15);
                else if (code == 0x5A) cpc_config_menu_key(0x0D);
            } else {
                if (code == 0x5A) cpc_config_menu_key(0x0D);
                else if (code == 0x76) { cpc_input_reset_keys(); cpc_config_menu_close(); }
            }
        }
        return;
    }

    if (cpc_disk_ui_is_visible()) {
        if (pressed) {
            cpc_disk_ui_key(code, ev->extended);
        }
        return;
    }

    // Touches CPC normales + miroir Flèches/RCtrl vers Joystick 0
    // (Ne PAS refléter ESPACE vers Joystick 0 : sur Fruity Frank, ESPACE sélectionne le mode Clavier !)
    if (ev->extended) {
        if (code == 0x75) { if (pressed) s_kbdJoyMask |= 0x01; else s_kbdJoyMask &= ~0x01; }
        else if (code == 0x72) { if (pressed) s_kbdJoyMask |= 0x02; else s_kbdJoyMask &= ~0x02; }
        else if (code == 0x6B) { if (pressed) s_kbdJoyMask |= 0x04; else s_kbdJoyMask &= ~0x04; }
        else if (code == 0x74) { if (pressed) s_kbdJoyMask |= 0x08; else s_kbdJoyMask &= ~0x08; }
        else if (code == 0x14) { if (pressed) s_kbdJoyMask |= 0x10; else s_kbdJoyMask &= ~0x10; } // RCtrl -> Fire1
        apply_cpc_key(get_extended_cpc_key(code), pressed);
    } else if (code < 128) {
        if (code == 0x12 || code == 0x59) {
            apply_cpc_key(K(2, 5), s_lshift || s_rshift);
        } else {
            apply_cpc_key(ps2_to_cpc[code], pressed);
        }
    }
}

void cpc_input_poll(void)
{
    uint8_t raw = 0;
    while ((raw = ps2kbd_read()) != 0) {
        Ps2KeyEvent ev;
        if (ps2_decoder_feed(&s_ps2Dec, raw, &ev)) {
            handle_key_event(&ev);
        }
    }

    // Manette NES (Port 1 ou Port 2) -> CPC Joystick 0 (row 9) + Fleches/Espace
    auto_type_tick();
    nes_read_finish();
    uint8_t nes1 = nes_get_state_1();
    uint8_t nes2 = nes_get_state_2();
    uint8_t nes = nes1 & nes2;
    nes_read_start();

    static bool s_prevMenuCombo = false;
    bool menu_combo = (((nes & 0x30u) == 0u) && nes != 0xFFu);
    if (menu_combo && !s_prevMenuCombo) {
        cpc_input_reset_keys();
        if (cpc_config_menu_is_open()) cpc_config_menu_close();
        else {
            if (cpc_monitor_is_open()) cpc_monitor_close();
            if (cpc_disk_ui_is_visible()) cpc_disk_ui_hide();
            cpc_config_menu_open();
        }
    }
    s_prevMenuCombo = menu_combo;

    if (cpc_config_menu_is_open()) {
        static uint8_t s_prevNes1 = 0xFFu;
        uint8_t pe = (uint8_t)((s_prevNes1 ^ nes) & (~nes));
        s_prevNes1 = nes;
        if (pe & 0x08u) cpc_config_menu_key(0x0B);
        if (pe & 0x04u) cpc_config_menu_key(0x0A);
        if (pe & 0x02u) cpc_config_menu_key(0x08);
        if (pe & 0x01u) cpc_config_menu_key(0x15);
        if (pe & 0x80u) cpc_config_menu_key(0x0D);
        if (pe & 0x40u) { cpc_input_reset_keys(); cpc_config_menu_close(); }
        return;
    }

    // CPC Joystick 0 is matrix row 9 (PURE Joystick 0 — do NOT mirror to Space/Cursor keys,
    // otherwise games like Fruity Frank detect Space/keyboard and disable Joystick mode!):
    // bit 0=Up, bit 1=Down, bit 2=Left, bit 3=Right, bit 4=Fire1 (A), bit 5=Fire2 (B)
    uint8_t nesJoy = 0;
    if (nes != 0xFFu) {
        if (!(nes & 0x08u)) nesJoy |= 0x01; // Up
        if (!(nes & 0x04u)) nesJoy |= 0x02; // Down
        if (!(nes & 0x02u)) nesJoy |= 0x04; // Left
        if (!(nes & 0x01u)) nesJoy |= 0x08; // Right
        if (!(nes & 0x80u)) nesJoy |= 0x10; // Fire 1 (A)
        if (!(nes & 0x40u)) nesJoy |= 0x20; // Fire 2 (B)
    }
    uint8_t joy0 = nesJoy | s_kbdJoyMask;
    for (int b = 0; b < 6; b++) {
        cpc_key_matrix_set(9, b, (joy0 & (1u << b)) != 0);
    }
}
