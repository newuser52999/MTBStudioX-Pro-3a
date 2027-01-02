// Frame data at 100 simulation steps per second. All distances in world units (~1 cm).
// A move: startup / active / recovery frames, hitboxes relative to the fighter (x forward),
// and what a hit does. Specials come from a shared library tuned per character.

export const H = 'high', M = 'mid', L = 'low', O = 'overhead';

const box = (x, y, w, h) => ({ x, y, w, h });

// Normal moves shared by every fighter (scaled by the fighter's archetype).
export const NORMALS = {
  jab:      { anim: 'jab',      startup: 5,  active: 3, recovery: 9,  dmg: 40,  hit: H, box: box(35, 135, 75, 26), hitstun: 20, blockstun: 12, push: 9, chainable: true },
  cross:    { anim: 'cross',    startup: 8,  active: 4, recovery: 17, dmg: 80,  hit: H, box: box(35, 130, 95, 30), hitstun: 26, blockstun: 16, push: 14, chainable: true },
  snapKick: { anim: 'snapKick', startup: 7,  active: 4, recovery: 14, dmg: 60,  hit: M, box: box(30, 80, 100, 30), hitstun: 22, blockstun: 14, push: 12, chainable: true },
  roundhouse:{anim: 'roundhouse',startup: 11, active: 5, recovery: 22, dmg: 110, hit: H, box: box(30, 125, 115, 35), hitstun: 30, blockstun: 18, push: 26, knockback: 16 },
  lowJab:   { anim: 'lowJab',   startup: 5,  active: 3, recovery: 9,  dmg: 30,  hit: M, box: box(35, 80, 75, 24), hitstun: 18, blockstun: 10, push: 8, crouch: true, chainable: true },
  lowKick:  { anim: 'lowKick',  startup: 6,  active: 3, recovery: 12, dmg: 40,  hit: L, box: box(30, 5, 100, 26), hitstun: 18, blockstun: 11, push: 10, crouch: true },
  uppercut: { anim: 'uppercut', startup: 9,  active: 5, recovery: 32, dmg: 150, hit: M, box: box(25, 90, 70, 110), hitstun: 40, blockstun: 20, push: 6, crouch: true, launch: { vx: 3, vy: 24 } },
  sweep:    { anim: 'sweep',    startup: 9,  active: 4, recovery: 30, dmg: 80,  hit: L, box: box(30, 0, 125, 24), hitstun: 30, blockstun: 16, push: 14, crouch: true, knockdown: true },
  jumpPunch:{ anim: 'jumpPunch',startup: 5,  active: 60, recovery: 0, dmg: 70,  hit: O, box: box(30, 90, 80, 40), hitstun: 24, blockstun: 14, push: 10, air: true },
  jumpKick: { anim: 'jumpKick', startup: 6,  active: 60, recovery: 0, dmg: 90,  hit: O, box: box(25, 50, 100, 40), hitstun: 28, blockstun: 16, push: 14, air: true, airKnock: true },
  throw:    { anim: 'throw',    startup: 7,  active: 3, recovery: 24, dmg: 120, hit: 'throw', box: box(20, 60, 75, 110), throw: true },
};

// Chains ("press in rhythm"): each entry is the button sequence and the moves it produces.
export const CHAINS = {
  striker:  [['LP', 'LP', 'HP'], ['LK', 'LK', 'HK']],
  grappler: [['HP', 'HP', 'LK'], ['LP', 'HK']],
  ninja:    [['LP', 'LK', 'HK'], ['HP', 'LP', 'HP']],
  brute:    [['HP', 'HP'], ['LK', 'HK']],
  mystic:   [['LP', 'LP', 'LK'], ['HP', 'HK']],
};
const CHAIN_MOVE = { LP: 'jab', HP: 'cross', LK: 'snapKick', HK: 'roundhouse' };
export const chainMove = (btn) => CHAIN_MOVE[btn];

