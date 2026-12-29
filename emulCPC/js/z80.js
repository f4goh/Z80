// Zilog Z80 CPU Emulator (cycle-accurate, full undocumented & CB/ED/DD/FD/DDCB/FDCB support)
export class Z80 {
  constructor(memRead, memWrite, ioRead, ioWrite) {
    this.memRead = memRead;
    this.memWrite = memWrite;
    this.ioRead = ioRead;
    this.ioWrite = ioWrite;

    this.S = 0x80; this.Z = 0x40; this.Y = 0x20; this.H = 0x10;
    this.X = 0x08; this.P = 0x04; this.N = 0x02; this.C = 0x01;

    // Precompute parity/sign/zero/XY table
    this.szp = new Uint8Array(256);
    for (let i = 0; i < 256; i++) {
      let p = 0;
      for (let b = 0; b < 8; b++) if (i & (1 << b)) p++;
      this.szp[i] =
        (i & 0x80) |
        (i === 0 ? 0x40 : 0) |
        (i & 0x28) |
        ((p & 1) === 0 ? 0x04 : 0);
    }
    this.reset();
  }

  reset() {
    this.a = 0xFF; this.f = 0xFF;
    this.b = 0; this.c = 0; this.d = 0; this.e = 0; this.h = 0; this.l = 0;
    this.ax = 0; this.fx = 0; this.bx = 0; this.cx = 0;
    this.dx = 0; this.ex = 0; this.hx = 0; this.lx = 0;
    this.ix = 0xFFFF; this.iy = 0xFFFF;
    this.sp = 0xFFFF; this.pc = 0x0000;
    this.i = 0; this.r = 0;
    this.iff1 = 0; this.iff2 = 0; this.im = 0;
    this.halted = false;
    this.eiPending = false;
  }

  get af() { return (this.a << 8) | this.f; }
  set af(v) { this.a = (v >> 8) & 0xFF; this.f = v & 0xFF; }
  get bc() { return (this.b << 8) | this.c; }
  set bc(v) { this.b = (v >> 8) & 0xFF; this.c = v & 0xFF; }
  get de() { return (this.d << 8) | this.e; }
  set de(v) { this.d = (v >> 8) & 0xFF; this.e = v & 0xFF; }
  get hl() { return (this.h << 8) | this.l; }
  set hl(v) { this.h = (v >> 8) & 0xFF; this.l = v & 0xFF; }

  fetch8() {
    const v = this.memRead(this.pc);
    this.pc = (this.pc + 1) & 0xFFFF;
    return v;
  }

  fetch16() {
    const lo = this.fetch8();
    const hi = this.fetch8();
    return lo | (hi << 8);
  }

  push16(v) {
    this.sp = (this.sp - 1) & 0xFFFF;
    this.memWrite(this.sp, (v >> 8) & 0xFF);
    this.sp = (this.sp - 1) & 0xFFFF;
    this.memWrite(this.sp, v & 0xFF);
  }

  pop16() {
    const lo = this.memRead(this.sp);
    this.sp = (this.sp + 1) & 0xFFFF;
    const hi = this.memRead(this.sp);
    this.sp = (this.sp + 1) & 0xFFFF;
    return lo | (hi << 8);
  }

  incR() {
    this.r = (this.r & 0x80) | ((this.r + 1) & 0x7F);
  }

  add8(v, carry = 0) {
    const a = this.a;
    const res = a + v + carry;
    const r8 = res & 0xFF;
    let f = (r8 & 0xA8) | (r8 === 0 ? 0x40 : 0);
    if (res > 0xFF) f |= 0x01;
    if (((a ^ v ^ res) & 0x10) !== 0) f |= 0x10;
    if ((((a ^ v ^ 0x80) & (a ^ res)) & 0x80) !== 0) f |= 0x04;
    this.a = r8;
    this.f = f;
  }

  sub8(v, carry = 0, store = true) {
    const a = this.a;
    const res = a - v - carry;
    const r8 = res & 0xFF;
    let f = 0x02 | (r8 & 0x80) | (r8 === 0 ? 0x40 : 0) | ((store ? r8 : v) & 0x28);
    if (res < 0) f |= 0x01;
    if (((a ^ v ^ res) & 0x10) !== 0) f |= 0x10;
    if ((((a ^ v) & (a ^ res)) & 0x80) !== 0) f |= 0x04;
    if (store) this.a = r8;
    this.f = f;
  }

