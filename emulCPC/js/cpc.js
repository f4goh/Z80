import { Z80 } from './z80.js';
import { b64ToU8, ROM_CPC6128_B64, ROM_CPC464_B64, ROM_AMSDOS_B64 } from './roms_data.js';

// Hardware Gate Array colour table (index 0..31 -> [R, G, B])
const GA_COLOURS = [
  [128,128,128], [128,128,128], [  0,255,128], [255,255,128],
  [  0,  0,128], [255,  0,128], [  0,128,128], [255,128,128],
  [255,  0,128], [255,255,128], [255,255,  0], [255,255,255],
  [255,  0,  0], [255,  0,255], [255,128,  0], [255,128,255],
  [  0,  0,128], [  0,255,128], [  0,255,  0], [  0,255,255],
  [  0,  0,  0], [  0,  0,255], [  0,128,  0], [  0,128,255],
  [128,  0,128], [128,255,128], [128,255,  0], [128,255,255],
  [128,  0,  0], [128,  0,255], [128,128,  0], [128,128,255]
];

export const CPC_W = 768;
export const CPC_H = 272;

export class CPC {
  constructor() {
    this.rom6128 = b64ToU8(ROM_CPC6128_B64); // 32KB: 0..16K OS, 16..32K BASIC
    this.rom464  = b64ToU8(ROM_CPC464_B64);
    this.romAmsdos = b64ToU8(ROM_AMSDOS_B64); // 16KB

    this.model = '6128'; // '6128' or '464'
    this.monitorMode = 0; // 0=Colour, 1=Green, 2=Grey
    this.ram = new Uint8Array(128 * 1024);
    this.fb = new Uint32Array(CPC_W * CPC_H);
    this.palette32 = new Uint32Array(32);

    this.keyboard = new Uint8Array(16).fill(0xFF);
    this.breakpoints = new Set();
    this.hitBreakpoint = null;

    this.dsk = null; // parsed DSK { tracks, sides, trackData }
    this.dskName = '';
    this.autoTypeQueue = [];
    this.autoTypeTimer = 0;
    this.autoHeldKey = null;
    this.sampleRate = 44100;
    this.audioRing = new Float32Array(8192);
    this.readBanks = [null, null, null, null];
    this.writeBanks = [null, null, null, null];

    this.cpu = new Z80(
      (a) => this.memRead(a),
      (a, v) => this.memWrite(a, v),
      (p) => this.ioRead(p),
      (p, v) => this.ioWrite(p, v)
    );

    this.buildPaletteLUT();
    this.reset();
  }

  buildPaletteLUT() {
    for (let i = 0; i < 32; i++) {
      let [r, g, b] = GA_COLOURS[i];
      if (this.monitorMode === 1) {
        const y = (r * 77 + g * 150 + b * 29) >> 8;
        r = y >> 3; g = Math.min(255, y + 20); b = y >> 3;
      } else if (this.monitorMode === 2) {
        const y = (r * 77 + g * 150 + b * 29) >> 8;
        r = y; g = y; b = y;
      }
      this.palette32[i] = (0xFF << 24) | (b << 16) | (g << 8) | r;
    }
  }

  setSampleRate(sr) {
    if (sr > 8000 && sr <= 192000) this.sampleRate = sr;
  }

  setMonitorMode(m) {
    this.monitorMode = m | 0;
    this.buildPaletteLUT();
  }

  setModel(m) {
    this.model = (m === '464') ? '464' : '6128';
    this.reset();
  }

