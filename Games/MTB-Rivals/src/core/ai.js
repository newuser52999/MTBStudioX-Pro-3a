// CPU opponent. Produces the same kind of input a player does (direction + buttons), so it
// plays by the same rules. Deterministic for a given seed. Level 1 (easy) .. 5 (very hard).
import { BTN } from './input.js';

export class Rng {
  constructor(seed = 1) { this.s = seed >>> 0 || 1; }
  next() { let x = this.s; x ^= x << 13; x ^= x >>> 17; x ^= x << 5; this.s = x >>> 0; return this.s / 4294967296; }
}

// Screen direction from a facing-relative one.
const abs = (rel, facing) => (facing > 0 ? rel : rel === 6 ? 4 : rel === 4 ? 6 : rel === 3 ? 1 : rel === 1 ? 3 : rel === 9 ? 7 : rel === 7 ? 9 : rel);
const REL = { F: 6, B: 4, D: 2, U: 8, DF: 3, DB: 1, N: 5 };

export class CpuPlayer {
  constructor(level = 3, seed = 7) {
    this.level = Math.max(1, Math.min(5, level));
    this.rng = new Rng(seed);
    this.script = []; this.wait = 0; this.holdDir = 5; this.holdBtn = 0; this.plan = 'neutral'; this.planT = 0;
  }
  // Queue a special: motion steps then the button.
  queueSpecial(sp, facing) {
    const [steps, btn] = sp.in;
    for (const s of steps) this.script.push({ dir: abs(REL[s], facing), held: 0, n: 2 });
    this.script.push({ dir: abs(REL[steps[steps.length - 1]], facing), held: BTN[btn] | (this.rng.next() < 0.15 ? BTN.BL : 0), n: 2 });
    this.script.push({ dir: 5, held: 0, n: 2 });
  }
  input(me, opp, match) {
    if (this.script.length) {
      const s = this.script[0];
      if (--s.n <= 0) this.script.shift();
      return { dir: s.dir, held: s.held };
    }
    const r = () => this.rng.next();
    const lvl = this.level;
    const dist = Math.abs(opp.x - me.x);
    const f = me.facing;
    const reaction = [0, 0.15, 0.32, 0.5, 0.7, 0.88][lvl];
    if (this.wait > 0) { this.wait--; return { dir: this.holdDir, held: this.holdBtn }; }
    this.holdBtn = 0;
    if (match.phase === 'finaleWait' && match.winner === me) {
      if (r() < 0.02 * lvl) { this.script.push({ dir: 2, held: 0, n: 3 }, { dir: 5, held: 0, n: 2 }, { dir: 2, held: 0, n: 3 }, { dir: abs(6, f), held: 0, n: 2 }, { dir: abs(6, f), held: BTN.HP, n: 2 }); }
      return { dir: 5, held: 0 };
    }
    if (!me.actionable && me.state !== 'air') return { dir: 5, held: 0 };
    const oppAttacking = (opp.state === 'attack' || opp.state === 'special' || opp.state === 'airAttack') && opp.t < (opp.move?.startup ?? 0) + 2;
    const projComing = match.projectiles.some((p) => p.owner === opp && Math.sign(me.x - p.x) === Math.sign(p.vx) && Math.abs(me.x - p.x) < 380);
    // Defence.
    if ((oppAttacking && dist < 260 || projComing) && r() < reaction) {
      if (projComing && r() < 0.3 * lvl / 5) { this.holdDir = abs(9, f); this.wait = 3; return { dir: this.holdDir, held: 0 }; }
      const low = opp.move?.hit === 'low' || opp.move?.anim === 'sweep' || opp.move?.anim === 'lowKick';
      this.holdDir = low ? 2 : 5; this.holdBtn = BTN.BL; this.wait = 12;
      return { dir: this.holdDir, held: BTN.BL };
    }
    // Anti-air.
    if ((opp.state === 'air' || opp.state === 'airAttack') && dist < 230 && opp.vy < 4 && r() < reaction * 0.8) {
      this.script.push({ dir: 2, held: 0, n: 2 }, { dir: 2, held: BTN.HP, n: 3 });
      return { dir: 2, held: 0 };
    }
    // Punish recovery.
    if (opp.state === 'special' && opp.move && opp.t > opp.move.startup + opp.move.active && dist < 180 && r() < reaction) {
      this.script.push({ dir: 2, held: BTN.HP, n: 3 });
      return { dir: 2, held: 0 };
    }
    if (--this.planT <= 0) {
      const x = r();
      this.plan = dist > 500 ? (x < 0.5 ? 'zone' : 'approach') : dist > 200 ? (x < 0.35 ? 'approach' : x < 0.6 ? 'zone' : x < 0.8 ? 'jumpIn' : 'wait') : (x < 0.5 ? 'pressure' : x < 0.7 ? 'throw' : x < 0.85 ? 'back' : 'special');
      this.planT = 20 + Math.floor(r() * 40);
    }
    if (match.teamMode && me.health < me.maxHealth * 0.35 && match.partner(me.side)?.health > me.health && r() < 0.01 * lvl) return { dir: 5, held: BTN.RUN | BTN.BL };
    const sps = me.data.specials;
    // Supers: spend meter when close (Ultimate at 3 bars, Super at 1+), more often on higher levels.
    if (dist < 260 && me.meter >= 1000 && r() < 0.012 * lvl && !match.cine) {
      const kick = me.meter >= 3000 && r() < 0.6;
      for (const s of ['D', 'DF', 'F', 'N', 'D', 'DF', 'F']) this.script.push({ dir: abs(REL[s], f), held: 0, n: 2 });
      this.script.push({ dir: abs(6, f), held: kick ? BTN.HK : BTN.HP, n: 2 }, { dir: 5, held: 0, n: 2 });
      return { dir: 5, held: 0 };
    }
    const pick = (kinds) => { const c = sps.filter((s) => kinds.includes(s.kind) && !s.air); return c.length ? c[Math.floor(r() * c.length)] : null; };
    switch (this.plan) {
      case 'zone': {
        const sp = pick(['projectile']);
        if (sp && r() < 0.06 * lvl && !match.projectiles.some((p) => p.owner === me)) { this.queueSpecial(sp, f); this.planT = 30; }
        return { dir: dist < 420 ? abs(4, f) : 5, held: 0 };
      }
      case 'approach': {
        if (dist < 240) { this.plan = 'pressure'; return { dir: 5, held: 0 }; }
        if (r() < 0.02 * lvl) { const sp = pick(['dash', 'teleport']); if (sp) { this.queueSpecial(sp, f); return { dir: 5, held: 0 }; } }
        return { dir: abs(6, f), held: dist > 500 && me.run > 300 ? BTN.RUN : 0 };
      }
      case 'jumpIn':
        this.plan = 'airborne'; this.planT = 40;
        return { dir: abs(9, f), held: 0 };
      case 'airborne':
        if (me.state === 'air' && dist < 180 && !me.airAttackUsed) return { dir: 5, held: r() < 0.5 ? BTN.HK : BTN.HP };
        return { dir: 5, held: 0 };
      case 'pressure': {
        if (dist > 200) return { dir: abs(6, f), held: 0 };
        const x = r();
        if (x < 0.25) { this.script.push({ dir: 5, held: BTN.LP, n: 3 }, { dir: 5, held: 0, n: 4 }, { dir: 5, held: BTN.LP, n: 3 }, { dir: 5, held: 0, n: 4 }, { dir: 5, held: BTN.HP, n: 3 }); return { dir: 5, held: 0 }; }
        if (x < 0.4) return { dir: 2, held: BTN.HK };
        if (x < 0.55) return { dir: 2, held: BTN.HP };
        if (x < 0.7) return { dir: 5, held: BTN.HK };
        if (x < 0.8) { const sp = pick(['rising', 'spin', 'grab', 'dash']); if (sp) this.queueSpecial(sp, f); return { dir: 5, held: 0 }; }
        return { dir: 5, held: BTN.LK };
      }
      case 'throw':
        if (dist < 100) { this.plan = 'wait'; return { dir: abs(6, f), held: BTN.LP }; }
        return { dir: abs(6, f), held: 0 };
      case 'back': return { dir: abs(4, f), held: 0 };
      case 'special': { const sp = pick(['rising', 'spin', 'dash', 'grab', 'projectile', 'counter']); if (sp) this.queueSpecial(sp, f); this.plan = 'wait'; return { dir: 5, held: 0 }; }
      default: return { dir: 5, held: r() < 0.02 ? BTN.BL : 0 };
    }
  }
}
