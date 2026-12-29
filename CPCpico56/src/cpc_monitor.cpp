/*
 * cpc_monitor.cpp - Moniteur / Desassembleur / Mini-Assembleur Z80 pour Amstrad CPC
 * Inspire de VICE et C64_EMUL8R_GIT, adapte pour carte_pico56 (VGA 320x240, F9).
 */

#include "cpc_monitor.h"
#include "cpc_adapter.h"
#include "cpc_sna.h"
#include "board_config.h"
#include "cap32/cap32.h"
#include "cap32/z80.h"
#include "cap32/disk.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>

extern t_z80regs z80;
extern t_CPC CPC;
extern t_CRTC CRTC;
extern t_FDC FDC;
extern t_GateArray GateArray;
extern t_PPI PPI;
extern t_PSG PSG;

extern uint8_t g_pixels[CPC_FB_WIDTH * CPC_FB_HEIGHT];

#define MON_LINES 24
#define MON_COLS  40

static bool     s_monActive = false;
static bool     s_monDirty  = false;
static char     s_lineBuf[80];
static int      s_lineIdx = 0;
static char     s_screenText[MON_LINES][MON_COLS + 1];
static int      s_curLine = 0;
static uint16_t s_lastAddr = 0x4000;
static int32_t  s_asmAddr = -1;
static int      s_bank = 0; // 0=cpu, 1=ram, 2=rom

#define MAX_BP 8
typedef struct {
    bool     active;
    uint16_t addr;
    uint32_t hits;
} MonBreakpoint;
static MonBreakpoint s_bps[MAX_BP];
volatile bool g_cpc_bp_active = false;

static const char *s_bankNames[] = { "cpu", "ram", "rom" };

/* --------------------------------------------------------------------------
 * Z80 Disassembler (main + CB + ED + DD/FD + DDCB/FDCB)
 * -------------------------------------------------------------------------- */
static const char * const s_r8[8]   = { "B", "C", "D", "E", "H", "L", "(HL)", "A" };
static const char * const s_r16[4]  = { "BC", "DE", "HL", "SP" };
static const char * const s_r16af[4]= { "BC", "DE", "HL", "AF" };
static const char * const s_cc[8]   = { "NZ", "Z", "NC", "C", "PO", "PE", "P", "M" };
static const char * const s_alu[8]  = { "ADD A,", "ADC A,", "SUB ", "SBC A,", "AND ", "XOR ", "OR ", "CP " };
static const char * const s_rot[8]  = { "RLC", "RRC", "RL", "RR", "SLA", "SRA", "SLL", "SRL" };

static inline uint8_t rd8(uint16_t a) { return cpc_mon_peek(s_bank, a); }
static inline uint16_t rd16(uint16_t a) { return (uint16_t)(rd8(a) | (rd8((uint16_t)(a + 1)) << 8)); }

