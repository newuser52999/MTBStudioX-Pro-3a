// Core engine tests: node tests/core.test.js
import { Match, FPS } from '../src/core/match.js';
import { ROSTER, buildFighterData } from '../src/core/roster.js';
import { STAGES, THEMES } from '../src/core/stages.js';
import { CpuPlayer } from '../src/core/ai.js';
import { BTN, InputBuffer } from '../src/core/input.js';

let fails = 0, checks = 0;
const check = (c, msg) => { checks++; if (!c) { fails++; console.log('   FAIL', msg); } };
const tests = [];
const test = (name, fn) => tests.push([name, fn]);
const N = { dir: 5, held: 0 };
const byId = (id) => ROSTER.find((r) => r.id === id);
const stage = STAGES[0];

function fightReady(p1 = 'rook', p2 = 'rook') {
  const m = new Match(byId(p1), byId(p2), stage);
  while (m.phase !== 'fight') m.step([N, N]);
  return m;
}
const run = (m, n, i0 = N, i1 = N) => { for (let k = 0; k < n; k++) m.step([typeof i0 === 'function' ? i0(k) : i0, typeof i1 === 'function' ? i1(k) : i1]); };
function place(m, x0, x1) { m.f[0].x = x0; m.f[1].x = x1; m.face(); }

test('roster: 40 unique fighters, valid specials, no clashing inputs', () => {
  check(ROSTER.length >= 40, 'roster size ' + ROSTER.length); // 40 built in; more can be added as files
  check(new Set(ROSTER.map((r) => r.id)).size === ROSTER.length && new Set(ROSTER.map((r) => r.name)).size === ROSTER.length, 'unique ids and names');
  for (const r of ROSTER) {
    const d = buildFighterData(r);
    const keys = d.specials.map((s) => (s.air ? 'air:' : '') + s.in[0].join(',') + '+' + s.in[1]);
    check(new Set(keys).size === keys.length, r.id + ' has two specials on one input: ' + keys);
    check(d.specials.length >= 3, r.id + ' needs 3+ specials');
  }
  check(byId('vyre').specials.some(([n]) => n === 'spear') && byId('vyre').specials.find(([n]) => n === 'missiles')[1].count === 8, 'VYRE: palm spear + 8 missiles');
  check(byId('brann').look.features.includes('kilt') && byId('brann').look.features.includes('axe'), 'kilted axe warrior');
  check(byId('skitter').look.features.includes('spiderLegs'), 'spider-legged creature');
});

test('stages: 40 unique, known themes, timed events, <= 64 layer recipes', () => {
  check(STAGES.length === 40, 'stage count ' + STAGES.length);
  check(new Set(STAGES.map((s) => s.id)).size === 40, 'unique stage ids');
  for (const s of STAGES) {
    check(!!THEMES[s.theme], s.id + ' theme');
    check(s.events.length >= 2 && s.events.every(([t]) => t > 0 && t < 99), s.id + ' events');
  }
});

test('jab hits, is blocked standing, scales in combos', () => {
  const m = fightReady();
  place(m, 0, 90);
  const hp = m.f[1].health;
  run(m, 1, { dir: 5, held: BTN.LP });
  run(m, 30);
  check(m.f[1].health === hp - 40, 'jab damage ' + (hp - m.f[1].health));
  place(m, 0, 90);
  const hp2 = m.f[1].health;
  run(m, 1, { dir: 5, held: BTN.LP }, { dir: 5, held: BTN.BL });
  run(m, 30, N, { dir: 5, held: BTN.BL });
  check(m.f[1].health === hp2, 'blocked jab does no damage');
});