  reset() {
    this.ram.fill(0);
    this.cpu.reset();

    this.ga = {
      pen: 0,
      inks: new Uint8Array(17).fill(20),
      romConfig: 0x00, // lower & upper ROM enabled, mode 0
      ramConfig: 0x00,
      upperRom: 0,
      scrMode: 0,
      intCount: 0,
      vsyncDelay: 0
    };

    this.crtc = {
      regSelect: 0,
      regs: new Uint8Array([63, 40, 46, 142, 38, 0, 25, 30, 0, 7, 0, 0, 0x30, 0, 0, 0, 0, 0]),
      vsync: false
    };

    this.ppi = { portA: 0, portB: 0x1E, portC: 0, ctrl: 0 };

    this.psg = {
      regSelect: 0,
      regs: new Uint8Array(16),
      toneCnt: [0, 0, 0],
      toneOut: [1, 1, 1],
      noiseCnt: 0,
      noiseLfsr: 0x1FFFF,
      envCnt: 0,
      envVol: 15,
      envStep: 0
    };

    // Audio ring buffer reset (keep sampleRate and allocated ring buffer)
    this.audioHead = 0;
    this.audioTail = 0;
    this.audioFrac = 0;
    this.lastAudioSample = 0;

    // Refresh precomputed 16KB memory bank views
    this.updateMemoryMap();

    this.fdc = {
      motor: 0,
      track: 0,
      phase: 0, // 0=cmd, 1=exec, 2=result
      cmd: [],
      cmdLen: 0,
      res: [],
      resIdx: 0,
      data: [],
      dataIdx: 0,
      st0: 0
    };

    this.hitBreakpoint = null;
    this.autoTypeQueue = [];
    this.autoTypeTimer = 0;
    this.audioHead = 0;
    this.audioTail = 0;
    this.updateMemoryMap();
  }

  getLowerRom() {
    return this.model === '464' ? this.rom464 : this.rom6128;
  }

  getUpperRom() {
    if (this.ga.upperRom === 7) return this.romAmsdos;
    const r = this.model === '464' ? this.rom464 : this.rom6128;
    return r.subarray(16384, 32768);
  }

  updateMemoryMap() {
    const r0 = this.ram.subarray(0, 16384);
    const r1 = this.ram.subarray(16384, 32768);
    const r2 = this.ram.subarray(32768, 49152);
    const r3 = this.ram.subarray(49152, 65536);
    this.writeBanks[0] = r0;
    this.writeBanks[1] = r1;
    this.writeBanks[2] = r2;
    this.writeBanks[3] = r3;
    if (this.model === '6128') {
      const cfg = this.ga.ramConfig & 7;
      if (cfg === 1) {
        this.writeBanks[3] = this.ram.subarray(0x10000 + 49152, 0x20000);
      } else if (cfg === 2) {
        for (let b = 0; b < 4; b++) this.writeBanks[b] = this.ram.subarray(0x10000 + b * 16384, 0x10000 + (b + 1) * 16384);
      } else if (cfg === 3) {
        this.writeBanks[1] = r3;
        this.writeBanks[3] = this.ram.subarray(0x10000 + 49152, 0x20000);
      } else if (cfg >= 4) {
        const off = 0x10000 + (cfg - 4) * 16384;
        this.writeBanks[1] = this.ram.subarray(off, off + 16384);
      }
    }
    this.readBanks[0] = !(this.ga.romConfig & 0x04) ? this.getLowerRom().subarray(0, 16384) : this.writeBanks[0];
    this.readBanks[1] = this.writeBanks[1];
    this.readBanks[2] = this.writeBanks[2];
    this.readBanks[3] = !(this.ga.romConfig & 0x08) ? this.getUpperRom() : this.writeBanks[3];
  }

  memRead(addr) {
    return this.readBanks[(addr >> 14) & 3][addr & 0x3FFF];
  }

  memWrite(addr, val) {
    this.writeBanks[(addr >> 14) & 3][addr & 0x3FFF] = val & 0xFF;
  }