static uint8_t disasm_z80(uint16_t addr, char *out, size_t out_sz)
{
    uint16_t pc = addr;
    uint8_t op = rd8(pc++);
    char mnem[32] = "???";

    // Handle DD / FD prefix
    const char *idx_name = nullptr;
    if (op == 0xDD || op == 0xFD) {
        idx_name = (op == 0xDD) ? "IX" : "IY";
        op = rd8(pc++);
        if (op == 0xCB) {
            int8_t d = (int8_t)rd8(pc++);
            uint8_t cbop = rd8(pc++);
            uint8_t x = cbop >> 6;
            uint8_t y = (cbop >> 3) & 7;
            uint8_t z = cbop & 7;
            char mem[16];
            snprintf(mem, sizeof(mem), "(%s%+d)", idx_name, d);
            if (x == 0) snprintf(mnem, sizeof(mnem), "%s %s", s_rot[y], mem);
            else if (x == 1) snprintf(mnem, sizeof(mnem), "BIT %u,%s", y, mem);
            else if (x == 2) snprintf(mnem, sizeof(mnem), "RES %u,%s", y, mem);
            else snprintf(mnem, sizeof(mnem), "SET %u,%s", y, mem);
            goto done;
        }
    }

    if (op == 0xCB && !idx_name) {
        uint8_t cb = rd8(pc++);
        uint8_t x = cb >> 6, y = (cb >> 3) & 7, z = cb & 7;
        if (x == 0) snprintf(mnem, sizeof(mnem), "%s %s", s_rot[y], s_r8[z]);
        else if (x == 1) snprintf(mnem, sizeof(mnem), "BIT %u,%s", y, s_r8[z]);
        else if (x == 2) snprintf(mnem, sizeof(mnem), "RES %u,%s", y, s_r8[z]);
        else snprintf(mnem, sizeof(mnem), "SET %u,%s", y, s_r8[z]);
    } else if (op == 0xED && !idx_name) {
        uint8_t ed = rd8(pc++);
        uint8_t x = ed >> 6, y = (ed >> 3) & 7, z = ed & 7;
        if (x == 1) {
            if (z == 0) snprintf(mnem, sizeof(mnem), "IN %s,(C)", y == 6 ? "F" : s_r8[y]);
            else if (z == 1) snprintf(mnem, sizeof(mnem), "OUT (C),%s", y == 6 ? "0" : s_r8[y]);
            else if (z == 2) snprintf(mnem, sizeof(mnem), "%s HL,%s", (y & 1) ? "ADC" : "SBC", s_r16[y >> 1]);
            else if (z == 3) {
                uint16_t nn = rd16(pc); pc += 2;
                if (y & 1) snprintf(mnem, sizeof(mnem), "LD %s,($%04X)", s_r16[y >> 1], nn);
                else snprintf(mnem, sizeof(mnem), "LD ($%04X),%s", nn, s_r16[y >> 1]);
            }
            else if (z == 4) snprintf(mnem, sizeof(mnem), "NEG");
            else if (z == 5) snprintf(mnem, sizeof(mnem), (y == 1) ? "RETI" : "RETN");
            else if (z == 6) snprintf(mnem, sizeof(mnem), "IM %u", (y & 3) == 2 ? 1 : ((y & 3) == 3 ? 2 : 0));
            else if (z == 7) {
                static const char * const ed7[8] = {"LD I,A","LD R,A","LD A,I","LD A,R","RRD","RLD","NOP","NOP"};
                snprintf(mnem, sizeof(mnem), "%s", ed7[y]);
            }
        } else if (x == 2 && y >= 4 && z <= 3) {
            static const char * const blk[4][4] = {
                {"LDI","CPI","INI","OUTI"},
                {"LDD","CPD","IND","OUTD"},
                {"LDIR","CPIR","INIR","OTIR"},
                {"LDDR","CPDR","INDR","OTDR"}
            };
            snprintf(mnem, sizeof(mnem), "%s", blk[y - 4][z]);
        } else {
            snprintf(mnem, sizeof(mnem), "ED %02X", ed);
        }
    } else {
        uint8_t x = op >> 6, y = (op >> 3) & 7, z = op & 7;
        uint8_t p = y >> 1, q = y & 1;
        auto reg_hl = [&](uint8_t r, bool allow_disp) -> const char * {
            static char buf[16];
            if (idx_name && r == 6 && allow_disp) {
                int8_t d = (int8_t)rd8(pc++);
                snprintf(buf, sizeof(buf), "(%s%+d)", idx_name, d);
                return buf;
            }
            if (idx_name && r == 4 && !allow_disp) return (idx_name[1] == 'X') ? "IXH" : "IYH";
            if (idx_name && r == 5 && !allow_disp) return (idx_name[1] == 'X') ? "IXL" : "IYL";
            return s_r8[r];
        };
        const char *hl = idx_name ? idx_name : "HL";

        if (x == 0) {
            if (z == 0) {
                if (y == 0) snprintf(mnem, sizeof(mnem), "NOP");
                else if (y == 1) snprintf(mnem, sizeof(mnem), "EX AF,AF'");
                else if (y == 2) { int8_t d = (int8_t)rd8(pc++); snprintf(mnem, sizeof(mnem), "DJNZ $%04X", (uint16_t)(pc + d)); }
                else if (y == 3) { int8_t d = (int8_t)rd8(pc++); snprintf(mnem, sizeof(mnem), "JR $%04X", (uint16_t)(pc + d)); }
                else { int8_t d = (int8_t)rd8(pc++); snprintf(mnem, sizeof(mnem), "JR %s,$%04X", s_cc[y - 4], (uint16_t)(pc + d)); }
            } else if (z == 1) {
                const char *rr = (p == 2 && idx_name) ? idx_name : s_r16[p];
                if (q == 0) { uint16_t nn = rd16(pc); pc += 2; snprintf(mnem, sizeof(mnem), "LD %s,$%04X", rr, nn); }
                else snprintf(mnem, sizeof(mnem), "ADD %s,%s", hl, rr);
            } else if (z == 2) {
                if (p == 0) snprintf(mnem, sizeof(mnem), q ? "LD A,(BC)" : "LD (BC),A");
                else if (p == 1) snprintf(mnem, sizeof(mnem), q ? "LD A,(DE)" : "LD (DE),A");
                else if (p == 2) { uint16_t nn = rd16(pc); pc += 2; if (q) snprintf(mnem, sizeof(mnem), "LD %s,($%04X)", hl, nn); else snprintf(mnem, sizeof(mnem), "LD ($%04X),%s", nn, hl); }
                else { uint16_t nn = rd16(pc); pc += 2; snprintf(mnem, sizeof(mnem), q ? "LD A,($%04X)" : "LD ($%04X),A", nn); }
            } else if (z == 3) {
                const char *rr = (p == 2 && idx_name) ? idx_name : s_r16[p];
                snprintf(mnem, sizeof(mnem), "%s %s", q ? "DEC" : "INC", rr);
            } else if (z == 4) snprintf(mnem, sizeof(mnem), "INC %s", reg_hl(y, true));
            else if (z == 5) snprintf(mnem, sizeof(mnem), "DEC %s", reg_hl(y, true));
            else if (z == 6) {
                const char *dst = reg_hl(y, true);
                uint8_t n = rd8(pc++);
                snprintf(mnem, sizeof(mnem), "LD %s,$%02X", dst, n);
            } else {
                static const char * const z7[8] = {"RLCA","RRCA","RLA","RRA","DAA","CPL","SCF","CCF"};
                snprintf(mnem, sizeof(mnem), "%s", z7[y]);
            }
        } else if (x == 1) {
            if (y == 6 && z == 6) snprintf(mnem, sizeof(mnem), "HALT");
            else if (idx_name && (y == 6 || z == 6)) {
                int8_t d = (int8_t)rd8(pc++);
                if (y == 6) snprintf(mnem, sizeof(mnem), "LD (%s%+d),%s", idx_name, d, s_r8[z]);
                else snprintf(mnem, sizeof(mnem), "LD %s,(%s%+d)", s_r8[y], idx_name, d);
            } else {
                snprintf(mnem, sizeof(mnem), "LD %s,%s", reg_hl(y, false), reg_hl(z, false));
            }
        } else if (x == 2) {
            snprintf(mnem, sizeof(mnem), "%s%s", s_alu[y], reg_hl(z, true));
        } else {
            if (z == 0) snprintf(mnem, sizeof(mnem), "RET %s", s_cc[y]);
            else if (z == 1) {
                if (q == 0) snprintf(mnem, sizeof(mnem), "POP %s", (p == 2 && idx_name) ? idx_name : s_r16af[p]);
                else if (p == 0) snprintf(mnem, sizeof(mnem), "RET");
                else if (p == 1) snprintf(mnem, sizeof(mnem), "EXX");
                else if (p == 2) snprintf(mnem, sizeof(mnem), "JP (%s)", hl);
                else snprintf(mnem, sizeof(mnem), "LD SP,%s", hl);
            } else if (z == 2) { uint16_t nn = rd16(pc); pc += 2; snprintf(mnem, sizeof(mnem), "JP %s,$%04X", s_cc[y], nn); }
            else if (z == 3) {
                if (y == 0) { uint16_t nn = rd16(pc); pc += 2; snprintf(mnem, sizeof(mnem), "JP $%04X", nn); }
                else if (y == 2) { uint8_t n = rd8(pc++); snprintf(mnem, sizeof(mnem), "OUT ($%02X),A", n); }
                else if (y == 3) { uint8_t n = rd8(pc++); snprintf(mnem, sizeof(mnem), "IN A,($%02X)", n); }
                else if (y == 4) snprintf(mnem, sizeof(mnem), "EX (SP),%s", hl);
                else if (y == 5) snprintf(mnem, sizeof(mnem), "EX DE,HL");
                else if (y == 6) snprintf(mnem, sizeof(mnem), "DI");
                else if (y == 7) snprintf(mnem, sizeof(mnem), "EI");
            } else if (z == 4) { uint16_t nn = rd16(pc); pc += 2; snprintf(mnem, sizeof(mnem), "CALL %s,$%04X", s_cc[y], nn); }
            else if (z == 5) {
                if (q == 0) snprintf(mnem, sizeof(mnem), "PUSH %s", (p == 2 && idx_name) ? idx_name : s_r16af[p]);
                else if (p == 0) { uint16_t nn = rd16(pc); pc += 2; snprintf(mnem, sizeof(mnem), "CALL $%04X", nn); }
            } else if (z == 6) {
                uint8_t n = rd8(pc++);
                snprintf(mnem, sizeof(mnem), "%s$%02X", s_alu[y], n);
            } else {
                snprintf(mnem, sizeof(mnem), "RST $%02X", y * 8);
            }
        }
    }

done:
    uint8_t len = (uint8_t)(pc - addr);
    char hex[16] = "";
    for (uint8_t i = 0; i < len && i < 4; i++) {
        char b[4];
        snprintf(b, sizeof(b), "%02X", rd8((uint16_t)(addr + i)));
        strcat(hex, b);
    }
    snprintf(out, out_sz, "%04X %-8s %s", addr, hex, mnem);
    return len;
}

/* --------------------------------------------------------------------------
 * Compact Z80 Mini-Assembler (for interactive 'A <addr>')
 * -------------------------------------------------------------------------- */
static int parse_r8(const char *s)
{
    for (int i = 0; i < 8; i++) {
        if (strcasecmp(s, s_r8[i]) == 0) return i;
    }
    return -1;
}

static int parse_r16(const char *s, bool af_mode)
{
    const char * const *tbl = af_mode ? s_r16af : s_r16;
    for (int i = 0; i < 4; i++) {
        if (strcasecmp(s, tbl[i]) == 0) return i;
    }
    return -1;
}