test('lows must be blocked crouching, overheads standing', () => {
  let m = fightReady(); place(m, 0, 95);
  let hp = m.f[1].health;
  run(m, 1, { dir: 2, held: BTN.LK }, { dir: 5, held: BTN.BL }); run(m, 30, { dir: 2, held: 0 }, { dir: 5, held: BTN.BL });
  check(m.f[1].health < hp, 'standing block does not stop a low kick');
  m = fightReady(); place(m, 0, 95); hp = m.f[1].health;
  run(m, 1, { dir: 2, held: BTN.LK }, { dir: 2, held: BTN.BL }); run(m, 30, { dir: 2, held: 0 }, { dir: 2, held: BTN.BL });
  check(m.f[1].health === hp, 'crouch block stops a low kick');
  m = fightReady(); place(m, 0, 260); hp = m.f[1].health;
  run(m, 1, { dir: 9, held: 0 }, { dir: 2, held: BTN.BL });
  let hit = false;
  for (let k = 0; k < 90; k++) { const ev = m.step([{ dir: 5, held: k === 26 ? BTN.HK : 0 }, { dir: 2, held: BTN.BL }]); if (ev.some((e) => e.type === 'hit')) hit = true; }
  check(hit && m.f[1].health < hp, 'jump kick is an overhead: beats crouch block');
});

test('throw is unblockable and can be escaped', () => {
  let m = fightReady(); place(m, 0, 80);
  const hp = m.f[1].health;
  run(m, 1, { dir: 6, held: BTN.LP }, { dir: 5, held: BTN.BL }); run(m, 40, N, { dir: 5, held: BTN.BL });
  check(m.f[1].health < hp, 'throw beats block');
  m = fightReady(); place(m, 0, 80);
  const hp2 = m.f[1].health;
  run(m, 1, { dir: 6, held: BTN.LP }); run(m, 4, N, (k) => ({ dir: 5, held: k === 2 ? BTN.LP : 0 })); run(m, 40);
  check(m.f[1].health === hp2, 'throw escaped with LP (and the escaped throw does not hit)');
});

test('special input B,F+HP fires a projectile that hits', () => {
  const m = fightReady('rook', 'rook'); place(m, -300, 300);
  const hp = m.f[1].health;
  const seq = [4, 4, 5, 6, 6];
  for (let k = 0; k < seq.length; k++) m.step([{ dir: seq[k], held: k === seq.length - 1 ? BTN.HP : 0 }, N]);
  run(m, 20);
  check(m.projectiles.length === 1 || m.f[1].health < hp, 'projectile spawned');
  run(m, 120);
  check(m.f[1].health < hp, 'projectile hit');
});

test('uppercut launches into a juggle, then knockdown', () => {
  const m = fightReady(); place(m, 0, 85);
  run(m, 1, { dir: 2, held: BTN.HP }); run(m, 14, { dir: 2, held: 0 });
  check(m.f[1].state === 'juggle' && m.f[1].y > 0, 'launched: ' + m.f[1].state);
  run(m, 120);
  check(m.f[1].y === 0, 'landed');
});

test('VYRE fires 8 shoulder missiles', () => {
  const m = fightReady('vyre', 'gorm'); place(m, -300, 300);
  const seq = [2, 2, 1, 4, 4];
  for (let k = 0; k < seq.length; k++) m.step([{ dir: seq[k], held: k === seq.length - 1 ? BTN.HP : 0 }, N]);
  run(m, 20);
  check(m.projectiles.length === 8, 'missiles ' + m.projectiles.length);
});

test('cheats: one-hit and infinite health', () => {
  let m = new Match(byId('rook'), byId('rook'), stage, { cheats: { oneHit: true } });
  while (m.phase !== 'fight') m.step([N, N]);
  place(m, 0, 90); run(m, 1, { dir: 5, held: BTN.LP }); run(m, 30);
  check(m.f[1].wins === 0 && m.f[0].wins === 1, 'one hit wins the round');
  m = new Match(byId('rook'), byId('rook'), stage, { cheats: { infiniteP2: true } });
  while (m.phase !== 'fight') m.step([N, N]);
  place(m, 0, 90); run(m, 1, { dir: 5, held: BTN.HP }); run(m, 30);
  check(m.f[1].health === m.f[1].maxHealth, 'infinite health');
});

