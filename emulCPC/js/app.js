import { CPC, CPC_W, CPC_H } from './cpc.js';
import { Z80Monitor, disasmZ80, hex2, hex4 } from './z80_mon.js';
import { b64ToU8 } from './roms_data.js';
import { FRUITY_FRANK_DSK_B64, BASIC_DEMOS_DSK_B64, BASIC_DEMOS } from './media_data.js';

const cpc = new CPC();
const mon = new Z80Monitor(cpc);

const canvas = document.getElementById('screen');
const ctx = canvas.getContext('2d');
const imgData = ctx.createImageData(CPC_W, CPC_H);
const img32 = new Uint32Array(imgData.data.buffer);

const regView = document.getElementById('reg-view');
const disasmView = document.getElementById('disasm-view');
const monOut = document.getElementById('mon-out');
const monIn = document.getElementById('mon-in');
const stState = document.getElementById('st-state');
const stDisk = document.getElementById('st-disk');
const stModel = document.getElementById('st-model');
const selDemo = document.getElementById('sel-demo');
const btnRun = document.getElementById('btn-run');
const btnAudio = document.getElementById('btn-audio');
const dbgPane = document.getElementById('dbg-pane');
const screenWrap = document.getElementById('screen-wrap');

let running = true;
let audioCtx = null;
let audioEnabled = true;

function ensureAudio() {
  if (!audioCtx) {
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return;
    audioCtx = new AC();
    cpc.setSampleRate(audioCtx.sampleRate);
    const node = audioCtx.createScriptProcessor(1024, 0, 1);
    node.onaudioprocess = (ev) => {
      const out = ev.outputBuffer.getChannelData(0);
      if (running && audioEnabled) cpc.generateAudio(out);
      else out.fill(0);
    };
    node.connect(audioCtx.destination);
  }
  if (audioCtx.state === 'suspended') audioCtx.resume();
}

window.addEventListener('pointerdown', ensureAudio, { once: true });
window.addEventListener('keydown', ensureAudio, { once: true });

// Populate 20 BASIC Demos
BASIC_DEMOS.forEach((d, idx) => {
  const opt = document.createElement('option');
  opt.value = idx;
  opt.textContent = `${d.code}: ${d.title}`;
  selDemo.appendChild(opt);
});

function logMon(lines) {
  for (const l of lines) monOut.textContent += l + '\n';
  monOut.scrollTop = monOut.scrollHeight;
}

logMon([
  'CPC_EMUL_WEB — Moniteur Z80 prêt. Tapez ? pour la liste des commandes.',
  'Astuce: cliquez Ex1/Ex2/Ex3 ou tapez "A 8000" pour assembler en direct.'
]);

function updateDebugger() {
  const c = cpc.cpu;
  const fl = (b, ch) => (c.f & b) ? ch : '-';
  const flags = fl(0x80,'S')+fl(0x40,'Z')+fl(0x20,'Y')+fl(0x10,'H')+fl(0x08,'X')+fl(0x04,'P')+fl(0x02,'N')+fl(0x01,'C');
  regView.textContent =
    `PC:${hex4(c.pc)} SP:${hex4(c.sp)} AF:${hex4(c.af)} BC:${hex4(c.bc)}\n` +
    `DE:${hex4(c.de)} HL:${hex4(c.hl)} IX:${hex4(c.ix)} IY:${hex4(c.iy)}\n` +
    `F :[${flags}]  IM${c.im} IFF1=${c.iff1} I=${hex2(c.i)} R=${hex2(c.r)}\n` +
    `GA:MODE=${cpc.ga.scrMode} PEN=${hex2(cpc.ga.pen)} ROM=${cpc.ga.upperRom} CRTC:R1=${cpc.crtc.regs[1]} R6=${cpc.crtc.regs[6]}`;

  let a = c.pc;
  const lines = [];
  for (let i = 0; i < 6; i++) {
    const d = disasmZ80((x) => cpc.memRead(x), a);
    lines.push(`${i === 0 ? '>' : ' '} ${hex4(a)}: ${d.text}`);
    a = (a + d.len) & 0xFFFF;
  }
  disasmView.textContent = lines.join('\n');
}

