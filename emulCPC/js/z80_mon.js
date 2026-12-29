// Z80 Disassembler, Woz-style Mini-Assembler & Monitor Console for CPC_EMUL_WEB

const R8 = ['B', 'C', 'D', 'E', 'H', 'L', '(HL)', 'A'];
const RP = ['BC', 'DE', 'HL', 'SP'];
const RP2 = ['BC', 'DE', 'HL', 'AF'];
const CC = ['NZ', 'Z', 'NC', 'C', 'PO', 'PE', 'P', 'M'];
const ALU = ['ADD A,', 'ADC A,', 'SUB ', 'SBC A,', 'AND ', 'XOR ', 'OR ', 'CP '];
const ROT = ['RLC', 'RRC', 'RL', 'RR', 'SLA', 'SRA', 'SLL', 'SRL'];

export const hex2 = (v) => (v & 0xFF).toString(16).toUpperCase().padStart(2, '0');
export const hex4 = (v) => (v & 0xFFFF).toString(16).toUpperCase().padStart(4, '0');

export function disasmZ80(read, addr) {
  const b0 = read(addr);
  const b1 = read((addr + 1) & 0xFFFF);
  const b2 = read((addr + 2) & 0xFFFF);
  const b3 = read((addr + 3) & 0xFFFF);
  const nn = b1 | (b2 << 8);
  const rel = (off) => hex4((addr + 2 + ((off << 24) >> 24)) & 0xFFFF);

  if (b0 === 0xCB) {
    const x = (b1 >> 6) & 3, y = (b1 >> 3) & 7, z = b1 & 7;
    if (x === 0) return { len: 2, text: `${ROT[y]} ${R8[z]}` };
    const op = x === 1 ? 'BIT' : x === 2 ? 'RES' : 'SET';
    return { len: 2, text: `${op} ${y},${R8[z]}` };
  }
  if (b0 === 0xED) {
    if (b1 === 0xB0) return { len: 2, text: 'LDIR' };
    if (b1 === 0xB8) return { len: 2, text: 'LDDR' };
    if (b1 === 0xB1) return { len: 2, text: 'CPIR' };
    if (b1 === 0x4D) return { len: 2, text: 'RETI' };
    if (b1 === 0x45) return { len: 2, text: 'RETN' };
    if (b1 === 0x44) return { len: 2, text: 'NEG' };
    if (b1 === 0x56) return { len: 2, text: 'IM 1' };
    if (b1 === 0x5E) return { len: 2, text: 'IM 2' };
    if ((b1 & 0xC7) === 0x41) return { len: 2, text: `OUT (C),${R8[(b1 >> 3) & 7]}` };
    if ((b1 & 0xC7) === 0x40) return { len: 2, text: `IN ${R8[(b1 >> 3) & 7]},(C)` };
    if ((b1 & 0xCF) === 0x43) return { len: 4, text: `LD ($${hex4(b2 | (b3 << 8))}),${RP[(b1 >> 4) & 3]}` };
    if ((b1 & 0xCF) === 0x4B) return { len: 4, text: `LD ${RP[(b1 >> 4) & 3]},($${hex4(b2 | (b3 << 8))})` };
    return { len: 2, text: `DB ED,${hex2(b1)}` };
  }
  if (b0 === 0xDD || b0 === 0xFD) {
    const ix = b0 === 0xDD ? 'IX' : 'IY';
    if (b1 === 0x21) return { len: 4, text: `LD ${ix},$${hex4(b2 | (b3 << 8))}` };
    if (b1 === 0xE5) return { len: 2, text: `PUSH ${ix}` };
    if (b1 === 0xE1) return { len: 2, text: `POP ${ix}` };
    if (b1 === 0xE9) return { len: 2, text: `JP (${ix})` };
    if (b1 === 0x23) return { len: 2, text: `INC ${ix}` };
    if (b1 === 0x2B) return { len: 2, text: `DEC ${ix}` };
    return { len: 2, text: `${ix} OP ${hex2(b1)}` };
  }

  const fixed = {
    0x00: 'NOP', 0x07: 'RLCA', 0x08: "EX AF,AF'", 0x0F: 'RRCA',
    0x17: 'RLA', 0x1F: 'RRA', 0x27: 'DAA', 0x2F: 'CPL',
    0x37: 'SCF', 0x3F: 'CCF', 0x76: 'HALT', 0xC9: 'RET',
    0xD9: 'EXX', 0xE3: 'EX (SP),HL', 0xE9: 'JP (HL)',
    0xEB: 'EX DE,HL', 0xF3: 'DI', 0xF9: 'LD SP,HL', 0xFB: 'EI'
  };
  if (fixed[b0]) return { len: 1, text: fixed[b0] };
  if (b0 === 0x10) return { len: 2, text: `DJNZ $${rel(b1)}` };
  if (b0 === 0x18) return { len: 2, text: `JR $${rel(b1)}` };
  if ((b0 & 0xE7) === 0x20) return { len: 2, text: `JR ${CC[(b0 >> 3) & 3]},$${rel(b1)}` };
  if ((b0 & 0xCF) === 0x01) return { len: 3, text: `LD ${RP[(b0 >> 4) & 3]},$${hex4(nn)}` };
  if ((b0 & 0xCF) === 0x09) return { len: 1, text: `ADD HL,${RP[(b0 >> 4) & 3]}` };
  if ((b0 & 0xCF) === 0x03) return { len: 1, text: `INC ${RP[(b0 >> 4) & 3]}` };
  if ((b0 & 0xCF) === 0x0B) return { len: 1, text: `DEC ${RP[(b0 >> 4) & 3]}` };
  if (b0 === 0x02) return { len: 1, text: 'LD (BC),A' };
  if (b0 === 0x12) return { len: 1, text: 'LD (DE),A' };
  if (b0 === 0x0A) return { len: 1, text: 'LD A,(BC)' };
  if (b0 === 0x1A) return { len: 1, text: 'LD A,(DE)' };
  if (b0 === 0x22) return { len: 3, text: `LD ($${hex4(nn)}),HL` };
  if (b0 === 0x2A) return { len: 3, text: `LD HL,($${hex4(nn)})` };
  if (b0 === 0x32) return { len: 3, text: `LD ($${hex4(nn)}),A` };
  if (b0 === 0x3A) return { len: 3, text: `LD A,($${hex4(nn)})` };
  if ((b0 & 0xC7) === 0x04) return { len: 1, text: `INC ${R8[(b0 >> 3) & 7]}` };
  if ((b0 & 0xC7) === 0x05) return { len: 1, text: `DEC ${R8[(b0 >> 3) & 7]}` };
  if ((b0 & 0xC7) === 0x06) return { len: 2, text: `LD ${R8[(b0 >> 3) & 7]},$${hex2(b1)}` };
  if ((b0 & 0xC0) === 0x40) return { len: 1, text: `LD ${R8[(b0 >> 3) & 7]},${R8[b0 & 7]}` };
  if ((b0 & 0xC0) === 0x80) return { len: 1, text: `${ALU[(b0 >> 3) & 7]}${R8[b0 & 7]}` };
  if ((b0 & 0xC7) === 0xC6) return { len: 2, text: `${ALU[(b0 >> 3) & 7]}$${hex2(b1)}` };
  if ((b0 & 0xC7) === 0xC0) return { len: 1, text: `RET ${CC[(b0 >> 3) & 7]}` };
  if ((b0 & 0xCF) === 0xC1) return { len: 1, text: `POP ${RP2[(b0 >> 4) & 3]}` };
  if ((b0 & 0xCF) === 0xC5) return { len: 1, text: `PUSH ${RP2[(b0 >> 4) & 3]}` };
  if (b0 === 0xC3) return { len: 3, text: `JP $${hex4(nn)}` };
  if ((b0 & 0xC7) === 0xC2) return { len: 3, text: `JP ${CC[(b0 >> 3) & 7]},$${hex4(nn)}` };
  if (b0 === 0xCD) return { len: 3, text: `CALL $${hex4(nn)}` };
  if ((b0 & 0xC7) === 0xC4) return { len: 3, text: `CALL ${CC[(b0 >> 3) & 7]},$${hex4(nn)}` };
  if (b0 === 0xD3) return { len: 2, text: `OUT ($${hex2(b1)}),A` };
  if (b0 === 0xDB) return { len: 2, text: `IN A,($${hex2(b1)})` };
  if ((b0 & 0xC7) === 0xC7) return { len: 1, text: `RST $${hex2(b0 & 0x38)}` };
  return { len: 1, text: `DB $${hex2(b0)}` };
}