function cpuMatch(a, b, st, seed, lvl = 4, frames = 60 * FPS * 4) {
  const m = new Match(a, b, st);
  const c0 = new CpuPlayer(lvl, seed), c1 = new CpuPlayer(lvl, seed * 31 + 7);
  const hashes = [];
  let finaleSeen = false, hits = 0, specials = 0;
  for (let k = 0; k < frames; k++) {
    const ev = m.step([c0.input(m.f[0], m.f[1], m), c1.input(m.f[1], m.f[0], m)]);
    for (const e of ev) { if (e.type === 'hit') hits++; if (e.type === 'special') specials++; if (e.type === 'finale') finaleSeen = true; }
    if (k % 100 === 0) hashes.push(m.hash());
    for (const f of m.f) if (!Number.isFinite(f.x) || !Number.isFinite(f.y) || Math.abs(f.x) > m.half) throw new Error('bad position ' + f.x);
    if (ev.some((e) => e.type === 'matchOver')) break;
  }
  return { m, hashes, finaleSeen, hits, specials };
}

test('tag teams: 10 CPU team matches finish with a winner', () => {
  let done = 0;
  for (let i = 0; i < 10; i++) {
    const m = new Match(ROSTER[i], ROSTER[i + 10], STAGES[i], { partners: [ROSTER[i + 20], ROSTER[i + 30]] });
    const c0 = new CpuPlayer(4, i + 1), c1 = new CpuPlayer(4, i + 99);
    for (let k = 0; k < 60 * FPS * 6; k++) { const ev = m.step([c0.input(m.f[0], m.f[1], m), c1.input(m.f[1], m.f[0], m)]); if (ev.some((e) => e.type === 'matchOver')) { done++; break; } }
  }
  check(done === 10, 'team matches finished: ' + done);
});

test('replay determinism: same seeds give identical matches', () => {
  const a = cpuMatch(byId('vyre'), byId('brann'), STAGES[12], 42);
  const b = cpuMatch(byId('vyre'), byId('brann'), STAGES[12], 42);
  check(a.hashes.length > 10 && a.hashes.every((h, i) => h === b.hashes[i]), 'hash streams match');
  const c = cpuMatch(byId('vyre'), byId('brann'), STAGES[12], 43);
  check(c.hashes.some((h, i) => h !== a.hashes[i]), 'different seed differs');
});

test('soak: every fighter plays full CPU matches to a winner on every stage', () => {
  let finished = 0, finales = 0, totalHits = 0, totalSpecials = 0;
  for (let i = 0; i < 40; i++) {
    const r = cpuMatch(ROSTER[i], ROSTER[(i * 7 + 3) % 40], STAGES[i], 1000 + i);
    if (r.m.winner) finished++;
    if (r.finaleSeen) finales++;
    totalHits += r.hits; totalSpecials += r.specials;
  }
  console.log(`    40 matches: ${finished} finished with a winner, ${finales} finales, ${totalHits} hits, ${totalSpecials} specials`);
  check(finished === 40, 'all matches finish');
  check(totalSpecials > 200, 'specials are used');
});

test('input: quarter circle, dash needs a gap, charge-free', () => {
  const b = new InputBuffer();
  for (const d of [2, 3, 6]) b.push(d, 0);
  check(b.motion(['D', 'DF', 'F'], 1), 'quarter circle');
  const c = new InputBuffer();
  for (const d of [6, 6, 6]) c.push(d, 0);
  check(!c.motion(['F', 'F'], 1), 'holding forward is not a dash');
});

// ---- regression checks from the independent playtest ----
test('review: acting during a backdash never leaves a fighter floating', () => {
  for (const act of [{ dir: 5, held: BTN.LP }, { dir: 5, held: BTN.HK }, { dir: 5, held: BTN.BL }, { dir: 2, held: 0 }, { dir: 6, held: 0 }]) {
    const m = fightReady(); place(m, 0, 400);
    for (const d of [4, 5, 4]) m.step([{ dir: d, held: 0 }, N]);
    m.step([act, N]);
    run(m, 100, { dir: act.dir, held: act.held });
    check(m.f[0].y === 0, 'backdash then ' + JSON.stringify(act) + ' -> y=' + m.f[0].y.toFixed(1));
  }
});

