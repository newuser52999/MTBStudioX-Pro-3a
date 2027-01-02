// A match: two fighters, projectiles, hits, rounds, timer, stage events and the finale.
// step() advances exactly one 10 ms simulation frame. Events are collected for sound and effects.
import { Fighter } from './fighter.js';
import { buildFighterData } from './roster.js';
import { STAGE_WIDTH, GAMEPLAY_EVENTS } from './stages.js';
import { FINALE, METER_MAX } from './moves.js';

export const FPS = 100, ROUND_SECONDS = 99, MAX_SEPARATION = 1050;

const overlap = (a, b) => a && b && a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;

export const DEFAULT_CHEATS = {
  infiniteP1: false, infiniteP2: false, oneHit: false, freeSpecials: false, noTimer: false,
  lowGravity: false, fastRun: false, bigHeads: false, turbo: false, shadowTrails: false, randomStage: false, darkStage: false,
};

export class Match {
  constructor(p1Entry, p2Entry, stage, opts = {}) {
    this.stage = stage;
    this.half = STAGE_WIDTH / 2;
    this.cheats = { ...DEFAULT_CHEATS, ...(opts.cheats || {}) };
    this.roundsToWin = opts.roundsToWin ?? 2;
    this.f = [new Fighter(buildFighterData(p1Entry), 0), new Fighter(buildFighterData(p2Entry), 1)];
    // Tag teams (2v2): opts.partners = [p1Partner, p2Partner]. m.f always holds the two active fighters.
    this.teamMode = !!opts.partners;
    this.team = this.teamMode ? [[this.f[0], new Fighter(buildFighterData(opts.partners[0]), 0)], [this.f[1], new Fighter(buildFighterData(opts.partners[1]), 1)]] : null;
    this.frame = 0; this.round = 0; this.events = []; this.projectiles = []; this.winner = null;
    this.effects = {}; this.training = !!opts.training;
    this.startRound();
  }
  emit(type, data = {}) { this.events.push({ type, frame: this.frame, ...data }); }
  startRound() {
    this.round++;
    if (this.teamMode) { for (const t of this.team) { t[1].reset(0); t[1].benchCap = t[1].maxHealth; } this.f = [this.team[0][0], this.team[1][0]]; for (const t of this.team) t.forEach((x) => (x.wins = t[0].wins)); }
    this.f[0].reset(-260); this.f[1].reset(260); this.tagCool = [0, 0];
    this.projectiles = []; this.timer = ROUND_SECONDS * FPS; this.hitstop = 0; this.roundFrame = 0;
    this.phase = 'intro'; this.phaseT = 0; this.effects = {}; this.koBy = null; this.cine = null;
    this.emit('roundStart', { round: this.round });
  }
  slowFactor() { return this.effects.slow ? this.effects.slow.value : 1; }
  gravityFactor() { return (this.cheats.lowGravity ? 0.7 : 1) * (this.effects.gravity ? this.effects.gravity.value : 1); }

  step(inputs) {
    this.events = [];
    this.frame++;
    const [a, b] = this.f;
    a.buf.push(inputs[0].dir, inputs[0].held);
    b.buf.push(inputs[1].dir, inputs[1].held);
    if (this.hitstop > 0) { this.hitstop--; return this.events; }
    this.phaseT++;
    if (this.phase === 'intro') {
      if (this.phaseT === 1) this.emit('announce', { text: 'ROUND ' + this.round });
      if (this.phaseT === 110) { this.emit('announce', { text: 'FIGHT!' }); }
      if (this.phaseT >= 130) { this.phase = 'fight'; this.phaseT = 0; }
      this.face();
      return this.events;
    }
    if (this.cine) this.updateCine();
    else if (this.phase === 'fight' || this.phase === 'finaleWait') {
      a.think(this, b); b.think(this, a);
    }
    a.update(this, b); b.update(this, a);
    this.updateProjectiles();
    this.resolveHits();
    this.constrain();
    this.face();
    if (this.phase === 'fight') {
      this.roundFrame++;
      this.stageEvents();
      if (!this.cheats.noTimer && !this.training && !this.cine) this.timer--; // the clock stops during an ultimate
      if (this.training) { for (const f of this.f) if (f.state === 'idle' && f.health < f.maxHealth) f.health = Math.min(f.maxHealth, f.health + 8); }
      this.benchUpdate();
      if (!this.cine) this.checkRoundEnd();
    } else this.updatePhases();
    return this.events;
  }