  ioRead(port) {
    const hi = (port >> 8) & 0xFF;
    const lo = port & 0xFF;

    // CRTC 6845 (bit 14 == 0 -> 0xBCxx..0xBFxx)
    if ((port & 0x4000) === 0) {
      if ((hi & 3) === 3) return this.crtc.regs[this.crtc.regSelect & 0x1F] || 0;
      return 0xFF;
    }

    // PPI 8255 (bit 11 == 0 -> 0xF4xx..0xF7xx)
    if ((port & 0x0800) === 0) {
      const ppiReg = hi & 3;
      if (ppiReg === 0) {
        // Port A: PSG read if BDIR=0, BC1=1 (portC bits 7:6 == 01)
        const psgMode = (this.ppi.portC >> 6) & 3;
        if (psgMode === 1) {
          if (this.psg.regSelect === 14) {
            return this.keyboard[this.ppi.portC & 0x0F] ?? 0xFF;
          }
          return this.psg.regs[this.psg.regSelect & 0x0F];
        }
        return this.ppi.portA;
      }
      if (ppiReg === 1) {
        // Port B: bit0=VSYNC, bits3:1=111 (Amstrad), bit4=50Hz, bit5=1
        return (this.crtc.vsync ? 1 : 0) | 0x3E;
      }
      if (ppiReg === 2) return this.ppi.portC;
      return 0xFF;
    }

    // FDC uPD765 (0xFB7E=MSR, 0xFB7F=Data)
    if ((port & 0x8580) === 0x8100) {
      if ((lo & 1) === 0) {
        // MSR
        let msr = 0x80; // RQM
        if (this.fdc.phase === 1) msr |= 0x70; // DIO + EXM + CB (0xF0)
        else if (this.fdc.phase === 2) msr |= 0x50; // DIO + CB (0xD0)
        return msr;
      } else {
        if (this.fdc.phase === 1) {
          const b = this.fdc.data[this.fdc.dataIdx++] ?? 0;
          if (this.fdc.dataIdx >= this.fdc.data.length) {
            this.fdc.phase = 2;
            this.fdc.resIdx = 0;
          }
          return b;
        } else if (this.fdc.phase === 2) {
          const b = this.fdc.res[this.fdc.resIdx++] ?? 0;
          if (this.fdc.resIdx >= this.fdc.res.length) {
            this.fdc.phase = 0;
            this.fdc.cmd = [];
          }
          return b;
        }
        return 0xFF;
      }
    }

    return 0xFF;
  }

  ioWrite(port, val) {
    val &= 0xFF;
    const hi = (port >> 8) & 0xFF;
    const lo = port & 0xFF;

    // Gate Array (bits 15:14 == 01 -> 0x7Fxx)
    if ((port & 0xC000) === 0x4000) {
      const fn = (val >> 6) & 3;
      if (fn === 0) {
        this.ga.pen = (val & 0x10) ? 16 : (val & 0x0F);
      } else if (fn === 1) {
        this.ga.inks[this.ga.pen] = val & 0x1F;
      } else if (fn === 2) {
        this.ga.romConfig = val;
        if (val & 0x10) this.ga.intCount = 0;
        this.updateMemoryMap();
      } else if (fn === 3) {
        this.ga.ramConfig = val;
        this.updateMemoryMap();
      }
    }

    // Upper ROM select (bit 13 == 0 -> 0xDFxx)
    if ((port & 0x2000) === 0) {
      this.ga.upperRom = val;
      this.updateMemoryMap();
    }

    // CRTC 6845 (bit 14 == 0 -> 0xBCxx..0xBFxx)
    if ((port & 0x4000) === 0) {
      const r = hi & 3;
      if (r === 0) this.crtc.regSelect = val & 0x1F;
      else if (r === 1) this.crtc.regs[this.crtc.regSelect & 0x1F] = val;
    }

    // PPI 8255 (bit 11 == 0 -> 0xF4xx..0xF7xx)
    if ((port & 0x0800) === 0) {
      const r = hi & 3;
      if (r === 0) {
        this.ppi.portA = val;
        this.updatePsgBus();
      } else if (r === 2) {
        this.ppi.portC = val;
        this.updatePsgBus();
      } else if (r === 3) {
        if (val & 0x80) {
          this.ppi.ctrl = val;
        } else {
          const bit = (val >> 1) & 7;
          if (val & 1) this.ppi.portC |= (1 << bit);
          else this.ppi.portC &= ~(1 << bit);
          this.updatePsgBus();
        }
      }
    }

    // FDC Motor (0xFA7E) & Data (0xFB7F)
    if ((port & 0x8580) === 0x8000) {
      this.fdc.motor = val & 1;
    } else if ((port & 0x8580) === 0x8100 && (lo & 1) === 1) {
      this.fdcWriteData(val);
    }
  }