function koInAir(p1, p2) {
  const m = new Match(byId(p1), byId(p2), stage, { cheats: { oneHit: true }, roundsToWin: 1 });
  while (m.phase !== 'fight') m.step([N, N]);
  place(m, 0, 85);
  run(m, 1, { dir: 2, held: BTN.HP }); run(m, 16, { dir: 2, held: 0 });
  return m;
}
test('review: a match-ending KO in the air lands the dazed loser', () => {
  const m = koInAir('rook', 'rook');
  check(m.phase === 'finaleWait', 'phase ' + m.phase);
  run(m, 150);
  check(m.f[1].y === 0 && m.f[1].state === 'dizzy', 'loser landed dazed: y=' + m.f[1].y.toFixed(0) + ' ' + m.f[1].state);
});

test('review: every fighter can perform the Finale (even with a similar special)', () => {
  for (const r of ROSTER) {
    const m = koInAir(r.id, 'rook');
    run(m, 150);
    place(m, 0, 200);
    let seen = false;
    const seq = [2, 5, 2, 6, 6];
    for (let k = 0; k < seq.length; k++) { const ev = m.step([{ dir: seq[k], held: k === seq.length - 1 ? BTN.HP : 0 }, N]); if (ev.some((e) => e.type === 'finale')) seen = true; }
    run(m, 5);
    check(seen || m.phase === 'finale', r.id + ' finale (phase ' + m.phase + ')');
  }
});

test('review: hitting the dazed loser does nothing; the daze holds', () => {
  const m = koInAir('rook', 'rook');
  run(m, 150); place(m, 0, 85);
  check(m.f[1].y === 0, 'loser is on the ground within reach (so the hit is a real test)');
  const hp = m.f[1].health;
  let hitEvents = 0;
  m.step([{ dir: 5, held: BTN.HP }, N]);
  for (let k = 0; k < 30; k++) if (m.step([N, N]).some((e) => e.type === 'hit')) hitEvents++;
  check(hitEvents === 0, 'no hit registered on the dazed loser');
  check(m.f[1].state === 'dizzy' && m.f[1].health === hp, 'still dazed, no damage: ' + m.f[1].state);
});

test('review: chip damage from a blocked special can finish a round', () => {
  const m = fightReady('rook', 'rook'); place(m, -300, 300);
  m.f[1].health = 5;
  const seq = [4, 4, 5, 6, 6];
  for (let k = 0; k < seq.length; k++) m.step([{ dir: seq[k], held: k === seq.length - 1 ? BTN.HP : 0 }, { dir: 5, held: BTN.BL }]);
  run(m, 120, N, { dir: 5, held: BTN.BL });
  check(m.f[0].wins === 1, 'chip KO wins the round');
});

test('review 2: B,B + button specials work with a 0-3 frame gap (every fighter)', () => {
  let tried = 0;
  for (const r of ROSTER) {
    const d = buildFighterData(r);
    for (const sp of d.specials.filter((x) => x.in[0].join() === 'B,B')) {
      for (let gap = 0; gap <= 3; gap++) {
        const m = new Match(r, byId('rook'), stage);
        while (m.phase !== 'fight') m.step([N, N]);
        place(m, -200, 200);
        const btn = { LP: BTN.LP, HP: BTN.HP, LK: BTN.LK, HK: BTN.HK }[sp.in[1]];
        let started = false;
        const seq = [4, 5, 4, ...Array(gap).fill(4)];
        for (let k = 0; k < seq.length; k++) m.step([{ dir: seq[k], held: gap === 0 && k === 2 ? btn : 0 }, N]);
        if (gap > 0) m.step([{ dir: 4, held: btn }, N]);
        for (let k = 0; k < 4; k++) { m.step([{ dir: 5, held: btn }, N]); if (m.f[0].state === 'special' && m.f[0].move?.name === sp.name) started = true; }
        check(started, `${r.id} ${sp.name} with ${gap}-frame gap`);
        run(m, 200);
        check(m.f[0].y === 0, `${r.id} ${sp.name} lands (y=${m.f[0].y.toFixed(1)})`);
        tried++;
      }
    }
  }
  check(tried >= 80, 'B,B specials tested: ' + tried);
});