  face() {
    const [a, b] = this.f;
    for (const [f, o] of [[a, b], [b, a]]) {
      if ((f.actionable && f.state !== 'backdash') || f.state === 'jumpsquat' || f.state === 'dizzy') f.facing = o.x >= f.x ? 1 : -1;
    }
  }

  // Keep fighters on stage, apart from each other, and within one wide screen of each other.
  constrain() {
    const [a, b] = this.f;
    for (const f of this.f) f.x = Math.max(-this.half + 40, Math.min(this.half - 40, f.x));
    const sep = b.x - a.x;
    if (Math.abs(sep) > MAX_SEPARATION) {
      const over = (Math.abs(sep) - MAX_SEPARATION) / 2 * Math.sign(sep);
      a.x += over; b.x -= over;
    }
    const ha = a.hurtbox(), hb = b.hurtbox();
    const bodyA = { x: a.x - 34, y: a.y, w: 68, h: ha.h }, bodyB = { x: b.x - 34, y: b.y, w: 68, h: hb.h };
    if (overlap(bodyA, bodyB) && a.state !== 'thrown' && b.state !== 'thrown' && !a.teleportedThisFrame) {
      const push = (68 - Math.abs(b.x - a.x)) / 2 + 0.01;
      const dir = b.x > a.x ? 1 : b.x < a.x ? -1 : (a.side === 0 ? 1 : -1);
      a.x -= push * dir; b.x += push * dir;
      // corners: the one not in the corner takes the rest
      for (const f of this.f) f.x = Math.max(-this.half + 40, Math.min(this.half - 40, f.x));
    }
  }

  spawnProjectile(owner, p, ex) {
    const count = p.count || 1;
    for (let i = 0; i < count; i++) {
      const spread = p.spread ? i - (count - 1) / 2 : 0;
      this.projectiles.push({
        owner, group: count > 1, x: owner.x + owner.facing * (p.beam ? 70 : 50), y: p.y * owner.h + (p.spread ? Math.abs(spread) * 6 : 0),
        vx: p.speed * owner.facing * (p.spread ? 0.75 + (i % 4) * 0.08 : 1), vy: p.arc ? 7 + (i % 4) * 1.5 : 0,
        delay: p.spread ? i * 5 : 0, w: p.w, h: p.h, life: p.life, p, ex, id: this.frame * 16 + i, age: 0,
      });
    }
    this.emit('projectile', { side: owner.side, color: p.color, count });
  }
  updateProjectiles() {
    const live = [];
    for (const pr of this.projectiles) {
      if (pr.delay > 0) { pr.delay--; live.push(pr); continue; }
      pr.age++;
      pr.x += pr.vx;
      if (pr.p.arc) {
        // missiles arc up then home in on the opponent's height
        const target = this.f[1 - pr.owner.side];
        pr.vy -= 0.45;
        const ty = target.y + 100 * target.h;
        if (pr.vy < 0 && pr.y < ty + 20) pr.vy = Math.max(pr.vy, (ty - pr.y) * 0.08);
        pr.y = Math.max(5, pr.y + pr.vy);
      }
      if (--pr.life > 0 && Math.abs(pr.x) < this.half + 100) live.push(pr);
    }
    // projectiles cancel each other (singles only)
    for (const p of live) for (const q of live)
      if (p !== q && p.owner !== q.owner && !p.dead && !q.dead && !p.group && !q.group &&
          overlap(this.pbox(p), this.pbox(q))) { p.dead = q.dead = true; this.emit('clash', { x: (p.x + q.x) / 2, y: p.y, color: p.p.color }); }
    this.projectiles = live.filter((p) => !p.dead);
  }
  pbox(p) { return { x: p.x - p.w / 2, y: p.y - p.h / 2, w: p.w, h: p.h }; }