  and8(v) {
    this.a &= v;
    this.f = this.szp[this.a] | 0x10;
  }

  or8(v) {
    this.a |= v;
    this.f = this.szp[this.a];
  }

  xor8(v) {
    this.a ^= v;
    this.f = this.szp[this.a];
  }

  inc8(v) {
    const r = (v + 1) & 0xFF;
    this.f = (this.f & 0x01) | (r & 0xA8) | (r === 0 ? 0x40 : 0) |
             ((r & 0x0F) === 0 ? 0x10 : 0) | (r === 0x80 ? 0x04 : 0);
    return r;
  }

  dec8(v) {
    const r = (v - 1) & 0xFF;
    this.f = (this.f & 0x01) | 0x02 | (r & 0xA8) | (r === 0 ? 0x40 : 0) |
             ((r & 0x0F) === 0x0F ? 0x10 : 0) | (r === 0x7F ? 0x04 : 0);
    return r;
  }

  add16(a, b) {
    const res = a + b;
    const r16 = res & 0xFFFF;
    let f = (this.f & 0xC4) | ((r16 >> 8) & 0x28);
    if (res > 0xFFFF) f |= 0x01;
    if (((a ^ b ^ res) & 0x1000) !== 0) f |= 0x10;
    this.f = f;
    return r16;
  }

  adc16(a, b) {
    const c = this.f & 0x01;
    const res = a + b + c;
    const r16 = res & 0xFFFF;
    let f = ((r16 >> 8) & 0xA8) | (r16 === 0 ? 0x40 : 0);
    if (res > 0xFFFF) f |= 0x01;
    if (((a ^ b ^ res) & 0x1000) !== 0) f |= 0x10;
    if ((((a ^ b ^ 0x8000) & (a ^ res)) & 0x8000) !== 0) f |= 0x04;
    this.f = f;
    return r16;
  }

  sbc16(a, b) {
    const c = this.f & 0x01;
    const res = a - b - c;
    const r16 = res & 0xFFFF;
    let f = 0x02 | ((r16 >> 8) & 0xA8) | (r16 === 0 ? 0x40 : 0);
    if (res < 0) f |= 0x01;
    if (((a ^ b ^ res) & 0x1000) !== 0) f |= 0x10;
    if ((((a ^ b) & (a ^ res)) & 0x8000) !== 0) f |= 0x04;
    this.f = f;
    return r16;
  }

  daa() {
    let a = this.a;
    let c = this.f & 0x01;
    const n = this.f & 0x02;
    const h = this.f & 0x10;
    let corr = 0;
    if (h || (a & 0x0F) > 9) corr |= 0x06;
    if (c || a > 0x99) { corr |= 0x60; c = 1; }
    a = n ? ((a - corr) & 0xFF) : ((a + corr) & 0xFF);
    const hf = ((this.a ^ a) & 0x10);
    this.a = a;
    this.f = this.szp[a] | n | c | hf;
  }

  irq(vector = 0xFF) {
    if (!this.iff1 || this.eiPending) return 0;
    this.halted = false;
    this.iff1 = 0;
    this.iff2 = 0;
    this.incR();
    if (this.im === 2) {
      this.push16(this.pc);
      const ptr = (this.i << 8) | (vector & 0xFF);
      this.pc = this.memRead(ptr) | (this.memRead((ptr + 1) & 0xFFFF) << 8);
      return 19;
    } else {
      this.push16(this.pc);
      this.pc = 0x0038;
      return 13;
    }
  }

  nmi() {
    this.halted = false;
    this.iff2 = this.iff1;
    this.iff1 = 0;
    this.incR();
    this.push16(this.pc);
    this.pc = 0x0066;
    return 11;
  }

  getReg8(idx, idxVal = -1) {
    switch (idx) {
      case 0: return this.b;
      case 1: return this.c;
      case 2: return this.d;
      case 3: return this.e;
      case 4: return idxVal >= 0 ? (idxVal >> 8) & 0xFF : this.h;
      case 5: return idxVal >= 0 ? idxVal & 0xFF : this.l;
      case 6: return this.memRead(idxVal >= 0 ? idxVal : this.hl);
      case 7: return this.a;
    }
  }