static int parse_cc(const char *s)
{
    for (int i = 0; i < 8; i++) {
        if (strcasecmp(s, s_cc[i]) == 0) return i;
    }
    return -1;
}

static bool parse_num(const char *s, uint32_t *out)
{
    if (!s || !*s) return false;
    if (s[0] == '$') s++;
    else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    else if (s[0] == '#') { s++; if (s[0] == '$') s++; }
    char *end = nullptr;
    unsigned long v = strtoul(s, &end, 16);
    if (end == s) return false;
    *out = (uint32_t)v;
    return true;
}

static int asm_z80_line(uint16_t pc, const char *line, uint8_t *out, char *err, size_t err_sz)
{
    char buf[64];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    char *p = buf;
    while (*p == ' ') p++;
    char *sp = p;
    while (*sp && *sp != ' ' && *sp != '\t') sp++;
    char op[16];
    int oplen = (int)(sp - p);
    if (oplen <= 0 || oplen >= 16) { snprintf(err, err_sz, "Syntax"); return -1; }
    memcpy(op, p, oplen);
    op[oplen] = '\0';
    for (int i = 0; op[i]; i++) op[i] = (char)toupper((unsigned char)op[i]);

    while (*sp == ' ' || *sp == '\t') sp++;
    // Split operands at ','
    char *arg1 = sp;
    char *comma = strchr(arg1, ',');
    char *arg2 = nullptr;
    if (comma) {
        *comma = '\0';
        arg2 = comma + 1;
        while (*arg2 == ' ') arg2++;
    }
    auto trim = [](char *s) {
        if (!s) return;
        int l = (int)strlen(s);
        while (l > 0 && (s[l - 1] == ' ' || s[l - 1] == '\t')) s[--l] = '\0';
    };
    trim(arg1);
    trim(arg2);

    // 0-operand instructions
    struct { const char *m; uint8_t b0, b1, len; } z0[] = {
        {"NOP",  0x00, 0, 1}, {"HALT", 0x76, 0, 1}, {"DI",   0xF3, 0, 1}, {"EI",   0xFB, 0, 1},
        {"RET",  0xC9, 0, 1}, {"EXX",  0xD9, 0, 1}, {"DAA",  0x27, 0, 1}, {"CPL",  0x2F, 0, 1},
        {"SCF",  0x37, 0, 1}, {"CCF",  0x3F, 0, 1}, {"RLCA", 0x07, 0, 1}, {"RRCA", 0x0F, 0, 1},
        {"RLA",  0x17, 0, 1}, {"RRA",  0x1F, 0, 1}, {"NEG",  0xED, 0x44, 2}, {"RETI", 0xED, 0x4D, 2},
        {"RETN", 0xED, 0x45, 2}, {"LDI",  0xED, 0xA0, 2}, {"LDD",  0xED, 0xA8, 2}, {"LDIR", 0xED, 0xB0, 2},
        {"LDDR", 0xED, 0xB8, 2}, {"CPI",  0xED, 0xA1, 2}, {"CPIR", 0xED, 0xB1, 2},
    };
    for (auto &e : z0) {
        if (strcmp(op, e.m) == 0) {
            out[0] = e.b0;
            if (e.len == 2) out[1] = e.b1;
            return e.len;
        }
    }

    if (strcmp(op, "DB") == 0 && *arg1) {
        uint32_t v = 0;
        if (!parse_num(arg1, &v)) { snprintf(err, err_sz, "Bad byte"); return -1; }
        out[0] = (uint8_t)v;
        return 1;
    }
    if (strcmp(op, "IM") == 0 && *arg1) {
        int m = atoi(arg1);
        out[0] = 0xED;
        out[1] = (m == 0) ? 0x46 : (m == 1 ? 0x56 : 0x5E);
        return 2;
    }
    if (strcmp(op, "EX") == 0 && arg2) {
        if (strcasecmp(arg1, "DE") == 0 && strcasecmp(arg2, "HL") == 0) { out[0] = 0xEB; return 1; }
        if (strcasecmp(arg1, "AF") == 0 && strcasecmp(arg2, "AF'") == 0) { out[0] = 0x08; return 1; }
        if (strcasecmp(arg1, "(SP)") == 0 && strcasecmp(arg2, "HL") == 0) { out[0] = 0xE3; return 1; }
    }
    if (strcmp(op, "PUSH") == 0 || strcmp(op, "POP") == 0) {
        int r = parse_r16(arg1, true);
        if (r >= 0) {
            out[0] = (uint8_t)((strcmp(op, "PUSH") == 0 ? 0xC5 : 0xC1) | (r << 4));
            return 1;
        }
        if (strcasecmp(arg1, "IX") == 0 || strcasecmp(arg1, "IY") == 0) {
            out[0] = (arg1[1] == 'X' || arg1[1] == 'x') ? 0xDD : 0xFD;
            out[1] = (strcmp(op, "PUSH") == 0) ? 0xE5 : 0xE1;
            return 2;
        }
    }
    if (strcmp(op, "INC") == 0 || strcmp(op, "DEC") == 0) {
        bool is_inc = (strcmp(op, "INC") == 0);
        int r = parse_r8(arg1);
        if (r >= 0) { out[0] = (uint8_t)((is_inc ? 0x04 : 0x05) | (r << 3)); return 1; }
        int rr = parse_r16(arg1, false);
        if (rr >= 0) { out[0] = (uint8_t)((is_inc ? 0x03 : 0x0B) | (rr << 4)); return 1; }
    }
    if (strcmp(op, "LD") == 0 && arg2) {
        int r1 = parse_r8(arg1), r2 = parse_r8(arg2);
        if (r1 >= 0 && r2 >= 0 && !(r1 == 6 && r2 == 6)) {
            out[0] = (uint8_t)(0x40 | (r1 << 3) | r2);
            return 1;
        }
        uint32_t v = 0;
        if (r1 >= 0 && parse_num(arg2, &v)) {
            out[0] = (uint8_t)(0x06 | (r1 << 3));
            out[1] = (uint8_t)v;
            return 2;
        }
        int rr = parse_r16(arg1, false);
        if (rr >= 0 && parse_num(arg2, &v)) {
            out[0] = (uint8_t)(0x01 | (rr << 4));
            out[1] = (uint8_t)(v & 0xFF);
            out[2] = (uint8_t)((v >> 8) & 0xFF);
            return 3;
        }
        if ((strcasecmp(arg1, "IX") == 0 || strcasecmp(arg1, "IY") == 0) && parse_num(arg2, &v)) {
            out[0] = (arg1[1] == 'X' || arg1[1] == 'x') ? 0xDD : 0xFD;
            out[1] = 0x21; out[2] = (uint8_t)(v & 0xFF); out[3] = (uint8_t)(v >> 8);
            return 4;
        }
        if (strcasecmp(arg1, "A") == 0 && arg2[0] == '(') {
            if (strcasecmp(arg2, "(BC)") == 0) { out[0] = 0x0A; return 1; }
            if (strcasecmp(arg2, "(DE)") == 0) { out[0] = 0x1A; return 1; }
            char tmp[24]; strncpy(tmp, arg2 + 1, sizeof(tmp) - 1); tmp[sizeof(tmp) - 1] = '\0';
            char *cl = strchr(tmp, ')'); if (cl) *cl = '\0';
            if (parse_num(tmp, &v)) { out[0] = 0x3A; out[1] = (uint8_t)v; out[2] = (uint8_t)(v >> 8); return 3; }
        }
        if (strcasecmp(arg2, "A") == 0 && arg1[0] == '(') {
            if (strcasecmp(arg1, "(BC)") == 0) { out[0] = 0x02; return 1; }
            if (strcasecmp(arg1, "(DE)") == 0) { out[0] = 0x12; return 1; }
            char tmp[24]; strncpy(tmp, arg1 + 1, sizeof(tmp) - 1); tmp[sizeof(tmp) - 1] = '\0';
            char *cl = strchr(tmp, ')'); if (cl) *cl = '\0';
            if (parse_num(tmp, &v)) { out[0] = 0x32; out[1] = (uint8_t)v; out[2] = (uint8_t)(v >> 8); return 3; }
        }
    }
    // ALU: ADD/ADC/SUB/SBC/AND/XOR/OR/CP
    const char *alu_m[8] = {"ADD","ADC","SUB","SBC","AND","XOR","OR","CP"};
    for (int a = 0; a < 8; a++) {
        if (strcmp(op, alu_m[a]) == 0) {
            const char *rhs = (arg2 && strcasecmp(arg1, "A") == 0) ? arg2 : arg1;
            int r = parse_r8(rhs);
            if (r >= 0) { out[0] = (uint8_t)(0x80 | (a << 3) | r); return 1; }
            uint32_t v = 0;
            if (parse_num(rhs, &v)) { out[0] = (uint8_t)(0xC6 | (a << 3)); out[1] = (uint8_t)v; return 2; }
        }
    }
    if (strcmp(op, "JP") == 0) {
        if (strcasecmp(arg1, "(HL)") == 0) { out[0] = 0xE9; return 1; }
        uint32_t v = 0;
        if (!arg2 && parse_num(arg1, &v)) { out[0] = 0xC3; out[1] = (uint8_t)v; out[2] = (uint8_t)(v >> 8); return 3; }
        int cc = parse_cc(arg1);
        if (cc >= 0 && arg2 && parse_num(arg2, &v)) {
            out[0] = (uint8_t)(0xC2 | (cc << 3)); out[1] = (uint8_t)v; out[2] = (uint8_t)(v >> 8); return 3;
        }
    }
    if (strcmp(op, "JR") == 0 || strcmp(op, "DJNZ") == 0) {
        uint32_t v = 0;
        const char *tgt = arg2 ? arg2 : arg1;
        if (parse_num(tgt, &v)) {
            int32_t rel = (int32_t)(uint16_t)v - (int32_t)(uint16_t)(pc + 2);
            if (rel < -128 || rel > 127) { snprintf(err, err_sz, "Jump range"); return -1; }
            if (strcmp(op, "DJNZ") == 0) { out[0] = 0x10; out[1] = (uint8_t)(int8_t)rel; return 2; }
            if (!arg2) { out[0] = 0x18; out[1] = (uint8_t)(int8_t)rel; return 2; }
            int cc = parse_cc(arg1);
            if (cc >= 0 && cc < 4) { out[0] = (uint8_t)(0x20 | (cc << 3)); out[1] = (uint8_t)(int8_t)rel; return 2; }
        }
    }
    if (strcmp(op, "CALL") == 0) {
        uint32_t v = 0;
        if (!arg2 && parse_num(arg1, &v)) { out[0] = 0xCD; out[1] = (uint8_t)v; out[2] = (uint8_t)(v >> 8); return 3; }
        int cc = parse_cc(arg1);
        if (cc >= 0 && arg2 && parse_num(arg2, &v)) {
            out[0] = (uint8_t)(0xC4 | (cc << 3)); out[1] = (uint8_t)v; out[2] = (uint8_t)(v >> 8); return 3;
        }
    }
    if (strcmp(op, "RET") == 0 && *arg1) {
        int cc = parse_cc(arg1);
        if (cc >= 0) { out[0] = (uint8_t)(0xC0 | (cc << 3)); return 1; }
    }
    if (strcmp(op, "OUT") == 0 && arg2 && strcasecmp(arg2, "A") == 0 && arg1[0] == '(') {
        uint32_t v = 0;
        char tmp[16]; strncpy(tmp, arg1 + 1, sizeof(tmp) - 1); tmp[sizeof(tmp) - 1] = '\0';
        char *cl = strchr(tmp, ')'); if (cl) *cl = '\0';
        if (parse_num(tmp, &v)) { out[0] = 0xD3; out[1] = (uint8_t)v; return 2; }
    }
    if (strcmp(op, "IN") == 0 && strcasecmp(arg1, "A") == 0 && arg2 && arg2[0] == '(') {
        uint32_t v = 0;
        char tmp[16]; strncpy(tmp, arg2 + 1, sizeof(tmp) - 1); tmp[sizeof(tmp) - 1] = '\0';
        char *cl = strchr(tmp, ')'); if (cl) *cl = '\0';
        if (parse_num(tmp, &v)) { out[0] = 0xDB; out[1] = (uint8_t)v; return 2; }
    }
    if (strcmp(op, "RST") == 0) {
        uint32_t v = 0;
        if (parse_num(arg1, &v) && (v & ~0x38u) == 0) { out[0] = (uint8_t)(0xC7 | v); return 1; }
    }

    snprintf(err, err_sz, "Unsupported");
    return -1;
}