  resolveHits() {
    const [a, b] = this.f;
    // simultaneous melee: both can trade
    const hits = [];
    for (const [att, def] of [[a, b], [b, a]]) {
      const hb = att.hitbox();
      if (hb && !att.hitSet.has(def) && overlap(hb, def.hurtbox())) hits.push([att, def, att.move, hb]);
    }
    // Moves are captured first, so a trade (both hit on the same frame) applies both hits.
    for (const [att, def, mv, hb] of hits) { att.hitSet.add(def); this.applyHit(att, def, mv, false, { x: (att.x + def.x) / 2, y: hb.y + hb.h / 2 }); }
    for (const pr of this.projectiles) {
      if (pr.delay > 0) continue;
      const def = this.f[1 - pr.owner.side];
      if (pr.cool > 0) { pr.cool--; continue; }
      if (!pr.dead && overlap(this.pbox(pr), def.hurtbox())) {
        if (pr.p.hits > 1 && (pr.hitsLeft ?? pr.p.hits) > 1) { pr.hitsLeft = (pr.hitsLeft ?? pr.p.hits) - 1; pr.cool = pr.p.every; pr.vx *= 0.5; }
        else pr.dead = true;
        this.applyHit(pr.owner, def, { ...pr.p, special: true, projectile: true }, true, { x: pr.x, y: pr.y }, pr.ex);
      }
    }
    this.projectiles = this.projectiles.filter((p) => !p.dead);
  }

  blocks(def, hit, att) {
    if (!(def.buf.heldAt(0) & 16)) return false; // BL
    if (!(def.actionable || def.state === 'blockstun')) return false;
    if (Math.sign(att.x - def.x) !== def.facing && att.x !== def.x) return false; // crossed up
    const crouchBlock = def.relDir() <= 3;
    if (hit === 'low' && !crouchBlock) return false;
    if (hit === 'overhead' && crouchBlock) return false;
    return true;
  }

  applyHit(att, def, mv, isProj, at, exProj) {
    if (def.invuln > 0 || def.state === 'thrown' || def.state === 'knockdown' || def.state === 'getup' || def.state === 'dizzy') return;
    if (this.phase !== 'fight' && !(this.phase === 'finaleWait')) return;
    if (def.inCounterStance() && !isProj && !mv.throw) { this.counterHit(def, att); return; }
    const ex = isProj ? exProj : att.ex && att.state === 'special';
    const stats = att.data.stats;
    let dmg = (mv.dmg || 0) * stats.dmg * (ex ? 1.4 : 1);
    if (this.blocks(def, mv.hit || (mv.low ? 'low' : 'mid'), att)) {
      const chip = mv.special || att.state === 'special' ? dmg * 0.12 : 0;
      this.damage(def, chip, att, true);
      def.setState('blockstun'); def.stun = mv.blockstun ?? 14;
      def.vx = -(mv.push ?? 10) * 0.6 * def.facing;
      att.moveConnected = true;
      if (!isProj && att.state === 'attack') att.vx = -(mv.push ?? 10) * 0.3 * att.facing;
      this.hitstop = 5;
      this.emit('block', { x: at.x, y: at.y, side: def.side });
      return;
    }
    // combo scaling and juggle gravity
    const airborne = def.y > 0 || def.state === 'juggle';
    const scale = Math.max(0.3, 1 - def.comboHits * 0.09);
    dmg *= scale;
    if (this.cheats.oneHit) dmg = def.health;
    def.comboHits++; def.comboDmg += dmg;
    this.damage(def, dmg, att, false);
    att.moveConnected = true;
    att.meter = Math.min(METER_MAX, att.meter + dmg * 1.1 + 15);
    def.meter = Math.min(METER_MAX, def.meter + dmg * 0.55);
    const heavy = dmg >= 90;
    this.hitstop = mv.freeze ? 3 : heavy ? 9 : 6;
    this.emit('hit', { x: at.x, y: at.y, side: def.side, heavy, dmg, combo: def.comboHits, color: isProj ? mv.color : null, kind: mv.anim });
    def.move = null;
    if (mv.kind === 'ultimate' && !this.cine) { this.startCine(att, def, mv); return; }
    if (mv.kind === 'superRush' && ++att.superHits >= mv.hits) mv = { ...mv, launch: mv.launchLast };
    if (mv.launch && !isProj) att.superJumpWindow = 26;
    if (mv.freeze && airborne) { def.frozen = 40; def.juggle++; def.setState('juggle'); def.vy = 0; def.vx = 0; this.emit('freeze', { side: def.side }); return; }
    if (mv.freeze) { def.frozen = Math.max(30, 90 - def.comboHits * 20); def.setState('hitstun'); def.stun = def.frozen + 10; this.emit('freeze', { side: def.side }); return; }
    if (mv.launch || airborne || mv.airKnock && def.y > 0) {
      def.juggle++;
      const decay = Math.max(0.35, 1 - (def.juggle - 1) * 0.18);
      def.setState('juggle');
      def.vy = (mv.launch ? mv.launch.vy : 13) * decay;
      def.vx = -(mv.launch ? mv.launch.vx : 4) * def.facing;
      def.y = Math.max(def.y, 0.5);
      // air combo: the attacker floats with the rival so chained air attacks can connect
      if (att.state === 'airAttack' && !isProj && airborne) { att.vy = def.vy; att.vx = def.vx * 0.9; }
      return;
    }
    if (mv.knockdown) { def.setState('juggle'); def.vy = 8; def.y = 0.5; def.vx = -5 * def.facing; return; }
    def.setState('hitstun');
    def.stun = (mv.hitstun ?? 20) + (mv.stun ? 20 : 0);
    def.vx = -((mv.knockback ?? 0) + (mv.push ?? 10) * 0.5) * def.facing;
    if (mv.knockback >= 16) { def.setState('juggle'); def.vy = 9; def.y = 0.5; def.vx = -mv.knockback * 0.7 * def.facing; }
  }