function renderScreen() {
  img32.set(cpc.fb);
  ctx.putImageData(imgData, 0, 0);
}

function setRunning(r) {
  running = r;
  btnRun.textContent = running ? 'Pause' : 'Run';
  stState.textContent = running ? 'RUNNING' : 'PAUSED';
  stState.className = 'pill ' + (running ? 'run' : 'pause');
  updateDebugger();
}

// Animation loop (50Hz target) + USB Gamepad polling + Live FPS
let lastTime = performance.now();
let accum = 0;
let dbgFrame = 0;
let fpsFrames = 0;
let fpsLast = performance.now();
let lastGpMask = 0;
const stFps = document.getElementById('st-fps');
const stJoy = document.getElementById('st-joy');

function pollGamepad() {
  const gps = navigator.getGamepads ? navigator.getGamepads() : [];
  let mask = 0;
  let gpName = '';
  for (let idx = 0; idx < gps.length; idx++) {
    const gp = gps[idx];
    if (!gp || !gp.connected) continue;
    if (!gpName) gpName = gp.id.slice(0, 24);
    const ax0 = gp.axes[0] ?? 0;
    const ax1 = gp.axes[1] ?? 0;
    const hatX = gp.axes[6] ?? gp.axes[4] ?? 0;
    const hatY = gp.axes[7] ?? gp.axes[5] ?? 0;
    const btn = (i) => !!(gp.buttons[i] && gp.buttons[i].pressed);
    if (btn(12) || ax1 < -0.35 || hatY < -0.35) mask |= 1; // Up
    if (btn(13) || ax1 >  0.35 || hatY >  0.35) mask |= 2; // Down
    if (btn(14) || ax0 < -0.35 || hatX < -0.35) mask |= 4; // Left
    if (btn(15) || ax0 >  0.35 || hatX >  0.35) mask |= 8; // Right
    for (let b = 0; b < Math.min(8, gp.buttons.length); b++) {
      if (gp.buttons[b].pressed) {
        if (b === 1 || b === 3) mask |= 32;
        else mask |= 16;
      }
    }
  }
  if (stJoy) {
    stJoy.textContent = gpName ? `Manette: ${gpName}${mask ? ' [ACTIF]' : ''}` : 'Manette: Aucune';
  }
  if (mask !== lastGpMask) {
    lastGpMask = mask;
    // Pure Joystick 0 (row 9) — do NOT mirror to Space/Cursor keys!
    // Mirroring Fire -> Space causes Fruity Frank to select Keyboard mode and ignore Joystick!
    cpc.setKey(9, 0, !!(mask & 1));
    cpc.setKey(9, 1, !!(mask & 2));
    cpc.setKey(9, 2, !!(mask & 4));
    cpc.setKey(9, 3, !!(mask & 8));
    cpc.setKey(9, 4, !!(mask & 16));
    cpc.setKey(9, 5, !!(mask & 32));
  }
}

let frameMsSum = 0;
function loop(now) {
  const dt = Math.min(40, now - lastTime);
  lastTime = now;
  pollGamepad();
  if (running) {
    accum += dt;
    const steps = Math.min(2, Math.floor(accum / 20));
    if (steps > 0) {
      accum -= steps * 20;
      const t0 = performance.now();
      for (let i = 0; i < steps; i++) {
        const ok = cpc.runFrame(i === steps - 1);
        fpsFrames++;
        if (!ok) {
          setRunning(false);
          logMon([`*** Breakpoint hit at $${hex4(cpc.hitBreakpoint)} ***`]);
          break;
        }
      }
      renderScreen();
      frameMsSum += performance.now() - t0;
      if (!dbgPane.classList.contains('hidden') && (++dbgFrame % 6) === 0) {
        updateDebugger();
      }
    }
  }
  if (now - fpsLast >= 1000) {
    const avgMs = fpsFrames > 0 ? (frameMsSum / fpsFrames).toFixed(1) : '0.0';
    stFps.textContent = `${fpsFrames}.0 Hz (${avgMs}ms)`;
    fpsFrames = 0;
    frameMsSum = 0;
    fpsLast = now;
  }
  requestAnimationFrame(loop);
}
requestAnimationFrame(loop);