  setReg8(idx, val, idxVal = -1) {
    val &= 0xFF;
    switch (idx) {
      case 0: this.b = val; break;
      case 1: this.c = val; break;
      case 2: this.d = val; break;
      case 3: this.e = val; break;
      case 4: if (idxVal >= 0) return (idxVal & 0xFF) | (val << 8); this.h = val; break;
      case 5: if (idxVal >= 0) return (idxVal & 0xFF00) | val; this.l = val; break;
      case 6: this.memWrite(idxVal >= 0 ? idxVal : this.hl, val); break;
      case 7: this.a = val; break;
    }
    return idxVal;
  }

  cond(cc) {
    switch (cc) {
      case 0: return (this.f & 0x40) === 0; // NZ
      case 1: return (this.f & 0x40) !== 0; // Z
      case 2: return (this.f & 0x01) === 0; // NC
      case 3: return (this.f & 0x01) !== 0; // C
      case 4: return (this.f & 0x04) === 0; // PO
      case 5: return (this.f & 0x04) !== 0; // PE
      case 6: return (this.f & 0x80) === 0; // P
      case 7: return (this.f & 0x80) !== 0; // M
    }
  }

  alu(op, v) {
    switch (op) {
      case 0: this.add8(v, 0); break;
      case 1: this.add8(v, this.f & 1); break;
      case 2: this.sub8(v, 0, true); break;
      case 3: this.sub8(v, this.f & 1, true); break;
      case 4: this.and8(v); break;
      case 5: this.xor8(v); break;
      case 6: this.or8(v); break;
      case 7: this.sub8(v, 0, false); break;
    }
  }

  execCB(op, addr = -1) {
    const r = op & 7;
    const y = (op >> 3) & 7;
    const x = (op >> 6) & 3;
    let v = addr >= 0 ? this.memRead(addr) : this.getReg8(r);

    if (x === 0) {
      let c = 0;
      switch (y) {
        case 0: c = v >> 7; v = ((v << 1) | c) & 0xFF; break; // RLC
        case 1: c = v & 1; v = ((v >> 1) | (c << 7)) & 0xFF; break; // RRC
        case 2: c = v >> 7; v = ((v << 1) | (this.f & 1)) & 0xFF; break; // RL
        case 3: c = v & 1; v = ((v >> 1) | ((this.f & 1) << 7)) & 0xFF; break; // RR
        case 4: c = v >> 7; v = (v << 1) & 0xFF; break; // SLA
        case 5: c = v & 1; v = ((v >> 1) | (v & 0x80)) & 0xFF; break; // SRA
        case 6: c = v >> 7; v = ((v << 1) | 1) & 0xFF; break; // SLL
        case 7: c = v & 1; v = (v >> 1) & 0xFF; break; // SRL
      }
      this.f = this.szp[v] | c;
      if (addr >= 0) { this.memWrite(addr, v); if (r !== 6) this.setReg8(r, v); }
      else this.setReg8(r, v);
      return addr >= 0 ? 23 : (r === 6 ? 15 : 8);
    } else if (x === 1) { // BIT
      const bit = v & (1 << y);
      let f = (this.f & 1) | 0x10 | (bit === 0 ? 0x44 : 0) | (bit & 0x80);
      if (addr >= 0) f |= ((addr >> 8) & 0x28);
      else f |= (v & 0x28);
      this.f = f;
      return addr >= 0 ? 20 : (r === 6 ? 12 : 8);
    } else if (x === 2) { // RES
      v &= ~(1 << y) & 0xFF;
      if (addr >= 0) { this.memWrite(addr, v); if (r !== 6) this.setReg8(r, v); }
      else this.setReg8(r, v);
      return addr >= 0 ? 23 : (r === 6 ? 15 : 8);
    } else { // SET
      v |= (1 << y);
      if (addr >= 0) { this.memWrite(addr, v); if (r !== 6) this.setReg8(r, v); }
      else this.setReg8(r, v);
      return addr >= 0 ? 23 : (r === 6 ? 15 : 8);
    }
  }