  updatePsgBus() {
    const mode = (this.ppi.portC >> 6) & 3;
    if (mode === 3) {
      this.psg.regSelect = this.ppi.portA & 0x0F;
    } else if (mode === 2) {
      const r = this.psg.regSelect & 0x0F;
      this.psg.regs[r] = this.ppi.portA;
      if (r === 13) {
        this.psg.envCnt = 0;
        this.psg.envStep = 0;
        this.psg.envVol = (this.ppi.portA & 4) ? 0 : 15;
      }
    }
  }

  // ---- FDC uPD765 & .DSK Parser ----
  loadDSK(u8, name = 'DISK.DSK') {
    const hdr = String.fromCharCode(...u8.subarray(0, 8));
    const ext = hdr === 'EXTENDED';
    const std = hdr === 'MV - CPC';
    if (!ext && !std) return false;

    const numTracks = u8[0x30];
    const numSides = u8[0x31];
    const stdTrackSize = u8[0x32] | (u8[0x33] << 8);
    const tracks = [];
    let off = 256;

    for (let t = 0; t < numTracks; t++) {
      for (let s = 0; s < numSides; s++) {
        const idx = t * numSides + s;
        const tsz = ext ? (u8[0x34 + idx] * 256) : stdTrackSize;
        if (tsz === 0 || off + 256 > u8.length) {
          tracks.push({ sectors: [] });
          off += tsz;
          continue;
        }
        const nsec = u8[off + 0x15];
        const sectors = [];
        let dataOff = off + 256;
        for (let i = 0; i < nsec; i++) {
          const se = off + 0x18 + i * 8;
          const C = u8[se], H = u8[se + 1], R = u8[se + 2], N = u8[se + 3];
          let sz = u8[se + 6] | (u8[se + 7] << 8);
          if (sz === 0) sz = 128 << (N & 7);
          sectors.push({ C, H, R, N, data: u8.subarray(dataOff, dataOff + sz) });
          dataOff += sz;
        }
        tracks.push({ sectors });
        off += tsz;
      }
    }

    this.dsk = { numTracks, numSides, tracks };
    this.dskName = name;
    return true;
  }

  fdcWriteData(val) {
    if (this.fdc.phase !== 0) return;
    this.fdc.cmd.push(val);
    const c = this.fdc.cmd[0] & 0x1F;
    const expected = { 0x03: 3, 0x04: 2, 0x06: 9, 0x07: 2, 0x08: 1, 0x0A: 2, 0x0F: 3 }[c] || 1;
    if (this.fdc.cmd.length < expected) return;

    const cmd = this.fdc.cmd;
    if (c === 0x03) { // Specify
      this.fdc.cmd = [];
    } else if (c === 0x04) { // Sense Drive Status
      const ready = this.dsk ? 0x20 : 0x00;
      const trk0 = this.fdc.track === 0 ? 0x10 : 0x00;
      this.fdc.res = [ready | trk0 | (cmd[1] & 7)];
      this.fdc.resIdx = 0;
      this.fdc.phase = 2;
    } else if (c === 0x07) { // Recalibrate
      this.fdc.track = 0;
      this.fdc.st0 = 0x20 | (cmd[1] & 3);
      this.fdc.cmd = [];
    } else if (c === 0x08) { // Sense Interrupt Status
      this.fdc.res = [this.fdc.st0 || 0x20, this.fdc.track];
      this.fdc.resIdx = 0;
      this.fdc.phase = 2;
    } else if (c === 0x0F) { // Seek
      this.fdc.track = cmd[2];
      this.fdc.st0 = 0x20 | (cmd[1] & 3);
      this.fdc.cmd = [];
    } else if (c === 0x0A) { // Read ID
      const trk = this.dsk?.tracks[this.fdc.track * (this.dsk.numSides || 1)];
      const sec = trk?.sectors[0];
      if (!this.dsk || !sec) {
        this.fdc.res = [0x40, 0x04, 0, this.fdc.track, 0, 0, 2];
      } else {
        this.fdc.res = [0x00, 0x00, 0x00, sec.C, sec.H, sec.R, sec.N];
      }
      this.fdc.resIdx = 0;
      this.fdc.phase = 2;
    } else if (c === 0x06) { // Read Data
      const C = cmd[2], H = cmd[3], R = cmd[4], N = cmd[5], EOT = cmd[6];
      const trk = this.dsk?.tracks[this.fdc.track * (this.dsk.numSides || 1) + (H & 1)];
      const out = [];
      let curR = R;
      let ok = false;
      if (trk) {
        while (true) {
          const sec = trk.sectors.find(s => s.R === curR);
          if (!sec) break;
          ok = true;
          for (let i = 0; i < sec.data.length; i++) out.push(sec.data[i]);
          if (curR === EOT) break;
          curR = (curR + 1) & 0xFF;
          if (out.length > 16384) break;
        }
      }
      if (ok) {
        this.fdc.data = out;
        this.fdc.dataIdx = 0;
        this.fdc.res = [0x00, 0x00, 0x00, C, H, curR, N];
        this.fdc.phase = 1;
      } else {
        this.fdc.res = [0x40, 0x04, 0x00, C, H, R, N];
        this.fdc.resIdx = 0;
        this.fdc.phase = 2;
      }
    } else {
      this.fdc.res = [0x80];
      this.fdc.resIdx = 0;
      this.fdc.phase = 2;
    }
  }