/* --------------------------------------------------------------------------
 * Screen Console Helpers
 * -------------------------------------------------------------------------- */
static void mon_cls(void)
{
    for (int y = 0; y < MON_LINES; y++) {
        memset(s_screenText[y], ' ', MON_COLS);
        s_screenText[y][MON_COLS] = '\0';
    }
    s_curLine = 0;
}

static void mon_newline(void)
{
    s_curLine++;
    if (s_curLine >= MON_LINES) {
        for (int y = 1; y < MON_LINES; y++) {
            memcpy(s_screenText[y - 1], s_screenText[y], MON_COLS + 1);
        }
        memset(s_screenText[MON_LINES - 1], ' ', MON_COLS);
        s_screenText[MON_LINES - 1][MON_COLS] = '\0';
        s_curLine = MON_LINES - 1;
    }
    s_screenText[s_curLine][0] = '\0';
}

static void mon_print(const char *str)
{
    while (*str) {
        if (*str == '\n') {
            mon_newline();
        } else if (*str >= 32 && *str < 127) {
            int len = (int)strlen(s_screenText[s_curLine]);
            if (len >= MON_COLS) {
                mon_newline();
                len = 0;
            }
            s_screenText[s_curLine][len] = *str;
            s_screenText[s_curLine][len + 1] = '\0';
        }
        str++;
    }
}

static void mon_printf(const char *fmt, ...)
{
    char buf[160];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    mon_print(buf);
}

static void mon_prompt(void)
{
    if (s_asmAddr >= 0) {
        mon_printf(".%04X ", (unsigned)s_asmAddr);
    } else {
        mon_printf("(%04X)> ", z80.PC.w.l);
    }
}

