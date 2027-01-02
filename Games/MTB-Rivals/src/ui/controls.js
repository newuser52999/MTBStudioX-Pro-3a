// Keyboard (two players), gamepads and touch, all turned into { dir, held } per player.
import { BTN, dirFrom } from '../core/input.js';

export const KEYMAP = [
  { up: 'KeyW', down: 'KeyS', left: 'KeyA', right: 'KeyD', LP: 'KeyU', HP: 'KeyI', LK: 'KeyJ', HK: 'KeyK', BL: 'KeyL', RUN: 'KeyO' },
  { up: 'ArrowUp', down: 'ArrowDown', left: 'ArrowLeft', right: 'ArrowRight', LP: 'Numpad4', HP: 'Numpad5', LK: 'Numpad1', HK: 'Numpad2', BL: 'Numpad0', RUN: 'Numpad6' },
];
// Alternative P2 keys for keyboards without a number pad.
const P2_ALT = { LP: 'BracketLeft', HP: 'BracketRight', LK: 'Semicolon', HK: 'Quote', BL: 'Slash', RUN: 'Period' };

export class Controls {
  constructor(root) {
    this.keys = new Set(); this.touch = { dir: 5, held: 0 }; this.menuEdges = [];
    addEventListener('keydown', (e) => { if (!e.repeat) this.menuEdges.push(e.code); this.keys.add(e.code); if (e.code.startsWith('Arrow') || e.code === 'Space') e.preventDefault(); });
    addEventListener('keyup', (e) => this.keys.delete(e.code));
    addEventListener('blur', () => this.keys.clear());
    this.prevPad = [0, 0];
    this.root = root;
    if ('ontouchstart' in window || navigator.maxTouchPoints > 0) this.buildTouch();
  }
  buildTouch() {
    const wrap = document.createElement('div'); wrap.id = 'touch';
    wrap.innerHTML = `<div class="tpad"><div class="tstick"></div></div>
      <div class="tpause" data-p="1">II</div><div class="tbtns"><b data-b="LP">LP</b><b data-b="HP">HP</b><b data-b="BL">BL</b><b data-b="LK">LK</b><b data-b="HK">HK</b><b data-b="RUN">RUN</b><b data-b="TAG" class="ttag">TAG</b></div>`;
    this.root.appendChild(wrap);
    const pad = wrap.querySelector('.tpad'), stick = wrap.querySelector('.tstick');
    let padId = null;
    const padMove = (t) => {
      const r = pad.getBoundingClientRect(), x = t.clientX - (r.left + r.width / 2), y = t.clientY - (r.top + r.height / 2);
      const dz = r.width * 0.18;
      this.touch.dir = dirFrom(y < -dz, y > dz, x < -dz, x > dz);
      stick.style.transform = `translate(${Math.max(-40, Math.min(40, x))}px, ${Math.max(-40, Math.min(40, y))}px)`;
    };
    pad.addEventListener('touchstart', (e) => { e.preventDefault(); const t = e.changedTouches[0]; padId = t.identifier; padMove(t); }, { passive: false });
    pad.addEventListener('touchmove', (e) => { e.preventDefault(); for (const t of e.changedTouches) if (t.identifier === padId) padMove(t); }, { passive: false });
    const padEnd = (e) => { for (const t of e.changedTouches) if (t.identifier === padId) { padId = null; this.touch.dir = 5; stick.style.transform = ''; } };
    pad.addEventListener('touchend', padEnd); pad.addEventListener('touchcancel', padEnd);
    for (const b of wrap.querySelectorAll('b')) {
      const bit = b.dataset.b === 'TAG' ? BTN.RUN | BTN.BL : BTN[b.dataset.b]; // TAG = Run + Block together
      b.addEventListener('touchstart', (e) => { e.preventDefault(); this.touch.held |= bit; b.classList.add('on'); this.menuEdges.push('Touch' + b.dataset.b); }, { passive: false });
      const up = (e) => { e.preventDefault(); this.touch.held &= ~bit; b.classList.remove('on'); };
      b.addEventListener('touchend', up); b.addEventListener('touchcancel', up);
    }
    wrap.querySelector('.tpause').addEventListener('touchstart', (e) => { e.preventDefault(); this.menuEdges.push('TouchPause'); }, { passive: false });
    this.hasTouch = true;
  }
  showTouch(on) { const t = document.getElementById('touch'); if (t) t.style.display = on ? 'block' : 'none'; }
  pad(i) {
    const p = navigator.getGamepads ? navigator.getGamepads()[i] : null;
    if (!p) return null;
    const b = (k) => p.buttons[k]?.pressed;
    const ax = p.axes[0] || 0, ay = p.axes[1] || 0;
    const dir = dirFrom(b(12) || ay < -0.5, b(13) || ay > 0.5, b(14) || ax < -0.5, b(15) || ax > 0.5);
    let held = 0;
    if (b(2)) held |= BTN.LP; if (b(3)) held |= BTN.HP; if (b(0)) held |= BTN.LK; if (b(1)) held |= BTN.HK;
    if (b(5) || b(4)) held |= BTN.BL; if (b(7) || b(6)) held |= BTN.RUN;
    return { dir, held, start: b(9) };
  }
  read(player) {
    const k = KEYMAP[player], K = (c) => this.keys.has(c);
    const alt = player === 1 ? P2_ALT : {};
    let dir = dirFrom(K(k.up), K(k.down), K(k.left), K(k.right));
    let held = 0;
    for (const n of ['LP', 'HP', 'LK', 'HK', 'BL', 'RUN']) if (K(k[n]) || (alt[n] && K(alt[n]))) held |= BTN[n];
    if (player === 0 && (K('Space'))) held |= BTN.BL;
    const gp = this.pad(player);
    if (gp) { if (gp.dir !== 5) dir = gp.dir; held |= gp.held; }
    if (player === 0 && this.hasTouch) { if (this.touch.dir !== 5) dir = this.touch.dir; held |= this.touch.held; }
    return { dir, held };
  }
  // Menu navigation: edge-triggered actions from any device.
  menu() {
    const out = [];
    const map = { ArrowUp: 'up', KeyW: 'up', ArrowDown: 'down', KeyS: 'down', ArrowLeft: 'left', KeyA: 'left', ArrowRight: 'right', KeyD: 'right',
      Enter: 'ok', KeyU: 'ok', Space: 'ok', Numpad4: 'ok', Escape: 'back', Backspace: 'back', KeyI: 'back', KeyL: 'bl', KeyO: 'run', TouchLP: 'ok', TouchHP: 'back', TouchBL: 'bl', TouchRUN: 'run', KeyJ: 'lk', KeyK: 'hk', TouchLK: 'lk', TouchHK: 'hk' };
    this.lastWasEsc = this.menuEdges.includes('Escape');
    for (const c of this.menuEdges) { if (map[c]) out.push(map[c]); if (c === 'Escape' || c === 'TouchPause') out.push('pause'); }
    this.menuEdges = [];
    for (let i = 0; i < 2; i++) {
      const p = this.pad(i); if (!p) continue;
      const bits = (p.dir === 8 ? 1 : 0) | (p.dir === 2 ? 2 : 0) | (p.dir === 4 ? 4 : 0) | (p.dir === 6 ? 8 : 0) | (p.held & BTN.LP ? 16 : 0) | (p.held & BTN.HP ? 32 : 0) | (p.start ? 64 : 0) | (p.held & BTN.BL ? 128 : 0);
      const edge = bits & ~this.prevPad[i]; this.prevPad[i] = bits;
      if (edge & 1) out.push('up'); if (edge & 2) out.push('down'); if (edge & 4) out.push('left'); if (edge & 8) out.push('right');
      if (edge & 64) out.push('pause');
      if (edge & 16) out.push('ok'); if (edge & 32) out.push('back'); if (edge & 128) out.push('bl');
    }
    return out;
  }
}