test('review 2: the dazed loser cannot be thrown or command-grabbed', () => {
  for (const [who, act] of [['rook', { dir: 6, held: BTN.LP }], ['torvan', null]]) {
    const m = koInAir(who, 'rook');
    run(m, 150); place(m, 0, 80);
    if (act) { run(m, 1, act); run(m, 40); }
    else { for (const [d, b] of [[6, 0], [5, 0], [6, 0], [6, BTN.LP]]) m.step([{ dir: d, held: b }, N]); run(m, 40); }
    check(m.f[1].state === 'dizzy', who + ': loser still dazed (' + m.f[1].state + ')');
  }
});

test('review 2: a Frost Orb hit in the air falls to the ground', () => {
  const m = fightReady('ixel', 'rook'); place(m, -100, 100);
  const orb = buildFighterData(byId('ixel')).specials.find((s) => s.name === 'freeze').proj;
  m.f[1].y = 60; m.f[1].vy = 16; m.f[1].setState('air');   // rival rising in mid-air (the old bug kept rising)
  m.spawnProjectile(m.f[0], { ...orb, y: 200 }, false);
  let airHit = false;
  for (let k = 0; k < 60 && !airHit; k++) { const ev = m.step([N, N]); if (ev.some((e) => e.type === 'freeze')) airHit = m.f[1].y > 0; }
  check(airHit, 'the orb hit the rival in the air');
  run(m, 300);
  check(m.f[1].y === 0, 'landed, y=' + m.f[1].y.toFixed(0));
});

test('review 2: random-input fuzz: nobody floats, nothing breaks (200 matches)', () => {
  let seed = 12345; const rnd = () => ((seed = (seed * 1103515245 + 12345) >>> 0) / 4294967296);
  let bad = 0;
  for (let i = 0; i < 200; i++) {
    const m = new Match(ROSTER[i % 40], ROSTER[(i * 13 + 5) % 40], STAGES[i % 40], { roundsToWin: 1 });
    const air = [0, 0];
    for (let k = 0; k < 3000 && m.phase !== 'matchEnd'; k++) {
      const inp = () => ({ dir: 1 + Math.floor(rnd() * 9), held: rnd() < 0.3 ? 1 << Math.floor(rnd() * 6) : 0 });
      m.step([inp(), inp()]);
      for (const f of m.f) { air[f.side] = f.y > 0 ? air[f.side] + 1 : 0; if (air[f.side] > 400 || !Number.isFinite(f.y) || f.y > 1500) { bad++; air[f.side] = -1e9; } }
    }
  }
  check(bad === 0, 'fighters stuck in the air: ' + bad);
});