static int tokenize(char *line, char *argv[], int max_args)
{
    int argc = 0;
    char *p = line;
    while (*p && argc < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        argv[argc++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = '\0';
    }
    return argc;
}

static void print_regs(void)
{
    uint8_t f = z80.AF.b.l;
    char fl[9];
    const char *fn = "SZ-H-PNC";
    for (int i = 0; i < 8; i++) fl[i] = (f & (0x80 >> i)) ? fn[i] : '.';
    fl[8] = '\0';
    mon_printf("PC:%04X SP:%04X AF:%04X BC:%04X DE:%04X\n",
               z80.PC.w.l, z80.SP.w.l, z80.AF.w.l, z80.BC.w.l, z80.DE.w.l);
    mon_printf("HL:%04X IX:%04X IY:%04X %s IM%u IFF%u\n",
               z80.HL.w.l, z80.IX.w.l, z80.IY.w.l, fl, z80.IM, z80.IFF1 ? 1 : 0);
}

/* --------------------------------------------------------------------------
 * Breakpoints
 * -------------------------------------------------------------------------- */
static void update_bp_flag(void)
{
    bool any = false;
    for (int i = 0; i < MAX_BP; i++) {
        if (s_bps[i].active) { any = true; break; }
    }
    g_cpc_bp_active = any;
}

bool cpc_bp_check_pc(uint16_t pc)
{
    for (int i = 0; i < MAX_BP; i++) {
        if (s_bps[i].active && s_bps[i].addr == pc) {
            s_bps[i].hits++;
            return true;
        }
    }
    return false;
}

void cpc_monitor_break_hit(uint16_t pc)
{
    s_monActive = true;
    s_monDirty = true;
    s_asmAddr = -1;
    s_lineIdx = 0;
    mon_printf("\nBREAK at $%04X\n", pc);
    print_regs();
    char dis[48];
    disasm_z80(pc, dis, sizeof(dis));
    mon_printf("%s\n", dis);
    mon_prompt();
}

/* --------------------------------------------------------------------------
 * Command Execution
 * -------------------------------------------------------------------------- */
static void exec_command(char *line)
{
    if (s_asmAddr >= 0) {
        char *t = line;
        while (*t == ' ') t++;
        if (*t == '\0') {
            s_asmAddr = -1;
            mon_prompt();
            return;
        }
        uint8_t bytes[4];
        char err[32];
        int len = asm_z80_line((uint16_t)s_asmAddr, t, bytes, err, sizeof(err));
        if (len < 0) {
            mon_printf("ERR: %s\n", err);
        } else {
            for (int i = 0; i < len; i++) {
                cpc_mon_poke(s_bank, (uint16_t)(s_asmAddr + i), bytes[i]);
            }
            char dis[48];
            disasm_z80((uint16_t)s_asmAddr, dis, sizeof(dis));
            mon_printf("%s\n", dis);
            s_asmAddr = (s_asmAddr + len) & 0xFFFF;
        }
        mon_prompt();
        return;
    }

    char *argv[16];
    int argc = tokenize(line, argv, 16);
    if (argc == 0) {
        mon_prompt();
        return;
    }

    char cmd[16];
    strncpy(cmd, argv[0], sizeof(cmd) - 1);
    cmd[sizeof(cmd) - 1] = '\0';
    for (char *p = cmd; *p; p++) *p = (char)toupper((unsigned char)*p);

    if (strcmp(cmd, "X") == 0 || strcmp(cmd, "Q") == 0) {
        cpc_monitor_close();
        return;
    } else if (strcmp(cmd, "?") == 0 || strcmp(cmd, "HELP") == 0 ||
               strcmp(cmd, "H1") == 0 || strcmp(cmd, "H2") == 0 || strcmp(cmd, "H3") == 0) {
        int page = 1;
        if (strcmp(cmd, "H2") == 0) page = 2;
        else if (strcmp(cmd, "H3") == 0) page = 3;
        else if (argc >= 2) page = atoi(argv[1]);
        if (page < 1 || page > 3) page = 1;

        mon_printf("--- AIDE MONITEUR Z80 (Page %d/3) ---\n", page);
        if (page == 1) {
            mon_printf("R [reg=val]  : Voir/modif registres\n");
            mon_printf("  Ex: R PC=8000 AF=4100 HL=C000\n");
            mon_printf("M [deb [fin]]: Dump hexa + ASCII\n");
            mon_printf("  Ex: M C000  ou  M 0000 003F\n");
            mon_printf("D [addr]     : Desassembler Z80\n");
            mon_printf("  Ex: D 0000  (D seul = suite)\n");
            mon_printf("A <addr>     : Mini-Assembleur Z80\n");
            mon_printf("  Ex: A 8000  puis  LD A,#41 / RET\n");
            mon_printf("Tapez '? 2' pour la page 2/3.\n");
        } else if (page == 2) {
            mon_printf("> <a> <b..>  : Ecrire octets (ou W)\n");
            mon_printf("  Ex: > C000 FF 00 FF\n");
            mon_printf("F <a> <e> <v>: Remplir zone memoire\n");
            mon_printf("  Ex: F C000 FFFF 00\n");
            mon_printf("T <a> <e> <d>: Copier zone memoire\n");
            mon_printf("C <a> <e> <d>: Comparer deux zones\n");
            mon_printf("H <a> <e> <b..>: Chercher octets\n");
            mon_printf("BANK [cpu|ram|rom]: Changer banque\n");
            mon_printf("Tapez '? 3' pour la page 3/3.\n");
        } else {
            mon_printf("Z / STEP     : Pas a pas (1 instr)\n");
            mon_printf("G [addr]     : Continuer (ou saut)\n");
            mon_printf("BREAK <addr> : Point d'arret PC\n");
            mon_printf("BK / DEL [n] : Lister / Suppr BP\n");
            mon_printf("IO           : CRTC/GA/PPI/PSG/FDC\n");
            mon_printf("RESET        : Reset Amstrad CPC\n");
            mon_printf("X / Q / F9   : Quitter le moniteur\n");
        }
    } else if (strcmp(cmd, "R") == 0) {
        for (int i = 1; i < argc; i++) {
            char *eq = strchr(argv[i], '=');
            if (!eq) continue;
            *eq = '\0';
            uint32_t v = 0;
            if (!parse_num(eq + 1, &v)) continue;
            for (char *p = argv[i]; *p; p++) *p = (char)toupper((unsigned char)*p);
            if (strcmp(argv[i], "PC") == 0) z80.PC.w.l = (uint16_t)v;
            else if (strcmp(argv[i], "SP") == 0) z80.SP.w.l = (uint16_t)v;
            else if (strcmp(argv[i], "AF") == 0) z80.AF.w.l = (uint16_t)v;
            else if (strcmp(argv[i], "BC") == 0) z80.BC.w.l = (uint16_t)v;
            else if (strcmp(argv[i], "DE") == 0) z80.DE.w.l = (uint16_t)v;
            else if (strcmp(argv[i], "HL") == 0) z80.HL.w.l = (uint16_t)v;
            else if (strcmp(argv[i], "IX") == 0) z80.IX.w.l = (uint16_t)v;
            else if (strcmp(argv[i], "IY") == 0) z80.IY.w.l = (uint16_t)v;
            else if (strcmp(argv[i], "A") == 0)  z80.AF.b.h = (uint8_t)v;
        }
        print_regs();
    } else if (strcmp(cmd, "M") == 0) {
        uint32_t s = s_lastAddr, e = 0;
        if (argc >= 2) parse_num(argv[1], &s);
        if (argc >= 3) parse_num(argv[2], &e);
        else e = s + 63;
        s &= 0xFFFF; e &= 0xFFFF;
        int rows = 0;
        uint32_t a = s;
        while (rows < 16) {
            mon_printf("%04X:", (unsigned)a);
            for (int b = 0; b < 8; b++) {
                mon_printf(" %02X", cpc_mon_peek(s_bank, (uint16_t)(a + b)));
            }
            mon_printf(" ");
            for (int b = 0; b < 8; b++) {
                uint8_t ch = cpc_mon_peek(s_bank, (uint16_t)(a + b));
                mon_printf("%c", (ch >= 32 && ch < 127) ? ch : '.');
            }
            mon_printf("\n");
            a = (a + 8) & 0xFFFF;
            rows++;
            if (((e - s) & 0xFFFF) < (uint32_t)(rows * 8)) break;
        }
        s_lastAddr = (uint16_t)a;
    } else if (strcmp(cmd, "D") == 0) {
        uint32_t s = s_lastAddr;
        if (argc >= 2) parse_num(argv[1], &s);
        uint16_t a = (uint16_t)s;
        for (int i = 0; i < 14; i++) {
            char dis[48];
            uint8_t len = disasm_z80(a, dis, sizeof(dis));
            mon_printf("%s\n", dis);
            a = (uint16_t)(a + len);
        }
        s_lastAddr = a;
    } else if (strcmp(cmd, "A") == 0) {
        uint32_t a = 0;
        if (argc < 2 || !parse_num(argv[1], &a)) {
            mon_printf("Usage: A <addr> [instr]\n");
        } else {
            s_asmAddr = (int32_t)(a & 0xFFFF);
            if (argc > 2) {
                char instr[64] = "";
                for (int i = 2; i < argc; i++) {
                    if (i > 2) strcat(instr, " ");
                    strncat(instr, argv[i], sizeof(instr) - strlen(instr) - 1);
                }
                exec_command(instr);
                return;
            }
        }
    } else if (strcmp(cmd, ">") == 0 || strcmp(cmd, "W") == 0) {
        uint32_t a = 0;
        if (argc < 3 || !parse_num(argv[1], &a)) {
            mon_printf("Usage: > <addr> <b1> [b2...]\n");
        } else {
            for (int i = 2; i < argc; i++) {
                uint32_t v = 0;
                if (parse_num(argv[i], &v)) {
                    cpc_mon_poke(s_bank, (uint16_t)(a + (i - 2)), (uint8_t)v);
                }
            }
            mon_printf("OK %d byte(s) at $%04X\n", argc - 2, (unsigned)(a & 0xFFFF));
        }
    } else if (strcmp(cmd, "F") == 0) {
        uint32_t s = 0, e = 0, v = 0;
        if (argc < 4 || !parse_num(argv[1], &s) || !parse_num(argv[2], &e) || !parse_num(argv[3], &v)) {
            mon_printf("Usage: F <start> <end> <val>\n");
        } else {
            s &= 0xFFFF; e &= 0xFFFF;
            for (uint32_t a = s; ; a = (a + 1) & 0xFFFF) {
                cpc_mon_poke(s_bank, (uint16_t)a, (uint8_t)v);
                if (a == e) break;
            }
            mon_printf("Filled $%04X-$%04X with $%02X\n", (unsigned)s, (unsigned)e, (unsigned)(v & 0xFF));
        }
    } else if (strcmp(cmd, "T") == 0) {
        uint32_t s = 0, e = 0, d = 0;
        if (argc < 4 || !parse_num(argv[1], &s) || !parse_num(argv[2], &e) || !parse_num(argv[3], &d)) {
            mon_printf("Usage: T <start> <end> <dest>\n");
        } else {
            uint32_t len = ((e - s) & 0xFFFF) + 1;
            for (uint32_t i = 0; i < len; i++) {
                cpc_mon_poke(s_bank, (uint16_t)(d + i), cpc_mon_peek(s_bank, (uint16_t)(s + i)));
            }
            mon_printf("Copied %lu bytes\n", (unsigned long)len);
        }
    } else if (strcmp(cmd, "C") == 0) {
        uint32_t s = 0, e = 0, d = 0;
        if (argc < 4 || !parse_num(argv[1], &s) || !parse_num(argv[2], &e) || !parse_num(argv[3], &d)) {
            mon_printf("Usage: C <start> <end> <dest>\n");
        } else {
            int diffs = 0;
            uint32_t len = ((e - s) & 0xFFFF) + 1;
            for (uint32_t i = 0; i < len && diffs < 16; i++) {
                uint8_t b1 = cpc_mon_peek(s_bank, (uint16_t)(s + i));
                uint8_t b2 = cpc_mon_peek(s_bank, (uint16_t)(d + i));
                if (b1 != b2) {
                    mon_printf("%04X:%02X!=%02X ", (unsigned)((s + i) & 0xFFFF), b1, b2);
                    diffs++;
                }
            }
            mon_printf(diffs ? "\n" : "No differences\n");
        }
    } else if (strcmp(cmd, "H") == 0) {
        uint32_t s = 0, e = 0;
        if (argc < 4 || !parse_num(argv[1], &s) || !parse_num(argv[2], &e)) {
            mon_printf("Usage: H <start> <end> <b1>...\n");
        } else {
            uint8_t pat[12];
            int plen = argc - 3;
            if (plen > 12) plen = 12;
            for (int i = 0; i < plen; i++) {
                uint32_t v = 0;
                parse_num(argv[3 + i], &v);
                pat[i] = (uint8_t)v;
            }
            int found = 0;
            for (uint32_t a = (s & 0xFFFF); ; a = (a + 1) & 0xFFFF) {
                bool ok = true;
                for (int i = 0; i < plen; i++) {
                    if (cpc_mon_peek(s_bank, (uint16_t)(a + i)) != pat[i]) { ok = false; break; }
                }
                if (ok) {
                    mon_printf("$%04X ", (unsigned)a);
                    if (++found >= 24) break;
                }
                if (a == (e & 0xFFFF)) break;
            }
            mon_printf(found ? "\n" : "Not found\n");
        }
    } else if (strcmp(cmd, "Z") == 0 || strcmp(cmd, "STEP") == 0) {
        // Step one Z80 instruction via breakpoint on next PC? No, cpc_mon_step_one runs z80_execute;
        // for true single-step, let's advance PC display:
        cpc_mon_step_one();
        print_regs();
        char dis[48];
        disasm_z80(z80.PC.w.l, dis, sizeof(dis));
        mon_printf("%s\n", dis);
        s_lastAddr = z80.PC.w.l;
    } else if (strcmp(cmd, "G") == 0) {
        if (argc >= 2) {
            uint32_t pc = 0;
            if (parse_num(argv[1], &pc)) z80.PC.w.l = (uint16_t)pc;
        }
        cpc_monitor_close();
        return;
    } else if (strcmp(cmd, "BREAK") == 0 || strcmp(cmd, "BK") == 0) {
        if (argc < 2) {
            int cnt = 0;
            for (int i = 0; i < MAX_BP; i++) {
                if (s_bps[i].active) {
                    mon_printf("%d: $%04X (hits:%lu)\n", i, s_bps[i].addr, (unsigned long)s_bps[i].hits);
                    cnt++;
                }
            }
            if (!cnt) mon_printf("No breakpoints\n");
        } else {
            uint32_t addr = 0;
            if (!parse_num(argv[1], &addr)) {
                mon_printf("Bad address\n");
            } else {
                int slot = -1;
                for (int i = 0; i < MAX_BP; i++) {
                    if (!s_bps[i].active) { slot = i; break; }
                }
                if (slot < 0) mon_printf("Max 8 breakpoints\n");
                else {
                    s_bps[slot].active = true;
                    s_bps[slot].addr = (uint16_t)addr;
                    s_bps[slot].hits = 0;
                    update_bp_flag();
                    mon_printf("BP %d set at $%04X\n", slot, (unsigned)(addr & 0xFFFF));
                }
            }
        }
    } else if (strcmp(cmd, "DEL") == 0) {
        if (argc < 2) {
            memset(s_bps, 0, sizeof(s_bps));
            update_bp_flag();
            mon_printf("All breakpoints deleted\n");
        } else {
            int id = atoi(argv[1]);
            if (id >= 0 && id < MAX_BP) {
                s_bps[id].active = false;
                update_bp_flag();
                mon_printf("BP %d deleted\n", id);
            }
        }
    } else if (strcmp(cmd, "BANK") == 0) {
        if (argc >= 2) {
            for (char *p = argv[1]; *p; p++) *p = (char)tolower((unsigned char)*p);
            if (strcmp(argv[1], "cpu") == 0) s_bank = 0;
            else if (strcmp(argv[1], "ram") == 0) s_bank = 1;
            else if (strcmp(argv[1], "rom") == 0) s_bank = 2;
            else mon_printf("Banks: cpu, ram, rom\n");
        }
        mon_printf("Bank: %s\n", s_bankNames[s_bank]);
    } else if (strcmp(cmd, "IO") == 0) {
        mon_printf("GA: PEN=%02X CFG=%02X ROM=%u MODE=%u\n",
                   GateArray.pen, GateArray.ROM_config, GateArray.upper_ROM, GateArray.scr_mode);
        mon_printf("CRTC: R1=%02X R6=%02X R12/13=%02X%02X\n",
                   CRTC.registers[1], CRTC.registers[6], CRTC.registers[12], CRTC.registers[13]);
        mon_printf("PPI: A=%02X B=%02X C=%02X CTRL=%02X\n",
                   PPI.portA, PPI.portB, PPI.portC, PPI.control);
        mon_printf("PSG: REG=%02X MIX=%02X VOL=%02X/%02X/%02X\n",
                   PSG.reg_select, PSG.RegisterAY.Mixer,
                   PSG.RegisterAY.AmplitudeA, PSG.RegisterAY.AmplitudeB, PSG.RegisterAY.AmplitudeC);
        mon_printf("FDC: MOTOR=%u TRK=%u\n", FDC.motor, driveA_p ? driveA_p->current_track : 0);
    } else if (strcmp(cmd, "SNS") == 0) {
        const char *p = (argc >= 2) ? argv[1] : "/cpc/QUICK.SNA";
        if (cpc_sna_save(p) == 0) mon_printf("Saved SNA: %s\n", p);
        else mon_printf("Error saving SNA: %s\n", p);
    } else if (strcmp(cmd, "SNL") == 0) {
        const char *p = (argc >= 2) ? argv[1] : "/cpc/QUICK.SNA";
        if (cpc_sna_load(p) == 0) {
            mon_printf("Loaded SNA: %s\n", p);
            print_regs();
        } else {
            mon_printf("Error loading SNA: %s\n", p);
        }
    } else if (strcmp(cmd, "RESET") == 0) {
        cpc_engine_reset();
        mon_printf("CPC Reset\n");
    } else {
        mon_printf("Unknown: %s (type ? for help)\n", cmd);
    }

    mon_prompt();
}

void cpc_monitor_init(void)
{
    mon_cls();
    s_monActive = false;
    s_monDirty = false;
    s_lineIdx = 0;
    s_asmAddr = -1;
    memset(s_bps, 0, sizeof(s_bps));
    g_cpc_bp_active = false;
}

void cpc_monitor_open(void)
{
    s_monActive = true;
    s_monDirty = true;
    s_asmAddr = -1;
    s_lineIdx = 0;
    mon_cls();
    mon_printf("=== CPC Z80 MONITOR (PICO56) ===\n");
    print_regs();
    s_lastAddr = z80.PC.w.l;
    mon_printf("Tapez '?' pour aide, 'X' pour sortir.\n");
    mon_prompt();
}

void cpc_monitor_close(void)
{
    s_monActive = false;
    s_monDirty = false;
    s_asmAddr = -1;
}

bool cpc_monitor_is_open(void)
{
    return s_monActive;
}

extern const uint8_t font_6x8[][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x20,0x20,0x20,0x20,0x20,0x00,0x20,0x00},
    {0x50,0x50,0x50,0x00,0x00,0x00,0x00,0x00}, {0x50,0x50,0xF8,0x50,0xF8,0x50,0x50,0x00},
    {0x20,0x78,0xA0,0x70,0x28,0xF0,0x20,0x00}, {0xC0,0xC8,0x10,0x20,0x40,0x98,0x18,0x00},
    {0x40,0xA0,0xA0,0x40,0xA8,0x90,0x68,0x00}, {0x20,0x20,0x40,0x00,0x00,0x00,0x00,0x00},
    {0x10,0x20,0x40,0x40,0x40,0x20,0x10,0x00}, {0x40,0x20,0x10,0x10,0x10,0x20,0x40,0x00},
    {0x00,0x20,0xA8,0x70,0xA8,0x20,0x00,0x00}, {0x00,0x20,0x20,0xF8,0x20,0x20,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x20,0x20,0x40}, {0x00,0x00,0x00,0xF8,0x00,0x00,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x00,0x20,0x00}, {0x00,0x08,0x10,0x20,0x40,0x80,0x00,0x00},
    {0x70,0x88,0x98,0xA8,0xC8,0x88,0x70,0x00}, {0x20,0x60,0x20,0x20,0x20,0x20,0x70,0x00},
    {0x70,0x88,0x08,0x30,0x40,0x80,0xF8,0x00}, {0x70,0x88,0x08,0x30,0x08,0x88,0x70,0x00},
    {0x10,0x30,0x50,0x90,0xF8,0x10,0x10,0x00}, {0xF8,0x80,0xF0,0x08,0x08,0x88,0x70,0x00},
    {0x30,0x40,0x80,0xF0,0x88,0x88,0x70,0x00}, {0xF8,0x08,0x10,0x20,0x40,0x40,0x40,0x00},
    {0x70,0x88,0x88,0x70,0x88,0x88,0x70,0x00}, {0x70,0x88,0x88,0x78,0x08,0x10,0x60,0x00},
    {0x00,0x00,0x20,0x00,0x00,0x20,0x00,0x00}, {0x00,0x00,0x20,0x00,0x00,0x20,0x20,0x40},
    {0x08,0x10,0x20,0x40,0x20,0x10,0x08,0x00}, {0x00,0x00,0xF8,0x00,0xF8,0x00,0x00,0x00},
    {0x40,0x20,0x10,0x08,0x10,0x20,0x40,0x00}, {0x70,0x88,0x10,0x20,0x20,0x00,0x20,0x00},
    {0x70,0x88,0xB8,0xA8,0xB8,0x80,0x70,0x00}, {0x70,0x88,0x88,0xF8,0x88,0x88,0x88,0x00},
    {0xF0,0x88,0x88,0xF0,0x88,0x88,0xF0,0x00}, {0x70,0x88,0x80,0x80,0x80,0x88,0x70,0x00},
    {0xE0,0x90,0x88,0x88,0x88,0x90,0xE0,0x00}, {0xF8,0x80,0x80,0xF0,0x80,0x80,0xF8,0x00},
    {0xF8,0x80,0x80,0xF0,0x80,0x80,0x80,0x00}, {0x70,0x88,0x80,0xB8,0x88,0x88,0x70,0x00},
    {0x88,0x88,0x88,0xF8,0x88,0x88,0x88,0x00}, {0x70,0x20,0x20,0x20,0x20,0x20,0x70,0x00},
    {0x38,0x10,0x10,0x10,0x90,0x90,0x60,0x00}, {0x88,0x90,0xA0,0xC0,0xA0,0x90,0x88,0x00},
    {0x80,0x80,0x80,0x80,0x80,0x80,0xF8,0x00}, {0x88,0xD8,0xA8,0xA8,0x88,0x88,0x88,0x00},
    {0x88,0xC8,0xA8,0x98,0x88,0x88,0x88,0x00}, {0x70,0x88,0x88,0x88,0x88,0x88,0x70,0x00},
    {0xF0,0x88,0x88,0xF0,0x80,0x80,0x80,0x00}, {0x70,0x88,0x88,0x88,0xA8,0x90,0x68,0x00},
    {0xF0,0x88,0x88,0xF0,0xA0,0x90,0x88,0x00}, {0x70,0x88,0x80,0x70,0x08,0x88,0x70,0x00},
    {0xF8,0x20,0x20,0x20,0x20,0x20,0x20,0x00}, {0x88,0x88,0x88,0x88,0x88,0x88,0x70,0x00},
    {0x88,0x88,0x88,0x88,0x50,0x50,0x20,0x00}, {0x88,0x88,0x88,0xA8,0xA8,0xD8,0x88,0x00},
    {0x88,0x88,0x50,0x20,0x50,0x88,0x88,0x00}, {0x88,0x88,0x50,0x20,0x20,0x20,0x20,0x00},
    {0xF8,0x08,0x10,0x20,0x40,0x80,0xF8,0x00}, {0x70,0x40,0x40,0x40,0x40,0x40,0x70,0x00},
    {0x00,0x80,0x40,0x20,0x10,0x08,0x00,0x00}, {0x70,0x10,0x10,0x10,0x10,0x10,0x70,0x00},
    {0x20,0x50,0x88,0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xF8},
    {0x40,0x20,0x10,0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x70,0x08,0x78,0x88,0x78,0x00},
    {0x80,0x80,0xB0,0xC8,0x88,0xC8,0xB0,0x00}, {0x00,0x00,0x70,0x80,0x80,0x88,0x70,0x00},
    {0x08,0x08,0x68,0x98,0x88,0x98,0x68,0x00}, {0x00,0x00,0x70,0x88,0xF8,0x80,0x70,0x00},
    {0x30,0x48,0x40,0xE0,0x40,0x40,0x40,0x00}, {0x00,0x00,0x68,0x98,0x98,0x68,0x08,0x70},
    {0x80,0x80,0xB0,0xC8,0x88,0x88,0x88,0x00}, {0x20,0x00,0x60,0x20,0x20,0x20,0x70,0x00},
    {0x10,0x00,0x30,0x10,0x10,0x90,0x60,0x00}, {0x80,0x80,0x90,0xA0,0xC0,0xA0,0x90,0x00},
    {0x60,0x20,0x20,0x20,0x20,0x20,0x70,0x00}, {0x00,0x00,0xD0,0xA8,0xA8,0xA8,0xA8,0x00},
    {0x00,0x00,0xB0,0xC8,0x88,0x88,0x88,0x00}, {0x00,0x00,0x70,0x88,0x88,0x88,0x70,0x00},
    {0x00,0x00,0xB0,0xC8,0xC8,0xB0,0x80,0x80}, {0x00,0x00,0x68,0x98,0x98,0x68,0x08,0x08},
    {0x00,0x00,0xB0,0xC8,0x80,0x80,0x80,0x00}, {0x00,0x00,0x78,0x80,0x70,0x08,0xF0,0x00},
    {0x40,0x40,0xE0,0x40,0x40,0x48,0x30,0x00}, {0x00,0x00,0x88,0x88,0x88,0x98,0x68,0x00},
    {0x00,0x00,0x88,0x88,0x88,0x50,0x20,0x00}, {0x00,0x00,0x88,0xA8,0xA8,0xA8,0x50,0x00},
    {0x00,0x00,0x88,0x50,0x20,0x50,0x88,0x00}, {0x00,0x00,0x88,0x88,0x98,0x68,0x08,0x70},
    {0x00,0x00,0xF8,0x10,0x20,0x40,0xF8,0x00}, {0x10,0x20,0x20,0x40,0x20,0x20,0x10,0x00},
    {0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x00}, {0x40,0x20,0x20,0x10,0x20,0x20,0x40,0x00},
    {0x00,0x00,0x40,0xA8,0x10,0x00,0x00,0x00},
};