  // ---- Auto-typer ----
  typeString(str, delayFrames = 0) {
    this.autoTypeQueue = str.split('');
    this.autoTypeTimer = delayFrames;
  }

  tickAutoType() {
    if (this.autoTypeTimer > 0) {
      this.autoTypeTimer--;
      if (this.autoTypeTimer === 0 && this.autoHeldKey) {
        const [r, b, sh] = this.autoHeldKey;
        this.setKey(r, b, false);
        if (sh) this.setKey(2, 5, false);
        this.autoHeldKey = null;
        this.autoTypeTimer = 2;
      }
      return;
    }
    if (this.autoTypeQueue.length === 0) return;
    const ch = this.autoTypeQueue.shift();
    const map = CPC.ASCII_MAP[ch.toUpperCase()];
    if (map) {
      const [r, b, sh] = map;
      if (sh) this.setKey(2, 5, true);
      this.setKey(r, b, true);
      this.autoHeldKey = [r, b, sh];
      this.autoTypeTimer = 2;
    }
  }

  setKey(row, bit, down) {
    if (row < 0 || row >= 16) return;
    if (down) this.keyboard[row] &= ~(1 << bit);
    else this.keyboard[row] |= (1 << bit);
  }

  // ---- Frame & Scanline Execution (312 PAL scanlines @ 50Hz) ----
  runFrame(render = true) {
    this.tickAutoType();
    this.hitBreakpoint = null;

    const r1 = Math.min(48, this.crtc.regs[1]);
    const r6 = Math.min(35, this.crtc.regs[6]);
    const r7 = this.crtc.regs[7];
    const r9 = Math.max(1, (this.crtc.regs[9] & 0x1F) + 1);
    const maStart = ((this.crtc.regs[12] & 0x3F) << 8) | this.crtc.regs[13];

    // Approximate CPC visible start (centred in 272 lines)
    const vsyncLine = r7 * r9;
    const dispStart = 36;
    const dispHeight = r6 * r9;

    const hasBp = this.breakpoints.size > 0;
    let cyc = 0;
    for (let sl = 0; sl < 312; sl++) {
      // VSYNC active for ~4 scanlines
      const inVsync = (sl >= vsyncLine && sl < vsyncLine + 4);
      if (inVsync && !this.crtc.vsync) {
        this.ga.vsyncDelay = 2;
      }
      this.crtc.vsync = inVsync;

      // Latch screen mode at HSYNC
      this.ga.scrMode = this.ga.romConfig & 3;

      // Run 256 Z80 T-states (64us @ 4MHz) with cycle carryover
      while (cyc < 256) {
        if (hasBp && this.breakpoints.has(this.cpu.pc)) {
          this.hitBreakpoint = this.cpu.pc;
          return false;
        }
        cyc += this.cpu.step();
      }
      cyc -= 256;

      // Gate Array 52-line interrupt counter
      this.ga.intCount++;
      if (this.ga.vsyncDelay > 0) {
        this.ga.vsyncDelay--;
        if (this.ga.vsyncDelay === 0) {
          if (this.ga.intCount >= 32) {
            this.cpu.irq();
          }
          this.ga.intCount = 0;
        }
      } else if (this.ga.intCount >= 52) {
        this.ga.intCount = 0;
        if (this.cpu.iff1) {
          this.cpu.irq();
        }
      }

      // Render scanline (sl 24..295 -> fb y 0..271)
      const fbY = sl - 24;
      if (render && fbY >= 0 && fbY < CPC_H) {
        this.renderScanline(fbY, sl - dispStart, r1, r9, dispHeight, maStart);
      }
    }
    const exactSamples = this.sampleRate / 50 + this.audioFrac;
    const nSamples = exactSamples | 0;
    this.audioFrac = exactSamples - nSamples;
    this.pushFrameAudio(nSamples);
    return true;
  }