  execED() {
    this.incR();
    const op = this.fetch8();
    switch (op) {
      case 0x40: case 0x48: case 0x50: case 0x58:
      case 0x60: case 0x68: case 0x70: case 0x78: {
        const v = this.ioRead(this.bc);
        const r = (op >> 3) & 7;
        if (r !== 6) this.setReg8(r, v);
        this.f = (this.f & 1) | this.szp[v];
        return 12;
      }
      case 0x41: case 0x49: case 0x51: case 0x59:
      case 0x61: case 0x69: case 0x71: case 0x79: {
        const r = (op >> 3) & 7;
        this.ioWrite(this.bc, r === 6 ? 0 : this.getReg8(r));
        return 12;
      }
      case 0x42: this.hl = this.sbc16(this.hl, this.bc); return 15;
      case 0x52: this.hl = this.sbc16(this.hl, this.de); return 15;
      case 0x62: this.hl = this.sbc16(this.hl, this.hl); return 15;
      case 0x72: this.hl = this.sbc16(this.hl, this.sp); return 15;
      case 0x4A: this.hl = this.adc16(this.hl, this.bc); return 15;
      case 0x5A: this.hl = this.adc16(this.hl, this.de); return 15;
      case 0x6A: this.hl = this.adc16(this.hl, this.hl); return 15;
      case 0x7A: this.hl = this.adc16(this.hl, this.sp); return 15;

      case 0x43: { const a = this.fetch16(); this.memWrite(a, this.c); this.memWrite((a + 1) & 0xFFFF, this.b); return 20; }
      case 0x53: { const a = this.fetch16(); this.memWrite(a, this.e); this.memWrite((a + 1) & 0xFFFF, this.d); return 20; }
      case 0x63: { const a = this.fetch16(); this.memWrite(a, this.l); this.memWrite((a + 1) & 0xFFFF, this.h); return 20; }
      case 0x73: { const a = this.fetch16(); this.memWrite(a, this.sp & 0xFF); this.memWrite((a + 1) & 0xFFFF, this.sp >> 8); return 20; }
      case 0x4B: { const a = this.fetch16(); this.c = this.memRead(a); this.b = this.memRead((a + 1) & 0xFFFF); return 20; }
      case 0x5B: { const a = this.fetch16(); this.e = this.memRead(a); this.d = this.memRead((a + 1) & 0xFFFF); return 20; }
      case 0x6B: { const a = this.fetch16(); this.l = this.memRead(a); this.h = this.memRead((a + 1) & 0xFFFF); return 20; }
      case 0x7B: { const a = this.fetch16(); this.sp = this.memRead(a) | (this.memRead((a + 1) & 0xFFFF) << 8); return 20; }

      case 0x44: case 0x4C: case 0x54: case 0x5C:
      case 0x64: case 0x6C: case 0x74: case 0x7C: { // NEG
        const v = this.a; this.a = 0; this.sub8(v, 0, true); return 8;
      }
      case 0x45: case 0x55: case 0x65: case 0x75: // RETN
      case 0x4D: case 0x5D: case 0x6D: case 0x7D: // RETI
        this.iff1 = this.iff2; this.pc = this.pop16(); return 14;
      case 0x46: case 0x4E: case 0x66: case 0x6E: this.im = 0; return 8;
      case 0x56: case 0x76: this.im = 1; return 8;
      case 0x5E: case 0x7E: this.im = 2; return 8;

      case 0x47: this.i = this.a; return 9;
      case 0x4F: this.r = this.a; return 9;
      case 0x57: this.a = this.i; this.f = (this.f & 1) | (this.a & 0xA8) | (this.a === 0 ? 0x40 : 0) | (this.iff2 ? 4 : 0); return 9;
      case 0x5F: this.a = this.r; this.f = (this.f & 1) | (this.a & 0xA8) | (this.a === 0 ? 0x40 : 0) | (this.iff2 ? 4 : 0); return 9;

      case 0x67: { // RRD
        const hl = this.hl; const m = this.memRead(hl);
        this.memWrite(hl, ((this.a & 0x0F) << 4) | (m >> 4));
        this.a = (this.a & 0xF0) | (m & 0x0F);
        this.f = (this.f & 1) | this.szp[this.a];
        return 18;
      }
      case 0x6F: { // RLD
        const hl = this.hl; const m = this.memRead(hl);
        this.memWrite(hl, ((m & 0x0F) << 4) | (this.a & 0x0F));
        this.a = (this.a & 0xF0) | (m >> 4);
        this.f = (this.f & 1) | this.szp[this.a];
        return 18;
      }

      case 0xA0: case 0xA8: case 0xB0: case 0xB8: { // LDI, LDD, LDIR, LDDR
        const dir = (op & 0x08) ? -1 : 1;
        const v = this.memRead(this.hl);
        this.memWrite(this.de, v);
        this.hl = (this.hl + dir) & 0xFFFF;
        this.de = (this.de + dir) & 0xFFFF;
        this.bc = (this.bc - 1) & 0xFFFF;
        const n = (v + this.a) & 0xFF;
        this.f = (this.f & 0xC1) | (n & 0x08) | ((n & 0x02) ? 0x20 : 0) | (this.bc ? 4 : 0);
        if ((op & 0x10) && this.bc !== 0) { this.pc = (this.pc - 2) & 0xFFFF; return 21; }
        return 16;
      }
      case 0xA1: case 0xA9: case 0xB1: case 0xB9: { // CPI, CPD, CPIR, CPDR
        const dir = (op & 0x08) ? -1 : 1;
        const v = this.memRead(this.hl);
        const res = (this.a - v) & 0xFF;
        const hf = ((this.a ^ v ^ res) & 0x10) ? 1 : 0;
        this.hl = (this.hl + dir) & 0xFFFF;
        this.bc = (this.bc - 1) & 0xFFFF;
        const n = (res - hf) & 0xFF;
        this.f = (this.f & 1) | 0x02 | (res & 0x80) | (res === 0 ? 0x40 : 0) |
                 (hf ? 0x10 : 0) | (n & 0x08) | ((n & 0x02) ? 0x20 : 0) | (this.bc ? 4 : 0);
        if ((op & 0x10) && this.bc !== 0 && res !== 0) { this.pc = (this.pc - 2) & 0xFFFF; return 21; }
        return 16;
      }
      case 0xA2: case 0xAA: case 0xB2: case 0xBA: { // INI, IND, INIR, INDR
        const dir = (op & 0x08) ? -1 : 1;
        const v = this.ioRead(this.bc);
        this.memWrite(this.hl, v);
        this.hl = (this.hl + dir) & 0xFFFF;
        this.b = (this.b - 1) & 0xFF;
        this.f = (this.b & 0xA8) | (this.b === 0 ? 0x40 : 0) | 0x02;
        if ((op & 0x10) && this.b !== 0) { this.pc = (this.pc - 2) & 0xFFFF; return 21; }
        return 16;
      }
      case 0xA3: case 0xAB: case 0xB3: case 0xBB: { // OUTI, OUTD, OTIR, OTDR
        const dir = (op & 0x08) ? -1 : 1;
        const v = this.memRead(this.hl);
        this.b = (this.b - 1) & 0xFF;
        this.ioWrite(this.bc, v);
        this.hl = (this.hl + dir) & 0xFFFF;
        this.f = (this.b & 0xA8) | (this.b === 0 ? 0x40 : 0) | 0x02;
        if ((op & 0x10) && this.b !== 0) { this.pc = (this.pc - 2) & 0xFFFF; return 21; }
        return 16;
      }
      default: return 8;
    }
  }