  counterHit(def, att) {
    const dmg = (def.move.dmg || 100) * def.data.stats.dmg;
    def.t = def.move.startup + def.move.active; // go to recovery
    this.damage(att, dmg, def, false);
    att.move = null; att.comboHits++;
    att.setState('juggle'); att.vy = 14; att.y = 0.5; att.vx = -8 * att.facing;
    this.hitstop = 10;
    this.emit('counter', { x: (att.x + def.x) / 2, y: 130, side: att.side });
  }

  tryThrow(att, def) {
    if (Math.abs(att.x - def.x) > 110 || !def.grounded || def.invuln || def.state === 'thrown' || def.state === 'juggle' || def.state === 'dizzy') return;
    // Throw escape: defender pressed LP in the last 8 frames.
    if (def.buf.pressedWithin(1, 8) >= 0 && (def.actionable || (def.state === 'attack' && def.t < 8))) { this.emit('throwEscape', { x: (att.x + def.x) / 2 }); att.vx = -6 * att.facing; def.vx = 6 * att.facing; return; }
    this.grabTo(att, def, att.move.dmg * att.data.stats.dmg, 'throw');
  }
  tryCommandGrab(att, def) {
    if (Math.abs(att.x - def.x) > att.move.range || !def.grounded || def.invuln || def.state === 'juggle' || def.state === 'thrown' || def.state === 'dizzy') return;
    att.moveConnected = true;
    this.grabTo(att, def, att.move.dmg * att.data.stats.dmg * (att.ex ? 1.4 : 1), 'grab');
  }
  grabTo(att, def, dmg, kind) {
    att.moveConnected = true;
    def.move = null; def.comboHits++;
    this.damage(def, this.cheats.oneHit ? def.health : dmg, att, false);
    def.setState('juggle'); def.vy = 12; def.y = 0.5; def.vx = 7 * att.facing;
    def.facing = -att.facing;
    this.hitstop = 10;
    this.emit('hit', { x: def.x, y: 120, side: def.side, heavy: true, dmg, combo: def.comboHits, kind });
    this.emit(kind, { side: att.side });
  }

  damage(def, dmg, att, chip) {
    const inf = def.side === 0 ? this.cheats.infiniteP1 : this.cheats.infiniteP2;
    if (inf) return;
    def.health = Math.max(0, def.health - dmg); // chip damage can finish a round, as in classic arcade fighters
    def.lastHitBy = att;
  }