// Controls
btnRun.onclick = () => setRunning(!running);
document.getElementById('btn-step').onclick = () => {
  setRunning(false);
  cpc.cpu.step();
  updateDebugger();
};
document.getElementById('btn-reset').onclick = () => {
  cpc.reset();
  setRunning(true);
};

document.getElementById('btn-fruity').onclick = () => {
  cpc.loadDSK(b64ToU8(FRUITY_FRANK_DSK_B64), 'Fruity Frank.dsk');
  stDisk.textContent = 'Disque A: Fruity Frank.dsk';
  cpc.reset();
  cpc.typeString('RUN"FRUITY\r', 75);
  setRunning(true);
  screenWrap.focus();
};

function runSelectedDemo() {
  const d = BASIC_DEMOS[parseInt(selDemo.value, 10) || 0];
  cpc.loadDSK(b64ToU8(BASIC_DEMOS_DSK_B64), 'DEMOS.DSK');
  stDisk.textContent = `Disque A: DEMOS.DSK (${d.code})`;
  cpc.reset();
  cpc.typeString(`RUN"${d.code}\r`, 75);
  setRunning(true);
  screenWrap.focus();
}

document.getElementById('btn-demo').onclick = runSelectedDemo;
selDemo.onchange = runSelectedDemo;

document.getElementById('sel-model').onchange = (e) => {
  cpc.setModel(e.target.value);
  stModel.textContent = e.target.value === '464' ? 'CPC 464 (64K)' : 'CPC 6128 (128K)';
};

document.getElementById('sel-mon').onchange = (e) => {
  cpc.setMonitorMode(parseInt(e.target.value, 10));
  renderScreen();
};

document.getElementById('btn-scanlines').onclick = (e) => {
  const sl = document.getElementById('scanlines');
  sl.classList.toggle('off');
  e.target.classList.toggle('active');
};

document.getElementById('btn-dbg').onclick = (e) => {
  dbgPane.classList.toggle('hidden');
  e.target.classList.toggle('active');
  updateDebugger();
};

btnAudio.onclick = () => {
  ensureAudio();
  audioEnabled = !audioEnabled;
  btnAudio.textContent = audioEnabled ? 'Son: ON' : 'Son: OFF';
  btnAudio.classList.toggle('active', audioEnabled);
};

// File load / Drag & Drop / Save SNA
function handleFile(file) {
  const reader = new FileReader();
  reader.onload = () => {
    const u8 = new Uint8Array(reader.result);
    if (file.name.toLowerCase().endsWith('.sna')) {
      if (cpc.importSNA(u8)) {
        stDisk.textContent = `Snapshot: ${file.name}`;
        renderScreen();
        updateDebugger();
      }
    } else if (cpc.loadDSK(u8, file.name)) {
      stDisk.textContent = `Disque A: ${file.name}`;
    }
  };
  reader.readAsArrayBuffer(file);
}

document.getElementById('file-in').onchange = (e) => {
  if (e.target.files[0]) handleFile(e.target.files[0]);
};