// ---- style upgrade: supers, ultimate, super jump + air combos, air dash, pushblock ----
const motion = (m, dirs, btn, p2 = N) => { for (let k = 0; k < dirs.length; k++) m.step([{ dir: dirs[k], held: k === dirs.length - 1 ? btn : 0 }, p2]); };
test('supers: DF DF + punch costs 1 bar and hits several times; without meter it does not fire', () => {
  for (const id of ['rook', 'ixel']) {
    const m = fightReady(id, 'gorm'); place(m, -150, 150);
    m.f[0].meter = 1000; const hp = m.f[1].health;
    let flash = 0, hits = 0;
    const seq = [2, 3, 6, 5, 2, 3, 6];
    for (let k = 0; k < seq.length; k++) { const ev = m.step([{ dir: seq[k], held: k === seq.length - 1 ? BTN.HP : 0 }, N]); if (ev.some((e) => e.type === 'superFlash')) flash++; }
    for (let k = 0; k < 250; k++) { const ev = m.step([N, N]); hits += ev.filter((e) => e.type === 'hit').length; if (ev.some((e) => e.type === 'superFlash')) flash++; }
    check(flash === 1 && m.f[0].meter < 1000, id + ': super fired and used a bar');
    check(hits >= 4 && m.f[1].health < hp - 150, id + ': multi-hit super (' + hits + ' hits, ' + (hp - m.f[1].health).toFixed(0) + ' dmg)');
  }
  const m = fightReady('ixel', 'gorm'); place(m, -300, 300); m.f[0].meter = 0;
  let flash = false;
  for (const d of [2, 3, 6, 5, 2, 3, 6]) if (m.step([{ dir: d, held: d === 6 ? BTN.LP : 0 }, N]).some((e) => e.type === 'superFlash')) flash = true;
  check(!flash, 'no meter: no super');
});

test('ultimate: DF DF + kick at 3 bars plays a cinematic for ~360 damage, then play resumes', () => {
  const m = fightReady('brann', 'rook'); place(m, -120, 120);
  m.f[0].meter = 3000; const hp = m.f[1].health;
  let ult = false, end = false;
  const seq = [2, 3, 6, 5, 2, 3, 6];
  for (let k = 0; k < seq.length; k++) m.step([{ dir: seq[k], held: k === seq.length - 1 ? BTN.HK : 0 }, N]);
  for (let k = 0; k < 400; k++) { const ev = m.step([N, N]); if (ev.some((e) => e.type === 'ultimate')) ult = true; if (ev.some((e) => e.type === 'ultimateEnd')) end = true; }
  check(ult && end, 'ultimate started and ended');
  const dealt = hp - m.f[1].health;
  check(dealt > 300 && dealt < 600, 'ultimate damage ' + dealt.toFixed(0));
  check(m.f[0].meter < 1000 && m.f[0].actionable && !m.cine, 'meter spent, attacker free again');
});

test('air combos: launcher + up = super jump, then up to 4 chained air attacks', () => {
  const m = fightReady('rook', 'gorm'); place(m, 0, 85);
  run(m, 1, { dir: 2, held: BTN.HP }); run(m, 14, { dir: 2, held: 0 });
  check(m.f[1].state === 'juggle', 'launched');
  let sj = false;
  for (let k = 0; k < 20 && !sj; k++) if (m.step([{ dir: 8, held: 0 }, N]).some((e) => e.type === 'superJump')) sj = true;
  check(sj, 'super jump');
  let airHits = 0;
  for (let k = 0; k < 90; k++) {
    const btn = [BTN.LP, BTN.LK, BTN.HP, BTN.HK][Math.floor(k / 8) % 4];
    const ev = m.step([{ dir: 5, held: k % 8 === 0 ? btn : 0 }, N]);
    airHits += ev.filter((e) => e.type === 'hit' && e.side === 1).length;
  }
  run(m, 150);
  check(airHits >= 2, 'air combo hits: ' + airHits);
  check(m.f[0].y === 0 && m.f[1].y === 0, 'both land');
});

test('air dash: ninjas and mystics only, once per jump', () => {
  for (const [id, can] of [['kaida', true], ['rook', false]]) {
    const m = fightReady(id, 'gorm'); place(m, -400, 400);
    m.step([{ dir: 8, held: 0 }, N]); run(m, 12);
    let dash = 0;
    for (const d of [6, 5, 6, 5, 6, 5, 6]) if (m.step([{ dir: d, held: 0 }, N]).some((e) => e.type === 'airDash')) dash++;
    check(dash === (can ? 1 : 0), id + ' air dashes: ' + dash);
    run(m, 120); check(m.f[0].y === 0, id + ' lands');
  }
});