  stageEvents() {
    const sec = this.roundFrame / FPS;
    for (const [t, type] of this.stage.events) {
      if (Math.abs(sec - t) < 0.5 / FPS) {
        this.emit('stageEvent', { name: type });
        const g = GAMEPLAY_EVENTS[type];
        if (g) {
          const until = this.roundFrame + (g.seconds ?? 2) * FPS;
          if (g.slow) this.effects.slow = { value: g.slow, until };
          if (g.gravity) this.effects.gravity = { value: g.gravity, until };
          if (g.push) this.effects.wind = { value: g.push, until };
          if (g.cornerDamage) this.effects.lava = { value: g.cornerDamage, until };
          if (g.stun) for (const f of this.f) if (f.grounded && f.actionable) { f.setState('hitstun'); f.stun = g.stun; }
        }
      }
    }
    for (const [k, e] of Object.entries(this.effects)) if (this.roundFrame > e.until) delete this.effects[k];
    if (this.effects.wind) for (const f of this.f) f.x += this.effects.wind.value * (this.roundFrame % 800 < 400 ? 1 : -1);
    if (this.effects.lava) for (const f of this.f) if (Math.abs(f.x) > this.half - 160 && f.grounded) f.health = Math.max(1, f.health - this.effects.lava.value);
  }

  checkRoundEnd() {
    const [a, b] = this.f;
    let loser = null;
    if (a.health <= 0 && b.health <= 0) loser = 'double';
    else if (a.health <= 0) loser = a; else if (b.health <= 0) loser = b;
    else if (this.timer <= 0) { const th = (f) => f.health + (this.partner(f.side)?.health || 0); loser = th(a) === th(b) ? 'double' : th(a) < th(b) ? a : b; }
    if (!loser) return;
    // Tag teams: a knocked-out fighter is replaced by a partner who still has health.
    if (this.teamMode && this.timer > 0) {
      let swapped = false;
      for (const f of [a, b]) if (f.health <= 0 && this.partner(f.side)?.health > 0) { this.emit('ko', { side: f.side, partial: true }); this.emit('announce', { text: this.partner(f.side).data.name + ' IN' }); this.tagIn(f.side, true); swapped = true; }
      if (swapped) return;
    }
    if (loser === 'double') { this.phase = 'roundEnd'; this.phaseT = 0; this.emit('announce', { text: 'DRAW' }); return; }
    const w = loser === a ? b : a;
    w.wins++;
    if (this.teamMode) for (const x of this.team[w.side]) x.wins = w.wins;
    this.koBy = w;
    this.emit('ko', { side: loser.side, timeout: this.timer <= 0 });
    this.emit('announce', { text: this.timer <= 0 ? 'TIME' : 'K.O.' });
    if (w.wins >= this.roundsToWin) {
      this.winner = w; this.phase = 'finaleWait'; this.phaseT = 0;
      loser.move = null; loser.setState('dizzy'); loser.health = Math.max(loser.health, 0);
      this.emit('announce', { text: 'FINISH IT', delay: 90 });
    } else { this.phase = 'roundEnd'; this.phaseT = 0; }
  }

  partner(side) { if (!this.teamMode) return null; const t = this.team[side]; return t[0] === this.f[side] ? t[1] : t[0]; }
  // Tag: the partner jumps in from behind with a jump kick; the active fighter goes to the bench.
  tagIn(side, forced = false) {
    const out = this.f[side], inn = this.partner(side), opp = this.f[1 - side];
    if (!inn || inn.health <= 0 || (!forced && this.tagCool[side] > 0)) return false;
    inn.benchCap = undefined;
    out.benchCap = Math.min(out.maxHealth, out.health + 180);
    const from = Math.max(-this.half + 60, Math.min(this.half - 60, out.x - Math.sign(opp.x - out.x || 1) * 160));
    Object.assign(inn, { x: from, y: 220, vy: 4, vx: Math.sign(opp.x - from) * 7, facing: Math.sign(opp.x - from) || 1, invuln: 20, meter: out.meter, move: null, comboHits: 0, frozen: 0 });
    inn.setState('air'); inn.airAttackUsed = false;
    out.move = null; out.setState('idle'); out.vx = 0; out.y = 0;
    this.f[side] = inn; this.tagCool[side] = 180;
    this.emit('tag', { side, name: inn.data.name, forced });
    return true;
  }
  benchUpdate() {
    if (!this.teamMode) return;
    for (let s = 0; s < 2; s++) {
      if (this.tagCool[s] > 0) this.tagCool[s]--;
      const b = this.partner(s);
      if (b && b.health > 0 && b.benchCap !== undefined && b.health < b.benchCap) b.health = Math.min(b.benchCap, b.health + 0.4);
    }
  }