  execIndex(isIY) {
    this.incR();
    const getIdx = () => (isIY ? this.iy : this.ix);
    const setIdx = (v) => { if (isIY) this.iy = v & 0xFFFF; else this.ix = v & 0xFFFF; };
    const op = this.fetch8();

    if (op === 0xCB) {
      const disp = (this.fetch8() << 24) >> 24;
      const cbop = this.fetch8();
      return this.execCB(cbop, (getIdx() + disp) & 0xFFFF);
    }

    switch (op) {
      case 0x09: setIdx(this.add16(getIdx(), this.bc)); return 15;
      case 0x19: setIdx(this.add16(getIdx(), this.de)); return 15;
      case 0x29: setIdx(this.add16(getIdx(), getIdx())); return 15;
      case 0x39: setIdx(this.add16(getIdx(), this.sp)); return 15;
      case 0x21: setIdx(this.fetch16()); return 14;
      case 0x22: { const a = this.fetch16(); const v = getIdx(); this.memWrite(a, v & 0xFF); this.memWrite((a + 1) & 0xFFFF, v >> 8); return 20; }
      case 0x2A: { const a = this.fetch16(); setIdx(this.memRead(a) | (this.memRead((a + 1) & 0xFFFF) << 8)); return 20; }
      case 0x23: setIdx(getIdx() + 1); return 10;
      case 0x2B: setIdx(getIdx() - 1); return 10;
      case 0x24: setIdx((getIdx() & 0xFF) | (this.inc8(getIdx() >> 8) << 8)); return 8;
      case 0x25: setIdx((getIdx() & 0xFF) | (this.dec8(getIdx() >> 8) << 8)); return 8;
      case 0x26: setIdx((getIdx() & 0xFF) | (this.fetch8() << 8)); return 11;
      case 0x2C: setIdx((getIdx() & 0xFF00) | this.inc8(getIdx() & 0xFF)); return 8;
      case 0x2D: setIdx((getIdx() & 0xFF00) | this.dec8(getIdx() & 0xFF)); return 8;
      case 0x2E: setIdx((getIdx() & 0xFF00) | this.fetch8()); return 11;
      case 0x34: { const a = (getIdx() + ((this.fetch8() << 24) >> 24)) & 0xFFFF; this.memWrite(a, this.inc8(this.memRead(a))); return 23; }
      case 0x35: { const a = (getIdx() + ((this.fetch8() << 24) >> 24)) & 0xFFFF; this.memWrite(a, this.dec8(this.memRead(a))); return 23; }
      case 0x36: { const a = (getIdx() + ((this.fetch8() << 24) >> 24)) & 0xFFFF; this.memWrite(a, this.fetch8()); return 19; }
      case 0xE1: setIdx(this.pop16()); return 14;
      case 0xE5: this.push16(getIdx()); return 15;
      case 0xE9: this.pc = getIdx(); return 8;
      case 0xF9: this.sp = getIdx(); return 10;
      case 0xE3: {
        const lo = this.memRead(this.sp);
        const hi = this.memRead((this.sp + 1) & 0xFFFF);
        const v = getIdx();
        this.memWrite(this.sp, v & 0xFF);
        this.memWrite((this.sp + 1) & 0xFFFF, v >> 8);
        setIdx(lo | (hi << 8));
        return 23;
      }
      default:
        // (IX+d)/(IY+d) or IXH/IXL ops
        if ((op & 0xC0) === 0x40) {
          const dst = (op >> 3) & 7;
          const src = op & 7;
          if (dst === 6 && src !== 6) {
            const a = (getIdx() + ((this.fetch8() << 24) >> 24)) & 0xFFFF;
            this.memWrite(a, this.getReg8(src));
            return 19;
          } else if (src === 6 && dst !== 6) {
            const a = (getIdx() + ((this.fetch8() << 24) >> 24)) & 0xFFFF;
            this.setReg8(dst, this.memRead(a));
            return 19;
          } else {
            const v = this.getReg8(src, getIdx());
            setIdx(this.setReg8(dst, v, getIdx()));
            return 8;
          }
        }
        if ((op & 0xC0) === 0x80) {
          const src = op & 7;
          const aluOp = (op >> 3) & 7;
          if (src === 6) {
            const a = (getIdx() + ((this.fetch8() << 24) >> 24)) & 0xFFFF;
            this.alu(aluOp, this.memRead(a));
            return 19;
          }
          this.alu(aluOp, this.getReg8(src, getIdx()));
          return 8;
        }
        return this.execMain(op);
    }
  }