  renderScanline(fbY, vLine, r1, r9, dispHeight, maStart) {
    const rowOff = fbY * CPC_W;
    const borderCol = this.palette32[this.ga.inks[16]];

    if (vLine < 0 || vLine >= dispHeight || r1 === 0) {
      this.fb.fill(borderCol, rowOff, rowOff + CPC_W);
      return;
    }

    const dispW = r1 * 16; // pixels in Mode 2 space (768 max)
    const leftPad = Math.max(0, (CPC_W - dispW) >> 1);
    const rightStart = Math.min(CPC_W, leftPad + dispW);

    if (leftPad > 0) this.fb.fill(borderCol, rowOff, rowOff + leftPad);
    if (rightStart < CPC_W) this.fb.fill(borderCol, rowOff + rightStart, rowOff + CPC_W);

    const charRow = Math.floor(vLine / r9);
    const ra = vLine % r9;
    const maRow = maStart + charRow * r1;
    const pageBase = (maRow & 0x3000) << 2; // &C000, &4000, &8000, &0000
    const raOff = (ra & 7) << 11;
    const mode = this.ga.scrMode;

    let x = leftPad;
    for (let c = 0; c < r1 * 2 && x + 8 <= CPC_W; c++) {
      const ma = maRow + (c >> 1);
      const addr = pageBase | raOff | (((ma & 0x3FF) << 1) | (c & 1));
      const b = this.ram[addr];

      if (mode === 0) {
        const p0 = ((b >> 7) & 1) | ((b >> 2) & 2) | ((b >> 3) & 4) | ((b << 2) & 8);
        const p1 = ((b >> 6) & 1) | ((b >> 1) & 2) | ((b >> 2) & 4) | ((b << 3) & 8);
        const c0 = this.palette32[this.ga.inks[p0]];
        const c1 = this.palette32[this.ga.inks[p1]];
        this.fb[rowOff + x] = c0; this.fb[rowOff + x + 1] = c0;
        this.fb[rowOff + x + 2] = c0; this.fb[rowOff + x + 3] = c0;
        this.fb[rowOff + x + 4] = c1; this.fb[rowOff + x + 5] = c1;
        this.fb[rowOff + x + 6] = c1; this.fb[rowOff + x + 7] = c1;
      } else if (mode === 1) {
        for (let p = 0; p < 4; p++) {
          const idx = (((b >> (7 - p)) & 1)) | (((b >> (3 - p)) & 1) << 1);
          const col = this.palette32[this.ga.inks[idx]];
          this.fb[rowOff + x + p * 2] = col;
          this.fb[rowOff + x + p * 2 + 1] = col;
        }
      } else {
        for (let p = 0; p < 8; p++) {
          const idx = (b >> (7 - p)) & 1;
          this.fb[rowOff + x + p] = this.palette32[this.ga.inks[idx]];
        }
      }
      x += 8;
    }
  }