  superFlash(f, ult) {
    this.hitstop = ult ? 55 : 40; // the classic freeze before a super
    this.emit('superFlash', { side: f.side, ult, color: f.data.look.glow, name: f.data.name });
  }
  startCine(att, def, mv) {
    this.cine = { att, def, mv, t: 0, done: 0 };
    att.move = null; att.setState('ultimateCine'); def.move = null; def.setState('ultimateVictim'); def.comboHits++;
    this.emit('ultimate', { side: att.side, color: att.data.look.glow, x: def.x });
  }
  updateCine() {
    const c = this.cine; c.t++;
    const every = Math.floor(c.mv.cine / (c.mv.cineHits + 1));
    if (c.t % every === 0 && c.done < c.mv.cineHits) {
      c.done++;
      const side = c.done % 2 ? 1 : -1;
      c.att.x = Math.max(-this.half + 40, Math.min(this.half - 40, c.def.x + side * 95)); c.att.facing = c.def.x >= c.att.x ? 1 : -1;
      const dmg = c.mv.cineDmg / c.mv.cineHits * c.att.data.stats.dmg;
      this.damage(c.def, this.cheats.oneHit ? c.def.health : dmg, c.att, false);
      this.emit('hit', { x: c.def.x, y: 110 + (c.done % 3) * 30, side: c.def.side, heavy: true, dmg, combo: c.def.comboHits + c.done, color: c.att.data.look.glow, kind: 'ultimate' });
    }
    if (c.t >= c.mv.cine) {
      c.att.setState('idle'); c.def.setState('juggle'); c.def.vy = 14; c.def.y = 0.5; c.def.vx = -3 * c.def.facing;
      this.cine = null; this.emit('ultimateEnd', { side: c.att.side });
    }
  }

  startFinale(w) {
    const l = this.f[1 - w.side];
    this.phase = 'finale'; this.phaseT = 0;
    w.move = null; w.setState('finale'); l.setState('finaleVictim');
    this.emit('finale', { side: w.side, name: w.data.name, color: w.data.look.glow });
  }

  updatePhases() {
    const w = this.winner;
    if (this.phase === 'roundEnd' && this.phaseT === 60 && this.koBy) this.emit('announce', { text: this.koBy.data.name + ' WINS' });
    if (this.phase === 'roundEnd' && this.phaseT >= 200) this.startRound();
    if (this.phase === 'finaleWait' && this.phaseT >= FINALE.frames) {
      const l = this.f[1 - w.side];
      l.setState('juggle'); l.vy = 6; l.y = 0.5;
      this.phase = 'matchEnd'; this.phaseT = 0; w.setState('victory');
      this.emit('announce', { text: w.data.name + ' WINS' });
    }
    if (this.phase === 'finale' && this.phaseT === 200) {
      this.phase = 'matchEnd'; this.phaseT = 0; w.setState('victory');
      this.emit('announce', { text: 'FINALE' });
      this.emit('announce', { text: w.data.name + ' WINS', delay: 80 });
    }
    if (this.phase === 'matchEnd' && this.phaseT === 300) this.emit('matchOver', { winner: w.side });
  }

  // Deterministic fingerprint of the whole match state (for replays and tests).
  hash() {
    let h = 2166136261 >>> 0;
    const mix = (v) => { const s = String(Math.round(v * 1000)); for (let i = 0; i < s.length; i++) h = Math.imul(h ^ s.charCodeAt(i), 16777619) >>> 0; };
    for (const f of this.f) { mix(f.x); mix(f.y); mix(f.health); mix(f.meter); mix(f.wins); mix(f.t); for (const c of f.state) mix(c.charCodeAt(0)); }
    for (const p of this.projectiles) { mix(p.x); mix(p.y); }
    mix(this.timer); mix(this.round); mix(this.frame);
    return h;
  }
}