document.getElementById('btn-save-sna').onclick = () => {
  const sna = cpc.exportSNA();
  const blob = new Blob([sna], { type: 'application/octet-stream' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = 'cpc_snapshot.sna';
  a.click();
};

screenWrap.ondragover = (e) => { e.preventDefault(); document.getElementById('drop-overlay').hidden = false; };
screenWrap.ondragleave = () => { document.getElementById('drop-overlay').hidden = true; };
screenWrap.ondrop = (e) => {
  e.preventDefault();
  document.getElementById('drop-overlay').hidden = true;
  if (e.dataTransfer.files[0]) handleFile(e.dataTransfer.files[0]);
};

// Monitor form & Quick Z80 ASM examples
document.getElementById('mon-form').onsubmit = (e) => {
  e.preventDefault();
  const val = monIn.value;
  monIn.value = '';
  logMon([`> ${val}`]);
  const upper = val.trim().toUpperCase();
  if (upper === 'Z' || upper === 'STEP') {
    setRunning(false);
    cpc.cpu.step();
    updateDebugger();
    logMon(mon.exec('R'));
    return;
  }
  if (upper.startsWith('G')) {
    const p = upper.split(/\s+/)[1];
    if (p) cpc.cpu.pc = parseInt(p.replace(/^(\$|#|&)/, ''), 16) & 0xFFFF;
    setRunning(true);
    return;
  }
  logMon(mon.exec(val));
  updateDebugger();
};

document.querySelectorAll('[data-asm]').forEach((btn) => {
  btn.onclick = () => {
    const kind = btn.dataset.asm;
    const seq = {
      ok: ['A 8000', 'LD A, 4F', 'CALL BB5A', 'LD A, 4B', 'CALL BB5A', 'RET', ''],
      border: ['A 8100', 'LD B, 06', 'LD C, 06', 'CALL BC38', 'RET', ''],
      fill: ['A 8200', 'LD HL, C000', 'LD DE, C001', 'LD BC, 3FFF', 'LD (HL), FF', 'LDIR', 'RET', '']
    }[kind];
    const addr = kind === 'ok' ? '8000' : kind === 'border' ? '8100' : '8200';
    for (const line of seq) logMon(mon.exec(line));
    logMon([`Prêt! Tapez "G ${addr}" ou sous BASIC: CALL &${addr}`]);
    updateDebugger();
  };
});

// Tabs (Moniteur Z80 / Exemples ASM Z80)
const tabMon = document.getElementById('tab-mon');
const tabAsm = document.getElementById('tab-asm');
document.querySelectorAll('.tab-btn').forEach((btn) => {
  btn.onclick = () => {
    document.querySelectorAll('.tab-btn').forEach(b => b.classList.remove('active'));
    btn.classList.add('active');
    const isAsm = btn.dataset.tab === 'asm';
    tabMon.hidden = isAsm;
    tabAsm.hidden = !isAsm;
  };
});

const ASM_EXAMPLES = [
  {
    title: '1. Afficher "OK" (Firmware TXT OUTPUT &BB5A)',
    desc: 'Affiche "OK" à l\'écran puis retourne au BASIC (CALL &8000).',
    addr: '8000',
    lines: ['LD A, 4F', 'CALL BB5A', 'LD A, 4B', 'CALL BB5A', 'RET']
  },
  {
    title: '2. Bordure Rouge via Firmware (&BC38)',
    desc: 'Appelle SCR SET BORDER (&BC38) avec encre 6 (rouge). Lancez CALL &8100.',
    addr: '8100',
    lines: ['LD B, 06', 'LD C, 06', 'CALL BC38', 'RET']
  },
  {
    title: '3. Remplir la Mémoire Vidéo (&C000-&FFFF)',
    desc: 'Utilise LDIR pour remplir les 16 Ko de l\'écran avec &FF. Lancez CALL &8200.',
    addr: '8200',
    lines: ['LD HL, C000', 'LD DE, C001', 'LD BC, 3FFF', 'LD (HL), FF', 'LDIR', 'RET']
  },
  {
    title: '4. Changer le Mode Vidéo (Firmware &BC0E)',
    desc: 'Passe en Mode 0 (160x200, 16 couleurs) via SCR SET MODE. Lancez CALL &8300.',
    addr: '8300',
    lines: ['LD A, 00', 'CALL BC0E', 'RET']
  },
  {
    title: '5. Attente VSYNC + Effet Barre (&BD19)',
    desc: 'Trace une bande dans la 1ère ligne vidéo (&C000) après synchronisation VSYNC.',
    addr: '8400',
    lines: ['CALL BD19', 'LD HL, C000', 'LD B, 50', 'LD (HL), AA', 'INC HL', 'DJNZ 8407', 'RET']
  }
];

const asmView = document.getElementById('asm-examples-view');
ASM_EXAMPLES.forEach((ex) => {
  const card = document.createElement('div');
  card.className = 'asm-card';
  const codeText = `A ${ex.addr}\n` + ex.lines.join('\n');
  card.innerHTML = `
    <div class="asm-card-hdr">
      <span class="asm-card-title">${ex.title}</span>
      <span>
        <button class="btn xs copy-btn">Copier</button>
        <button class="btn xs run-btn">Assembler</button>
      </span>
    </div>
    <div class="asm-card-desc">${ex.desc}</div>
    <pre class="asm-code">${codeText}</pre>
  `;
  card.querySelector('.copy-btn').onclick = () => {
    navigator.clipboard?.writeText(codeText);
  };
  card.querySelector('.run-btn').onclick = () => {
    logMon(mon.exec(`A ${ex.addr}`));
    for (const l of ex.lines) logMon(mon.exec(l));
    logMon(mon.exec(''));
    logMon([`Assemblé en $${ex.addr}! Exécutez CALL &${ex.addr} sous BASIC ou "G ${ex.addr}".`]);
    document.querySelector('.tab-btn[data-tab="mon"]').click();
    updateDebugger();
  };
  asmView.appendChild(card);
});

// Keyboard mapping (QWERTY + Arrows/Joystick)
const CODE_MAP = {
  KeyA:[8,5], KeyB:[6,6], KeyC:[7,6], KeyD:[7,5], KeyE:[7,2], KeyF:[6,5], KeyG:[6,4],
  KeyH:[5,4], KeyI:[4,3], KeyJ:[5,5], KeyK:[4,5], KeyL:[4,4], KeyM:[4,6], KeyN:[5,6],
  KeyO:[4,2], KeyP:[3,3], KeyQ:[8,3], KeyR:[6,2], KeyS:[7,4], KeyT:[6,3], KeyU:[5,2],
  KeyV:[6,7], KeyW:[7,3], KeyX:[7,7], KeyY:[5,3], KeyZ:[8,7],
  Digit0:[4,0], Digit1:[8,0], Digit2:[8,1], Digit3:[7,1], Digit4:[7,0],
  Digit5:[6,1], Digit6:[6,0], Digit7:[5,1], Digit8:[5,0], Digit9:[4,1],
  Enter:[2,2], Space:[5,7], Backspace:[9,7], ShiftLeft:[2,5], ShiftRight:[2,5],
  ControlLeft:[2,7], Tab:[8,4], Escape:[8,2], Period:[3,7], Comma:[4,7], Slash:[3,6],
  Semicolon:[3,5], Quote:[3,2], Minus:[3,1], Equal:[3,4], BracketLeft:[2,1], BracketRight:[2,3],
  ArrowUp:[0,0], ArrowRight:[0,1], ArrowDown:[0,2], ArrowLeft:[1,0],
  Numpad0:[1,7], Numpad1:[1,5], Numpad2:[1,6], Numpad3:[0,5], Numpad4:[2,4],
  Numpad5:[1,4], Numpad6:[0,4], Numpad7:[1,2], Numpad8:[1,3], Numpad9:[0,3]
};

window.addEventListener('keydown', (e) => {
  if (e.code === 'F9') { e.preventDefault(); document.getElementById('btn-dbg').click(); return; }
  if (document.activeElement === monIn) return;
  if (e.code === 'ControlRight') { e.preventDefault(); cpc.setKey(9, 4, true); return; }
  const m = CODE_MAP[e.code];
  if (m) {
    e.preventDefault();
    cpc.setKey(m[0], m[1], true);
    // Mirror Arrow keys to Joystick 0 (row 9), keep Space strictly pure CPC Space!
    if (e.code === 'ArrowUp') cpc.setKey(9, 0, true);
    if (e.code === 'ArrowDown') cpc.setKey(9, 1, true);
    if (e.code === 'ArrowLeft') cpc.setKey(9, 2, true);
    if (e.code === 'ArrowRight') cpc.setKey(9, 3, true);
  }
});

window.addEventListener('keyup', (e) => {
  if (e.code === 'ControlRight') { cpc.setKey(9, 4, false); return; }
  const m = CODE_MAP[e.code];
  if (m) {
    cpc.setKey(m[0], m[1], false);
    if (e.code === 'ArrowUp') cpc.setKey(9, 0, false);
    if (e.code === 'ArrowDown') cpc.setKey(9, 1, false);
    if (e.code === 'ArrowLeft') cpc.setKey(9, 2, false);
    if (e.code === 'ArrowRight') cpc.setKey(9, 3, false);
  }
});