  step() {
    this.eiPending = false;
    if (this.halted) {
      this.incR();
      return 4;
    }
    this.incR();
    return this.execMain(this.fetch8());
  }

  execMain(op) {
    switch (op) {
      case 0x00: return 4; // NOP
      case 0x08: { let t = this.a; this.a = this.ax; this.ax = t; t = this.f; this.f = this.fx; this.fx = t; return 4; }
      case 0x10: { this.b = (this.b - 1) & 0xFF; const d = (this.fetch8() << 24) >> 24; if (this.b !== 0) { this.pc = (this.pc + d) & 0xFFFF; return 13; } return 8; }
      case 0x18: { const d = (this.fetch8() << 24) >> 24; this.pc = (this.pc + d) & 0xFFFF; return 12; }
      case 0x20: case 0x28: case 0x30: case 0x38: {
        const d = (this.fetch8() << 24) >> 24;
        if (this.cond((op >> 3) & 3)) { this.pc = (this.pc + d) & 0xFFFF; return 12; }
        return 7;
      }

      case 0x01: this.bc = this.fetch16(); return 10;
      case 0x11: this.de = this.fetch16(); return 10;
      case 0x21: this.hl = this.fetch16(); return 10;
      case 0x31: this.sp = this.fetch16(); return 10;

      case 0x02: this.memWrite(this.bc, this.a); return 7;
      case 0x12: this.memWrite(this.de, this.a); return 7;
      case 0x22: { const a = this.fetch16(); this.memWrite(a, this.l); this.memWrite((a + 1) & 0xFFFF, this.h); return 16; }
      case 0x32: this.memWrite(this.fetch16(), this.a); return 13;
      case 0x0A: this.a = this.memRead(this.bc); return 7;
      case 0x1A: this.a = this.memRead(this.de); return 7;
      case 0x2A: { const a = this.fetch16(); this.l = this.memRead(a); this.h = this.memRead((a + 1) & 0xFFFF); return 16; }
      case 0x3A: this.a = this.memRead(this.fetch16()); return 13;

      case 0x03: this.bc = (this.bc + 1) & 0xFFFF; return 6;
      case 0x13: this.de = (this.de + 1) & 0xFFFF; return 6;
      case 0x23: this.hl = (this.hl + 1) & 0xFFFF; return 6;
      case 0x33: this.sp = (this.sp + 1) & 0xFFFF; return 6;
      case 0x0B: this.bc = (this.bc - 1) & 0xFFFF; return 6;
      case 0x1B: this.de = (this.de - 1) & 0xFFFF; return 6;
      case 0x2B: this.hl = (this.hl - 1) & 0xFFFF; return 6;
      case 0x3B: this.sp = (this.sp - 1) & 0xFFFF; return 6;

      case 0x09: this.hl = this.add16(this.hl, this.bc); return 11;
      case 0x19: this.hl = this.add16(this.hl, this.de); return 11;
      case 0x29: this.hl = this.add16(this.hl, this.hl); return 11;
      case 0x39: this.hl = this.add16(this.hl, this.sp); return 11;

      case 0x04: case 0x0C: case 0x14: case 0x1C:
      case 0x24: case 0x2C: case 0x34: case 0x3C: {
        const r = (op >> 3) & 7;
        this.setReg8(r, this.inc8(this.getReg8(r)));
        return r === 6 ? 11 : 4;
      }
      case 0x05: case 0x0D: case 0x15: case 0x1D:
      case 0x25: case 0x2D: case 0x35: case 0x3D: {
        const r = (op >> 3) & 7;
        this.setReg8(r, this.dec8(this.getReg8(r)));
        return r === 6 ? 11 : 4;
      }
      case 0x06: case 0x0E: case 0x16: case 0x1E:
      case 0x26: case 0x2E: case 0x36: case 0x3E: {
        const r = (op >> 3) & 7;
        this.setReg8(r, this.fetch8());
        return r === 6 ? 10 : 7;
      }

      case 0x07: { const c = this.a >> 7; this.a = ((this.a << 1) | c) & 0xFF; this.f = (this.f & 0xC4) | (this.a & 0x28) | c; return 4; }
      case 0x0F: { const c = this.a & 1; this.a = ((this.a >> 1) | (c << 7)) & 0xFF; this.f = (this.f & 0xC4) | (this.a & 0x28) | c; return 4; }
      case 0x17: { const c = this.a >> 7; this.a = ((this.a << 1) | (this.f & 1)) & 0xFF; this.f = (this.f & 0xC4) | (this.a & 0x28) | c; return 4; }
      case 0x1F: { const c = this.a & 1; this.a = ((this.a >> 1) | ((this.f & 1) << 7)) & 0xFF; this.f = (this.f & 0xC4) | (this.a & 0x28) | c; return 4; }
      case 0x27: this.daa(); return 4;
      case 0x2F: this.a ^= 0xFF; this.f = (this.f & 0xC5) | 0x12 | (this.a & 0x28); return 4;
      case 0x37: this.f = (this.f & 0xC4) | 0x01 | (this.a & 0x28); return 4;
      case 0x3F: this.f = (this.f & 0xC4) | ((this.f & 1) ? 0x10 : 0x01) | (this.a & 0x28); return 4;

      case 0x76: this.halted = true; return 4;
      case 0xC3: this.pc = this.fetch16(); return 10;
      case 0xCD: { const a = this.fetch16(); this.push16(this.pc); this.pc = a; return 17; }
      case 0xC9: this.pc = this.pop16(); return 10;
      case 0xD3: this.ioWrite((this.a << 8) | this.fetch8(), this.a); return 11;
      case 0xDB: this.a = this.ioRead((this.a << 8) | this.fetch8()); return 11;
      case 0xD9: {
        let t;
        t = this.b; this.b = this.bx; this.bx = t; t = this.c; this.c = this.cx; this.cx = t;
        t = this.d; this.d = this.dx; this.dx = t; t = this.e; this.e = this.ex; this.ex = t;
        t = this.h; this.h = this.hx; this.hx = t; t = this.l; this.l = this.lx; this.lx = t;
        return 4;
      }
      case 0xEB: { let t = this.d; this.d = this.h; this.h = t; t = this.e; this.e = this.l; this.l = t; return 4; }
      case 0xE3: {
        const lo = this.memRead(this.sp); const hi = this.memRead((this.sp + 1) & 0xFFFF);
        this.memWrite(this.sp, this.l); this.memWrite((this.sp + 1) & 0xFFFF, this.h);
        this.l = lo; this.h = hi; return 19;
      }
      case 0xE9: this.pc = this.hl; return 4;
      case 0xF9: this.sp = this.hl; return 6;
      case 0xF3: this.iff1 = 0; this.iff2 = 0; return 4;
      case 0xFB: this.iff1 = 1; this.iff2 = 1; this.eiPending = true; return 4;

      case 0xC1: this.bc = this.pop16(); return 10;
      case 0xD1: this.de = this.pop16(); return 10;
      case 0xE1: this.hl = this.pop16(); return 10;
      case 0xF1: this.af = this.pop16(); return 10;
      case 0xC5: this.push16(this.bc); return 11;
      case 0xD5: this.push16(this.de); return 11;
      case 0xE5: this.push16(this.hl); return 11;
      case 0xF5: this.push16(this.af); return 11;

      case 0xCB: this.incR(); return this.execCB(this.fetch8());
      case 0xED: return this.execED();
      case 0xDD: return this.execIndex(false);
      case 0xFD: return this.execIndex(true);

      default: {
        if ((op & 0xC0) === 0x40) {
          const dst = (op >> 3) & 7;
          const src = op & 7;
          this.setReg8(dst, this.getReg8(src));
          return (dst === 6 || src === 6) ? 7 : 4;
        }
        if ((op & 0xC0) === 0x80) {
          const src = op & 7;
          this.alu((op >> 3) & 7, this.getReg8(src));
          return src === 6 ? 7 : 4;
        }
        if ((op & 0xC7) === 0xC6) {
          this.alu((op >> 3) & 7, this.fetch8());
          return 7;
        }
        if ((op & 0xC7) === 0xC0) {
          if (this.cond((op >> 3) & 7)) { this.pc = this.pop16(); return 11; }
          return 5;
        }
        if ((op & 0xC7) === 0xC2) {
          const a = this.fetch16();
          if (this.cond((op >> 3) & 7)) this.pc = a;
          return 10;
        }
        if ((op & 0xC7) === 0xC4) {
          const a = this.fetch16();
          if (this.cond((op >> 3) & 7)) { this.push16(this.pc); this.pc = a; return 17; }
          return 10;
        }
        if ((op & 0xC7) === 0xC7) {
          this.push16(this.pc);
          this.pc = op & 0x38;
          return 11;
        }
        return 4;
      }
    }
  }
}
