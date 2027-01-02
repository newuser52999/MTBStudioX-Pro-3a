// Input: 8-way direction + 6 buttons, a 64-frame history, and motion detection.
// Pure and deterministic: the same input history always gives the same result.
export const BTN = { LP: 1, HP: 2, LK: 4, HK: 8, BL: 16, RUN: 32 };
export const BTN_NAMES = ['LP', 'HP', 'LK', 'HK', 'BL', 'RUN'];

// Direction uses numpad notation relative to screen: 5 neutral, 6 right, 4 left, 8 up, 2 down.
export function dirFrom(up, down, left, right) {
  const x = (right ? 1 : 0) - (left ? 1 : 0);
  const y = (up ? 1 : 0) - (down ? 1 : 0);
  return 5 + x + y * 3;
}
// Convert a screen direction to "facing-relative": F forward, B back.
export function relDir(d, facing) {
  if (facing > 0) return d;
  const y = Math.floor((d - 1) / 3), x = (d - 1) % 3;
  return y * 3 + (2 - x) + 1;
}
const isDown = (d) => d <= 3;
const isUp = (d) => d >= 7;
const isBack = (d) => d % 3 === 1;

export class InputBuffer {
  constructor(size = 64) { this.size = size; this.dirs = new Array(size).fill(5); this.held = new Array(size).fill(0); this.pressed = new Array(size).fill(0); this.n = 0; }
  push(dir, held) {
    const prevHeld = this.n ? this.held[(this.n - 1) % this.size] : 0;
    const i = this.n % this.size;
    this.dirs[i] = dir; this.held[i] = held; this.pressed[i] = held & ~prevHeld; this.n++;
  }
  // k frames ago (0 = this frame)
  dir(k = 0) { return this.n - 1 - k < 0 ? 5 : this.dirs[(this.n - 1 - k) % this.size]; }
  heldAt(k = 0) { return this.n - 1 - k < 0 ? 0 : this.held[(this.n - 1 - k) % this.size]; }
  pressedAt(k = 0) { return this.n - 1 - k < 0 ? 0 : this.pressed[(this.n - 1 - k) % this.size]; }
  // Was any of `mask` newly pressed within the last `within` frames?
  pressedWithin(mask, within) { for (let k = 0; k < within; k++) if (this.pressedAt(k) & mask) return k; return -1; }
  // Match a motion like ['B','F'] or ['D','DF','F'] within `window` frames.
  // History is collapsed into direction changes (newest first); steps must appear in order.
  // Repeated steps (F,F) need a different direction between them, so holding F is not a dash.
  motion(steps, facing, window = 20) {
    const seq = [];
    for (let k = 0; k < window; k++) {
      const d = relDir(this.dir(k), facing);
      if (!seq.length || seq[seq.length - 1] !== d) seq.push(d);
    }
    const match = (s, d) => (s === 'F' ? d === 6 : s === 'B' ? d === 4 : s === 'D' ? d === 2 : s === 'U' ? isUp(d)
      : s === 'DF' ? d === 3 : s === 'DB' ? d === 1 : false);
    if (!match(steps[steps.length - 1], seq[0]) && !(seq.length > 1 && seq[0] === 5 && match(steps[steps.length - 1], seq[1]))) return false;
    let si = steps.length - 1;
    for (const d of seq) { if (si < 0) break; if (match(steps[si], d)) si--; }
    return si < 0;
  }
  // Charge: held `chargeDir` for at least `frames`, released into `thenDir` recently.
  charge(chargeDir, frames, facing) {
    const test = (s, d) => (s === 'B' ? isBack(d) : s === 'D' ? isDown(d) : false);
    let k = 0; while (k < 10 && !test(chargeDir, relDir(this.dir(k), facing))) k++;
    if (k >= 10) return false;
    let c = 0; while (k + c < this.size && test(chargeDir, relDir(this.dir(k + c), facing))) c++;
    return c >= frames;
  }
}