void cpc_monitor_render(void)
{
    if (!s_monActive || !s_monDirty) return;
    s_monDirty = false;

    uint8_t *fb = g_pixels;
    for (int y = 0; y < CPC_FB_HEIGHT; y++) {
        memset(fb + y * CPC_FB_WIDTH, 254, CPC_FB_WIDTH);
    }

    for (int y = 0; y < MON_LINES; y++) {
        int py = y * 10 + 2;
        for (int x = 0; x < MON_COLS; x++) {
            char ch = s_screenText[y][x];
            if (ch <= 32 || ch > 126) continue;
            const uint8_t *glyph = font_6x8[(unsigned char)ch - 32];
            int px = x * 8 + 4;
            for (int r = 0; r < 8; r++) {
                uint8_t bits = glyph[r];
                uint8_t *dst = fb + (py + r) * CPC_FB_WIDTH + px;
                for (int c = 0; c < 6; c++) {
                    if (bits & (0x80 >> c)) {
                        dst[c] = 255; // White
                    }
                }
            }
        }
    }
}

void cpc_monitor_key(uint8_t ascii)
{
    if (!s_monActive) return;
    if (ascii == 0x1B) {
        if (s_asmAddr >= 0) {
            s_asmAddr = -1;
            mon_printf("\n");
            mon_prompt();
        } else {
            cpc_monitor_close();
        }
    } else if (ascii == '\r' || ascii == '\n') {
        s_lineBuf[s_lineIdx] = '\0';
        mon_printf("\n");
        exec_command(s_lineBuf);
        s_lineIdx = 0;
    } else if (ascii == 0x08 || ascii == 0x7F) {
        if (s_lineIdx > 0) {
            s_lineIdx--;
            int len = (int)strlen(s_screenText[s_curLine]);
            if (len > 0) s_screenText[s_curLine][len - 1] = '\0';
        }
    } else if (s_lineIdx < (int)sizeof(s_lineBuf) - 1 && ascii >= 32 && ascii < 127) {
        s_lineBuf[s_lineIdx++] = (char)ascii;
        char temp[2] = { (char)ascii, '\0' };
        mon_print(temp);
    }
    s_monDirty = true;
}