// Special-move library. `in`: motion steps (facing-relative) + button. Tuned per character by `p`.
export const SPECIALS = {
  bolt: (p = {}) => ({ kind: 'projectile', anim: 'cast', in: [['B', 'F'], 'HP'], startup: 14, active: 1, recovery: 26,
    proj: { speed: p.speed ?? 11, dmg: p.dmg ?? 90, w: 50, h: 36, y: 125, color: p.color ?? 0x66ccff, life: 240, hitstun: 28, push: 14, arc: 0, count: 1 } }),
  lowBolt: (p = {}) => ({ kind: 'projectile', anim: 'castLow', in: [['D', 'B'], 'LP'], startup: 12, active: 1, recovery: 24,
    proj: { speed: p.speed ?? 9, dmg: p.dmg ?? 70, w: 50, h: 28, y: 20, color: p.color ?? 0xff8844, life: 240, hitstun: 24, push: 12, low: true, count: 1 } }),
  freeze: (p = {}) => ({ kind: 'projectile', anim: 'cast', in: [['D', 'F'], 'LP'], startup: 16, active: 1, recovery: 30,
    proj: { speed: p.speed ?? 8, dmg: 40, w: 44, h: 44, y: 120, color: p.color ?? 0xaaf0ff, life: 260, hitstun: 90, push: 0, freeze: true, count: 1 } }),
  missiles: (p = {}) => ({ kind: 'projectile', anim: 'cast', in: [['D', 'B'], 'HP'], startup: 18, active: 1, recovery: 30,
    proj: { speed: p.speed ?? 9, dmg: p.dmg ?? 22, w: 26, h: 20, y: 170, color: p.color ?? 0xffaa33, life: 220, hitstun: 14, push: 4, count: p.count ?? 8, spread: true, arc: 1 } }),
  teleport: (p = {}) => ({ kind: 'teleport', anim: 'vanish', in: [['D', 'B'], 'LK'], startup: 10, active: 1, recovery: 18, strike: p.strike ?? true, dmg: 90 }),
  dashStrike: (p = {}) => ({ kind: 'dash', anim: 'dashStrike', in: [['B', 'F'], 'LK'], startup: 6, active: 20, recovery: 24, vx: p.vx ?? 18,
    dmg: p.dmg ?? 100, hit: M, box: box(20, 60, 90, 110), hitstun: 30, push: 20, knockback: 18 }),
  rising: (p = {}) => ({ kind: 'rising', anim: 'rising', in: [['F', 'D', 'F'], 'HP'], startup: 4, active: 18, recovery: 36, invuln: 10,
    dmg: p.dmg ?? 110, hit: M, box: box(10, 80, 85, 150), hitstun: 40, push: 4, launch: { vx: 4, vy: 22 }, vy: 20, vx: 3 }),
  groundPound: (p = {}) => ({ kind: 'projectile', anim: 'pound', in: [['D', 'D'], 'HK'], startup: 20, active: 1, recovery: 30,
    proj: { speed: 12, dmg: p.dmg ?? 80, w: 70, h: 30, y: 5, color: p.color ?? 0xccaa77, life: 120, hitstun: 30, push: 10, low: true, knockdown: true, count: 1 } }),
  diveKick: (p = {}) => ({ kind: 'dive', anim: 'diveKick', in: [['D'], 'HK'], air: true, startup: 4, active: 40, recovery: 14, vx: p.vx ?? 12, vy: -16,
    dmg: p.dmg ?? 90, hit: O, box: box(10, 0, 80, 60), hitstun: 28, push: 14 }),
  slide: (p = {}) => ({ kind: 'dash', anim: 'slide', in: [['B', 'F'], 'HK'], startup: 7, active: 24, recovery: 22, vx: p.vx ?? 15,
    dmg: p.dmg ?? 80, hit: L, box: box(20, 0, 110, 30), hitstun: 30, push: 10, knockdown: true }),
  grab: (p = {}) => ({ kind: 'grab', anim: 'grab', in: [['F', 'F'], 'LP'], startup: 8, active: 4, recovery: 34, dmg: p.dmg ?? 170, range: 110 }),
  counter: (p = {}) => ({ kind: 'counter', anim: 'counter', in: [['B', 'B'], 'HP'], startup: 3, active: 30, recovery: 24, dmg: p.dmg ?? 120 }),
  spin: (p = {}) => ({ kind: 'spin', anim: 'spin', in: [['B', 'B'], 'LK'], startup: 8, active: 50, recovery: 26, vx: p.vx ?? 5, hits: p.hits ?? 5,
    dmg: p.dmg ?? 26, hit: M, box: box(-60, 70, 180, 90), hitstun: 16, push: 6 }),
  spear: (p = {}) => ({ kind: 'projectile', anim: 'palm', in: [['B', 'F'], 'LP'], startup: 12, active: 1, recovery: 24,
    proj: { speed: p.speed ?? 16, dmg: p.dmg ?? 80, w: 110, h: 18, y: 130, color: p.color ?? 0x88bbff, life: 90, hitstun: 45, push: 0, stun: true, count: 1, beam: true } }),
  axeToss: (p = {}) => ({ kind: 'projectile', anim: 'cast', in: [['D', 'F'], 'HP'], startup: 15, active: 1, recovery: 28,
    proj: { speed: 10, dmg: p.dmg ?? 100, w: 50, h: 50, y: 140, color: p.color ?? 0xdddddd, life: 200, hitstun: 30, push: 16, spinning: true, count: 1 } }),
  legStorm: (p = {}) => ({ kind: 'spin', anim: 'legStorm', in: [['D', 'B'], 'HK'], startup: 10, active: 40, recovery: 24, vx: 7, hits: 6,
    dmg: 20, hit: L, box: box(0, 0, 140, 60), hitstun: 14, push: 5 }),
};

// Finale (end-of-match showpiece, no gore): D,D,F + HP within the dazed window.
export const FINALE = { in: [['D', 'D', 'F'], 'HP'], frames: 260 };

export function compileSpecial(name, params) {
  const f = SPECIALS[name];
  if (!f) throw new Error('unknown special ' + name);
  const m = f(params || {});
  if (params?.in) m.in = params.in;
  m.name = name;
  return m;
}

// ---- Supers (3-level meter): down-forward twice + punch = Super (1 bar), + kick = Ultimate (3 bars) ----
export const METER_MAX = 3000, BAR = 1000, SUPER_IN = ['D', 'F', 'D', 'F'];
export function makeSupers(data) {
  const sig = data.specials[0], color = data.look.glow;
  const superMove = sig.kind === 'projectile'
    ? { kind: 'superBeam', name: 'super', anim: 'cast', startup: 10, active: 50, recovery: 34,
        proj: { speed: 15, dmg: 42, w: 170, h: 100, y: 115, color, life: 160, hitstun: 22, push: 5, count: 1, hits: 6, every: 6, beam: true, super: true } }
    : { kind: 'superRush', name: 'super', anim: 'dashStrike', startup: 8, active: 40, recovery: 32, vx: 17, hits: 8, dmg: 36, hit: 'mid',
        box: { x: 10, y: 40, w: 125, h: 150 }, hitstun: 20, push: 3, launchLast: { vx: 3, vy: 24 } };
  const ultimate = { kind: 'ultimate', name: 'ultimate', anim: 'dashStrike', startup: 10, active: 22, recovery: 40, vx: 21, dmg: 50, hit: 'mid',
    box: { x: 10, y: 40, w: 115, h: 150 }, hitstun: 40, push: 0, cine: 190, cineDmg: 360, cineHits: 10 };
  return { superMove, ultimate };
}