  // ---- PSG AY-3-8912 Audio Synthesis (ring-buffered per 50Hz frame) ----
  pushFrameAudio(count) {
    const r = this.psg.regs;
    const pA = Math.max(1, ((r[1] & 0x0F) << 8) | r[0]);
    const pB = Math.max(1, ((r[3] & 0x0F) << 8) | r[2]);
    const pC = Math.max(1, ((r[5] & 0x0F) << 8) | r[4]);
    const pN = Math.max(1, r[6] & 0x1F);
    const mixer = r[7];
    const step = 62500 / this.sampleRate;
    const mask = this.audioRing.length - 1;

    for (let i = 0; i < count; i++) {
      this.psg.toneCnt[0] += step;
      if (this.psg.toneCnt[0] >= pA) { this.psg.toneCnt[0] %= pA; this.psg.toneOut[0] ^= 1; }
      this.psg.toneCnt[1] += step;
      if (this.psg.toneCnt[1] >= pB) { this.psg.toneCnt[1] %= pB; this.psg.toneOut[1] ^= 1; }
      this.psg.toneCnt[2] += step;
      if (this.psg.toneCnt[2] >= pC) { this.psg.toneCnt[2] %= pC; this.psg.toneOut[2] ^= 1; }
      this.psg.noiseCnt += step;
      if (this.psg.noiseCnt >= pN * 2) {
        this.psg.noiseCnt %= (pN * 2);
        const bit = ((this.psg.noiseLfsr ^ (this.psg.noiseLfsr >> 3)) & 1);
        this.psg.noiseLfsr = (this.psg.noiseLfsr >> 1) | (bit << 16);
      }
      const nOut = this.psg.noiseLfsr & 1;
      let sum = 0;
      for (let ch = 0; ch < 3; ch++) {
        const tEnable = (mixer & (1 << ch)) === 0;
        const nEnable = (mixer & (8 << ch)) === 0;
        const gate = (!tEnable || this.psg.toneOut[ch]) && (!nEnable || nOut);
        if (gate) {
          const amp = r[8 + ch] & 0x0F;
          sum += amp / 15;
        }
      }
      const next = (this.audioHead + 1) & mask;
      if (next !== this.audioTail) {
        this.audioRing[this.audioHead] = (sum / 3) * 0.35;
        this.audioHead = next;
      }
    }
  }

  generateAudio(out) {
    const mask = this.audioRing.length - 1;
    let last = this.lastAudioSample;
    for (let i = 0; i < out.length; i++) {
      if (this.audioTail !== this.audioHead) {
        last = this.audioRing[this.audioTail];
        this.audioTail = (this.audioTail + 1) & mask;
      }
      out[i] = last;
    }
    this.lastAudioSample = last;
  }

  // ---- Caprice32 v2 .SNA Snapshot Export / Import ----
  exportSNA() {
    const ramKb = this.model === '464' ? 64 : 128;
    const out = new Uint8Array(256 + ramKb * 1024);
    const hdr = 'MV - SNA';
    for (let i = 0; i < 8; i++) out[i] = hdr.charCodeAt(i);
    out[0x10] = 2;
    const c = this.cpu;
    out[0x11] = c.f; out[0x12] = c.a;
    out[0x13] = c.c; out[0x14] = c.b;
    out[0x15] = c.e; out[0x16] = c.d;
    out[0x17] = c.l; out[0x18] = c.h;
    out[0x19] = c.r; out[0x1A] = c.i;
    out[0x1B] = c.iff1; out[0x1C] = c.iff2;
    out[0x1D] = c.ix & 0xFF; out[0x1E] = c.ix >> 8;
    out[0x1F] = c.iy & 0xFF; out[0x20] = c.iy >> 8;
    out[0x21] = c.sp & 0xFF; out[0x22] = c.sp >> 8;
    out[0x23] = c.pc & 0xFF; out[0x24] = c.pc >> 8;
    out[0x25] = c.im;
    out[0x26] = c.fx; out[0x27] = c.ax;
    out[0x28] = c.cx; out[0x29] = c.bx;
    out[0x2A] = c.ex; out[0x2B] = c.dx;
    out[0x2C] = c.lx; out[0x2D] = c.hx;
    out[0x2E] = this.ga.pen;
    for (let i = 0; i < 17; i++) out[0x2F + i] = this.ga.inks[i];
    out[0x40] = this.ga.romConfig;
    out[0x41] = this.ga.ramConfig;
    out[0x42] = this.crtc.regSelect;
    for (let i = 0; i < 18; i++) out[0x43 + i] = this.crtc.regs[i];
    out[0x55] = this.ga.upperRom;
    out[0x56] = this.ppi.portA; out[0x57] = this.ppi.portB;
    out[0x58] = this.ppi.portC; out[0x59] = this.ppi.ctrl;
    out[0x5A] = this.psg.regSelect;
    for (let i = 0; i < 16; i++) out[0x5B + i] = this.psg.regs[i];
    out[0x6B] = ramKb & 0xFF; out[0x6C] = ramKb >> 8;
    out.set(this.ram.subarray(0, ramKb * 1024), 256);
    return out;
  }