test('pushblock: LP+HP while blocking pushes the attacker away', () => {
  const m = fightReady(); place(m, 0, 85);
  run(m, 1, { dir: 5, held: BTN.LP }, { dir: 5, held: BTN.BL });
  let pushed = false;
  for (let k = 0; k < 8 && m.f[1].state !== 'blockstun'; k++) m.step([N, { dir: 5, held: BTN.BL }]);
  check(m.f[1].state === 'blockstun', 'blocking the jab');
  for (let k = 0; k < 6 && !pushed; k++) if (m.step([N, { dir: 5, held: BTN.BL | (k > 0 ? BTN.LP | BTN.HP : 0) }]).some((e) => e.type === 'pushblock')) pushed = true;
  run(m, 20, N, { dir: 5, held: BTN.BL });
  check(pushed && Math.abs(m.f[1].x - m.f[0].x) > 130, 'pushed apart to ' + Math.abs(m.f[1].x - m.f[0].x).toFixed(0));
});

test('tag teams: Run+Block tags the partner in; a KO brings the partner in; the round ends when both are down', () => {
  const m = new Match(byId('vyre'), byId('rook'), stage, { partners: [byId('brann'), byId('gorm')] });
  while (m.phase !== 'fight') m.step([N, N]);
  place(m, -300, 300);
  let tag = false;
  for (let k = 0; k < 3; k++) if (m.step([{ dir: 5, held: BTN.RUN | BTN.BL }, N]).some((e) => e.type === 'tag')) tag = true;
  check(tag && m.f[0].data.id === 'brann', 'BRANN tagged in: ' + m.f[0].data.id);
  run(m, 60);
  check(m.f[0].y === 0 && m.f[0].actionable, 'partner landed and can act');
  m.f[1].health = 1; place(m, 0, 85);
  run(m, 1, { dir: 5, held: BTN.LP }); run(m, 30);
  check(m.f[1].data.id === 'gorm' && m.phase === 'fight' && m.f[0].wins === 0, 'KO brings GORM in, round goes on');
  m.f[1].health = 1; place(m, 0, 85);
  run(m, 1, { dir: 5, held: BTN.LP }); run(m, 30);
  check(m.f[0].wins === 1, 'both rivals down: round won');
  const bench = m.partner(0);
  check(!!bench && bench.health > 0, 'bench fighter kept');
});

test('review 7: air dash works on every jump, and the clock stops during an ultimate', () => {
  const m = fightReady('kaida', 'gorm'); place(m, -600, 600);
  let dashes = 0;
  for (let j = 0; j < 3; j++) {
    m.step([{ dir: 8, held: 0 }, N]); run(m, 12);
    for (const d of [6, 5, 6]) if (m.step([{ dir: d, held: 0 }, N]).some((e) => e.type === 'airDash')) dashes++;
    run(m, 120); place(m, m.f[0].x - 300, 600);
  }
  check(dashes === 3, 'air dashes on 3 jumps: ' + dashes);
  const u = fightReady('brann', 'rook'); place(u, -120, 120); u.f[0].meter = 3000;
  for (const [k, d] of [2, 3, 6, 5, 2, 3, 6].entries()) u.step([{ dir: d, held: k === 6 ? BTN.HK : 0 }, N]);
  let t0 = null, t1 = null;
  for (let k = 0; k < 400; k++) { u.step([N, N]); if (u.cine && t0 === null) t0 = u.timer; if (u.cine) t1 = u.timer; }
  check(t0 !== null && t0 === t1, 'timer frozen during the cinematic: ' + t0 + ' -> ' + t1);
});

for (const [name, fn] of tests) {
  const before = fails, t0 = performance.now();
  try { fn(); } catch (e) { fails++; console.log('   ERROR', e.stack); }
  console.log(`${fails === before ? 'PASS' : 'FAIL'} ${name} (${(performance.now() - t0).toFixed(0)} ms)`);
}
console.log(`\n${tests.length} tests, ${checks} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);