function parseHex(tok) {
  if (!tok) return null;
  const s = tok.replace(/^(\$|#|&|0x)/i, '');
  if (!/^[0-9A-Fa-f]+$/.test(s)) return null;
  return parseInt(s, 16);
}

const REG_IDX = { B: 0, C: 1, D: 2, E: 3, H: 4, L: 5, '(HL)': 6, A: 7 };
const RP_IDX = { BC: 0, DE: 1, HL: 2, SP: 3 };
const RP2_IDX = { BC: 0, DE: 1, HL: 2, AF: 3 };
const CC_IDX = { NZ: 0, Z: 1, NC: 2, C: 3, PO: 4, PE: 5, P: 6, M: 7 };

export function assembleZ80(line, pc) {
  const clean = line.split(';')[0].trim().toUpperCase().replace(/\s+/g, ' ');
  if (!clean) return [];
  const sp = clean.indexOf(' ');
  const mnem = sp < 0 ? clean : clean.slice(0, sp);
  const rest = sp < 0 ? '' : clean.slice(sp + 1).replace(/\s*,\s*/g, ',');
  const ops = rest ? rest.split(',') : [];

  const simple = {
    NOP: [0x00], RLCA: [0x07], RRCA: [0x0F], RLA: [0x17], RRA: [0x1F],
    DAA: [0x27], CPL: [0x2F], SCF: [0x37], CCF: [0x3F], HALT: [0x76],
    RET: [0xC9], EXX: [0xD9], DI: [0xF3], EI: [0xFB],
    LDIR: [0xED, 0xB0], LDDR: [0xED, 0xB8], CPIR: [0xED, 0xB1],
    RETI: [0xED, 0x4D], RETN: [0xED, 0x45], NEG: [0xED, 0x44]
  };
  if (ops.length === 0 && simple[mnem]) return simple[mnem];
  if (mnem === 'EX' && ops[0] === 'DE' && ops[1] === 'HL') return [0xEB];
  if (mnem === 'EX' && ops[0] === 'AF' && ops[1] === "AF'") return [0x08];
  if (mnem === 'EX' && ops[0] === '(SP)' && ops[1] === 'HL') return [0xE3];

  if (mnem === 'IM' && ops[0] === '1') return [0xED, 0x56];
  if (mnem === 'IM' && ops[0] === '2') return [0xED, 0x5E];

  if (mnem === 'LD' && ops.length === 2) {
    const [d, s] = ops;
    if (d in REG_IDX && s in REG_IDX) return [0x40 | (REG_IDX[d] << 3) | REG_IDX[s]];
    if (d in REG_IDX) {
      const v = parseHex(s);
      if (v !== null) return [0x06 | (REG_IDX[d] << 3), v & 0xFF];
    }
    if (d in RP_IDX) {
      const v = parseHex(s);
      if (v !== null) return [0x01 | (RP_IDX[d] << 4), v & 0xFF, (v >> 8) & 0xFF];
    }
    if (d === 'IX') { const v = parseHex(s); if (v !== null) return [0xDD, 0x21, v & 0xFF, (v >> 8) & 0xFF]; }
    if (d === 'IY') { const v = parseHex(s); if (v !== null) return [0xFD, 0x21, v & 0xFF, (v >> 8) & 0xFF]; }
    if (d === 'SP' && s === 'HL') return [0xF9];
    if (d === '(BC)' && s === 'A') return [0x02];
    if (d === '(DE)' && s === 'A') return [0x12];
    if (d === 'A' && s === '(BC)') return [0x0A];
    if (d === 'A' && s === '(DE)') return [0x1A];
    if (d === 'A' && s.startsWith('(') && s.endsWith(')')) {
      const a = parseHex(s.slice(1, -1));
      if (a !== null) return [0x3A, a & 0xFF, (a >> 8) & 0xFF];
    }
    if (s === 'A' && d.startsWith('(') && d.endsWith(')')) {
      const a = parseHex(d.slice(1, -1));
      if (a !== null) return [0x32, a & 0xFF, (a >> 8) & 0xFF];
    }
    if (d === 'HL' && s.startsWith('(') && s.endsWith(')')) {
      const a = parseHex(s.slice(1, -1));
      if (a !== null) return [0x2A, a & 0xFF, (a >> 8) & 0xFF];
    }
    if (s === 'HL' && d.startsWith('(') && d.endsWith(')')) {
      const a = parseHex(d.slice(1, -1));
      if (a !== null) return [0x22, a & 0xFF, (a >> 8) & 0xFF];
    }
  }

  if (mnem === 'INC' && ops[0] in REG_IDX) return [0x04 | (REG_IDX[ops[0]] << 3)];
  if (mnem === 'DEC' && ops[0] in REG_IDX) return [0x05 | (REG_IDX[ops[0]] << 3)];
  if (mnem === 'INC' && ops[0] in RP_IDX) return [0x03 | (RP_IDX[ops[0]] << 4)];
  if (mnem === 'DEC' && ops[0] in RP_IDX) return [0x0B | (RP_IDX[ops[0]] << 4)];
  if (mnem === 'PUSH' && ops[0] in RP2_IDX) return [0xC5 | (RP2_IDX[ops[0]] << 4)];
  if (mnem === 'POP' && ops[0] in RP2_IDX) return [0xC1 | (RP2_IDX[ops[0]] << 4)];
  if (mnem === 'PUSH' && ops[0] === 'IX') return [0xDD, 0xE5];
  if (mnem === 'POP' && ops[0] === 'IX') return [0xDD, 0xE1];

  const aluMap = { ADD: 0, ADC: 1, SUB: 2, SBC: 3, AND: 4, XOR: 5, OR: 6, CP: 7 };
  if (mnem in aluMap) {
    if (mnem === 'ADD' && ops[0] === 'HL' && ops[1] in RP_IDX) return [0x09 | (RP_IDX[ops[1]] << 4)];
    const arg = (ops.length === 2 && ops[0] === 'A') ? ops[1] : ops[0];
    if (arg in REG_IDX) return [0x80 | (aluMap[mnem] << 3) | REG_IDX[arg]];
    const v = parseHex(arg);
    if (v !== null) return [0xC6 | (aluMap[mnem] << 3), v & 0xFF];
  }

  if (mnem === 'JP') {
    if (ops[0] === '(HL)') return [0xE9];
    if (ops.length === 1) { const a = parseHex(ops[0]); if (a !== null) return [0xC3, a & 0xFF, (a >> 8) & 0xFF]; }
    if (ops.length === 2 && ops[0] in CC_IDX) { const a = parseHex(ops[1]); if (a !== null) return [0xC2 | (CC_IDX[ops[0]] << 3), a & 0xFF, (a >> 8) & 0xFF]; }
  }
  if (mnem === 'CALL') {
    if (ops.length === 1) { const a = parseHex(ops[0]); if (a !== null) return [0xCD, a & 0xFF, (a >> 8) & 0xFF]; }
    if (ops.length === 2 && ops[0] in CC_IDX) { const a = parseHex(ops[1]); if (a !== null) return [0xC4 | (CC_IDX[ops[0]] << 3), a & 0xFF, (a >> 8) & 0xFF]; }
  }
  if (mnem === 'RET' && ops.length === 1 && ops[0] in CC_IDX) return [0xC0 | (CC_IDX[ops[0]] << 3)];
  if (mnem === 'JR') {
    if (ops.length === 1) { const a = parseHex(ops[0]); if (a !== null) return [0x18, (a - (pc + 2)) & 0xFF]; }
    if (ops.length === 2 && ['NZ','Z','NC','C'].includes(ops[0])) {
      const a = parseHex(ops[1]);
      if (a !== null) return [0x20 | (CC_IDX[ops[0]] << 3), (a - (pc + 2)) & 0xFF];
    }
  }
  if (mnem === 'DJNZ' && ops.length === 1) {
    const a = parseHex(ops[0]);
    if (a !== null) return [0x10, (a - (pc + 2)) & 0xFF];
  }
  if (mnem === 'OUT' && ops[0] === '(C)' && ops[1] in REG_IDX) return [0xED, 0x41 | (REG_IDX[ops[1]] << 3)];
  if (mnem === 'IN' && ops[0] in REG_IDX && ops[1] === '(C)') return [0xED, 0x40 | (REG_IDX[ops[0]] << 3)];
  if (mnem === 'RST' && ops.length === 1) {
    const v = parseHex(ops[0]);
    if (v !== null) return [0xC7 | (v & 0x38)];
  }
  return null;
}

export class Z80Monitor {
  constructor(cpc) {
    this.cpc = cpc;
    this.asmAddr = null;
    this.lastAddr = 0x8000;
  }

  exec(line) {
    const raw = line.trim();
    const out = [];
    if (this.asmAddr !== null) {
      if (!raw) {
        this.asmAddr = null;
        return ['Assembler exited.'];
      }
      const bytes = assembleZ80(raw, this.asmAddr);
      if (!bytes) return [`Syntax error: ${raw}`];
      for (const b of bytes) {
        this.cpc.memWrite(this.asmAddr, b);
        this.asmAddr = (this.asmAddr + 1) & 0xFFFF;
      }
      const hex = bytes.map(hex2).join(' ');
      return [`${hex4((this.asmAddr - bytes.length) & 0xFFFF)}: ${hex.padEnd(12)} ${raw.toUpperCase()}  (next $${hex4(this.asmAddr)})`];
    }

    if (!raw) return [];
    const parts = raw.split(/\s+/);
    const cmd = parts[0].toUpperCase();

    if (cmd === '?' || cmd === 'HELP') {
      return [
        'R / R PC=8000 | D [addr] | M [start] | A <addr> (Woz Asm)',
        '> <addr> <b1>.. | F <s..e> <v> | T <s..e> <dst>',
        'Z (Step) | G [addr] | BREAK <addr> | DEL | IO | RESET'
      ];
    }
    if (cmd === 'R') {
      for (let i = 1; i < parts.length; i++) {
        const [k, v] = parts[i].split('=');
        const val = parseHex(v);
        if (val !== null) {
          const rk = k.toUpperCase();
          if (rk === 'PC') this.cpc.cpu.pc = val & 0xFFFF;
          else if (rk === 'SP') this.cpc.cpu.sp = val & 0xFFFF;
          else if (rk === 'AF') this.cpc.cpu.af = val & 0xFFFF;
          else if (rk === 'BC') this.cpc.cpu.bc = val & 0xFFFF;
          else if (rk === 'DE') this.cpc.cpu.de = val & 0xFFFF;
          else if (rk === 'HL') this.cpc.cpu.hl = val & 0xFFFF;
          else if (rk === 'A') this.cpc.cpu.a = val & 0xFF;
        }
      }
      const c = this.cpc.cpu;
      return [
        `PC=${hex4(c.pc)} SP=${hex4(c.sp)} AF=${hex4(c.af)} BC=${hex4(c.bc)} DE=${hex4(c.de)} HL=${hex4(c.hl)}`,
        `IX=${hex4(c.ix)} IY=${hex4(c.iy)} I=${hex2(c.i)} R=${hex2(c.r)} IM${c.im} IFF1=${c.iff1}`
      ];
    }
    if (cmd === 'D') {
      let a = parts[1] ? (parseHex(parts[1]) ?? this.lastAddr) : this.lastAddr;
      for (let i = 0; i < 10; i++) {
        const d = disasmZ80((x) => this.cpc.memRead(x), a);
        const bs = [];
        for (let j = 0; j < d.len; j++) bs.push(hex2(this.cpc.memRead((a + j) & 0xFFFF)));
        out.push(`${hex4(a)}: ${bs.join(' ').padEnd(11)} ${d.text}`);
        a = (a + d.len) & 0xFFFF;
      }
      this.lastAddr = a;
      return out;
    }
    if (cmd === 'M') {
      let a = parts[1] ? (parseHex(parts[1]) ?? this.lastAddr) : this.lastAddr;
      for (let r = 0; r < 8; r++) {
        const hx = [], asc = [];
        for (let c = 0; c < 8; c++) {
          const v = this.cpc.memRead((a + c) & 0xFFFF);
          hx.push(hex2(v));
          asc.push(v >= 32 && v < 127 ? String.fromCharCode(v) : '.');
        }
        out.push(`${hex4(a)}: ${hx.join(' ')}  ${asc.join('')}`);
        a = (a + 8) & 0xFFFF;
      }
      this.lastAddr = a;
      return out;
    }
    if (cmd === 'A') {
      const a = parseHex(parts[1]);
      if (a === null) return ['Usage: A <addr>'];
      this.asmAddr = a & 0xFFFF;
      if (parts.length > 2) {
        const res = this.exec(parts.slice(2).join(' '));
        return [`Assembling at $${hex4(a)}...`, ...res];
      }
      return [`Assembling at $${hex4(this.asmAddr)} (empty line to exit):`];
    }
    if (cmd === '>' || cmd === 'W') {
      const a = parseHex(parts[1]);
      if (a === null) return ['Usage: > <addr> <b1> [b2..]'];
      let p = a;
      for (let i = 2; i < parts.length; i++) {
        const v = parseHex(parts[i]);
        if (v !== null) this.cpc.memWrite((p++) & 0xFFFF, v);
      }
      return [`Wrote ${parts.length - 2} bytes at $${hex4(a)}`];
    }
    if (cmd === 'F') {
      const s = parseHex(parts[1]), e = parseHex(parts[2]), v = parseHex(parts[3]);
      if (s === null || e === null || v === null) return ['Usage: F <start> <end> <val>'];
      for (let a = s; a <= e; a++) this.cpc.memWrite(a & 0xFFFF, v);
      return [`Filled $${hex4(s)}-$${hex4(e)} with $${hex2(v)}`];
    }
    if (cmd === 'IO') {
      const g = this.cpc.ga, cr = this.cpc.crtc, ppi = this.cpc.ppi;
      return [
        `GA: PEN=${hex2(g.pen)} CFG=${hex2(g.romConfig)} RAM=${hex2(g.ramConfig)} MODE=${g.scrMode} ROM=${g.upperRom}`,
        `CRTC: R1=${hex2(cr.regs[1])} R6=${hex2(cr.regs[6])} R12/13=${hex2(cr.regs[12])}${hex2(cr.regs[13])}`,
        `PPI: A=${hex2(ppi.portA)} B=${hex2(ppi.portB)} C=${hex2(ppi.portC)} | FDC TRK=${this.cpc.fdc.track}`
      ];
    }
    if (cmd === 'BREAK' || cmd === 'BK') {
      if (!parts[1]) return [`Breakpoints: ${[...this.cpc.breakpoints].map(hex4).join(', ') || 'none'}`];
      const a = parseHex(parts[1]);
      if (a === null) return ['Bad addr'];
      this.cpc.breakpoints.add(a & 0xFFFF);
      return [`BP set at $${hex4(a)}`];
    }
    if (cmd === 'DEL') {
      this.cpc.breakpoints.clear();
      return ['All breakpoints cleared'];
    }
    if (cmd === 'RESET') {
      this.cpc.reset();
      return ['CPC Reset'];
    }
    return [`Unknown: ${cmd} (? for help)`];
  }
}