  importSNA(u8) {
    if (u8.length < 256 + 65536) return false;
    const hdr = String.fromCharCode(...u8.subarray(0, 8));
    if (hdr !== 'MV - SNA') return false;
    const ramKb = (u8[0x6B] | (u8[0x6C] << 8)) || 64;
    this.model = ramKb > 64 ? '6128' : '464';
    this.ram.fill(0);
    this.ram.set(u8.subarray(256, 256 + Math.min(128, ramKb) * 1024), 0);
    const c = this.cpu;
    c.f = u8[0x11]; c.a = u8[0x12];
    c.c = u8[0x13]; c.b = u8[0x14];
    c.e = u8[0x15]; c.d = u8[0x16];
    c.l = u8[0x17]; c.h = u8[0x18];
    c.r = u8[0x19]; c.i = u8[0x1A];
    c.iff1 = u8[0x1B] ? 1 : 0; c.iff2 = u8[0x1C] ? 1 : 0;
    c.ix = u8[0x1D] | (u8[0x1E] << 8);
    c.iy = u8[0x1F] | (u8[0x20] << 8);
    c.sp = u8[0x21] | (u8[0x22] << 8);
    c.pc = u8[0x23] | (u8[0x24] << 8);
    c.im = u8[0x25] & 3;
    c.fx = u8[0x26]; c.ax = u8[0x27];
    c.cx = u8[0x28]; c.bx = u8[0x29];
    c.ex = u8[0x2A]; c.dx = u8[0x2B];
    c.lx = u8[0x2C]; c.hx = u8[0x2D];
    c.halted = false;
    this.ga.pen = u8[0x2E] & 0x1F;
    for (let i = 0; i < 17; i++) this.ga.inks[i] = u8[0x2F + i] & 0x1F;
    this.ga.romConfig = u8[0x40];
    this.ga.ramConfig = u8[0x41];
    this.ga.scrMode = this.ga.romConfig & 3;
    this.crtc.regSelect = u8[0x42] & 0x1F;
    for (let i = 0; i < 18; i++) this.crtc.regs[i] = u8[0x43 + i];
    this.ga.upperRom = u8[0x55];
    this.ppi.portA = u8[0x56]; this.ppi.portB = u8[0x57];
    this.ppi.portC = u8[0x58]; this.ppi.ctrl = u8[0x59];
    this.psg.regSelect = u8[0x5A] & 0x0F;
    for (let i = 0; i < 16; i++) this.psg.regs[i] = u8[0x5B + i];
    this.updateMemoryMap();
    return true;
  }
}

CPC.ASCII_MAP = {
  A: [8,5,false], B: [6,6,false], C: [7,6,false], D: [7,5,false], E: [7,2,false],
  F: [6,5,false], G: [6,4,false], H: [5,4,false], I: [4,3,false], J: [5,5,false],
  K: [4,5,false], L: [4,4,false], M: [4,6,false], N: [5,6,false], O: [4,2,false],
  P: [3,3,false], Q: [8,3,false], R: [6,2,false], S: [7,4,false], T: [6,3,false],
  U: [5,2,false], V: [6,7,false], W: [7,3,false], X: [7,7,false], Y: [5,3,false],
  Z: [8,7,false],
  '0': [4,0,false], '1': [8,0,false], '2': [8,1,false], '3': [7,1,false],
  '4': [7,0,false], '5': [6,1,false], '6': [6,0,false], '7': [5,1,false],
  '8': [5,0,false], '9': [4,1,false],
  '"': [8,1,true], ' ': [5,7,false], '.': [3,7,false], ',': [4,7,false],
  '/': [3,6,false], '-': [3,1,false], '\r': [2,2,false], '\n': [2,2,false]
};
