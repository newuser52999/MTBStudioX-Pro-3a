// One fighter: state machine, movement, normals, chains, specials. Deterministic, no rendering.
import { BTN, InputBuffer, relDir } from './input.js';
import { NORMALS, CHAINS, chainMove, FINALE, SUPER_IN } from './moves.js';

export const GROUND = 0, GRAVITY = 1.1, MAX_FALL = -30;
const BTN_OF = { LP: BTN.LP, HP: BTN.HP, LK: BTN.LK, HK: BTN.HK };
const ACTIONABLE = new Set(['idle', 'walk', 'run', 'crouch', 'block', 'crouchBlock']);
const PUNCH = BTN.LP | BTN.HP, KICK = BTN.LK | BTN.HK; // backdash is airborne: it must land first

export class Fighter {
  constructor(data, side) {
    this.data = data;
    this.side = side; // 0 = player one
    this.buf = new InputBuffer();
    this.wins = 0;
    this.reset(side === 0 ? -260 : 260);
  }
  reset(x) {
    const s = this.data.stats;
    this.x = x; this.y = 0; this.vx = 0; this.vy = 0;
    this.facing = this.side === 0 ? 1 : -1;
    this.maxHealth = s.health; this.health = s.health;
    this.meter = this.meter ?? 0; this.run = 1000;
    this.state = 'idle'; this.t = 0; this.move = null; this.hitSet = new Set();
    this.stun = 0; this.comboHits = 0; this.comboDmg = 0; this.juggle = 0; this.invuln = 0;
    this.chain = null; this.chainStep = 0; this.airAttackUsed = false; this.moveConnected = false;
    this.superJumpWindow = 0; this.airChain = 0; this.airDashed = false; this.superHits = 0; this.pushblocked = false;
    this.ex = false; this.frozen = 0; this.grabbedBy = null; this.lastHitBy = null; this.lastCombo = 0;
  }
  get h() { return this.data.look.h; }
  get grounded() { return this.y <= GROUND && this.vy <= 0; }
  get actionable() { return ACTIONABLE.has(this.state); }
  get crouching() { return this.state === 'crouch' || this.state === 'crouchBlock' || (this.move && this.move.crouch && this.state === 'attack'); }
  hurtbox() {
    const h = this.h;
    if (this.state === 'knockdown' || this.state === 'getupLie') return { x: this.x - 70, y: 0, w: 140, h: 40 };
    if (this.crouching) return { x: this.x - 36, y: this.y, w: 72, h: 120 * h };
    if (this.move && (this.move.anim === 'slide' || this.move.anim === 'legStorm')) return { x: this.x - 50, y: this.y, w: 100, h: 70 };
    return { x: this.x - 36, y: this.y, w: 72, h: 190 * h };
  }
  // Active hitbox in world space, or null.
  hitbox() {
    const m = this.move;
    if (!m || !m.box || m.throw) return null; // throws connect through tryThrow only
    if (this.state !== 'attack' && this.state !== 'special' && this.state !== 'airAttack') return null;
    if (this.t < m.startup || this.t >= m.startup + m.active) return null;
    if (m.kind === 'teleport' && !this.teleported) return null;
    const b = m.box, h = this.h;
    const x0 = this.facing > 0 ? this.x + b.x : this.x - b.x - b.w;
    return { x: x0, y: this.y + b.y * h, w: b.w, h: b.h * h };
  }
  setState(s) { this.state = s; this.t = 0; }
  startMove(m, state = 'attack') {
    this.move = m; this.hitSet = new Set(); this.moveConnected = false; this.superHits = 0; this.teleported = false; this.spawned = false;
    this.setState(state);
    if (m.invuln) this.invuln = m.invuln;
  }
  relDir() { return relDir(this.buf.dir(0), this.facing); }

  // Decide what to do this frame. `m` is the match (for projectiles, opponent, cheats).
  think(m, opp) {
    const d = this.relDir();
    const up = d >= 7, down = d <= 3, fwd = d % 3 === 0, back = d % 3 === 1;
    const held = this.buf.heldAt(0);
    if (this.frozen > 0) { this.frozen--; return; }
    // Pushblock (Marvel vs. Capcom style): both punches while blocking shove the attacker away.
    if (this.state === 'blockstun' && !this.pushblocked && this.buf.pressedWithin(BTN.LP, 9) >= 0 && this.buf.pressedWithin(BTN.HP, 9) >= 0) { // window covers the hit-freeze
      this.pushblocked = true; this.stun = Math.min(this.stun, 5);
      const dir = Math.sign(opp.x - this.x || -this.facing); opp.x += dir * 45; opp.vx = dir * 14; m.emit('pushblock', { side: this.side, x: (this.x + opp.x) / 2 }); return;
    }
    // Super jump after a launcher connects: chase the opponent for an air combo.
    let recentUp = up; for (let k = 1; k < 12 && !recentUp; k++) recentUp = relDir(this.buf.dir(k), this.facing) >= 7; // up pressed during hit-freeze counts
    if (this.superJumpWindow > 0 && recentUp && (this.actionable || (this.state === 'attack' || this.state === 'special') && this.moveConnected) && this.grounded) {
      this.superJumpWindow = 0; this.move = null; this.setState('air'); this.y = 0.1; this.vy = Math.max(opp.vy + 6, 18) * Math.sqrt(m.gravityFactor());
      this.vx = Math.max(-9, Math.min(9, (opp.x - this.x) * 0.05)); this.airAttackUsed = false; this.airChain = 0; this.airDashed = false;
      m.emit('superJump', { side: this.side, x: this.x }); return;
    }
    // Air chain: a connected air attack can chain into another one (up to 4 per jump).
    if (this.state === 'airAttack' && this.moveConnected && this.airChain < 3) {
      const p = this.buf.pressedWithin(PUNCH | KICK, 3);
      if (p >= 0 && this.t > 4) { const pb = this.buf.pressedAt(p); this.airChain++; this.startMove(NORMALS[pb & KICK ? 'jumpKick' : 'jumpPunch'], 'airAttack'); return; }
    }
    // Air dash (ninja and mystic fighters): forward, forward in the air, once per jump.
    if (this.state === 'air' && this.data.airDash && !this.airDashed && this.y > 40 && this.buf.motion(['F', 'F'], this.facing, 12)) {
      this.airDashed = true; this.setState('airdash'); this.vx = 13 * this.facing; this.vy = 0; m.emit('airDash', { side: this.side }); return;
    }

    // Specials and normals can be started from neutral states (and cancelled into from a connected normal).
    const canCancel = this.state === 'attack' && this.moveConnected && this.t < this.move.startup + this.move.active + 8 && !this.move.air;
    const dashCancel = this.state === 'backdash' && this.t < 6; // B,B + button specials start from a backdash
    if (this.actionable || canCancel || dashCancel || (this.state === 'air' && !this.airAttackUsed)) {
      if (dashCancel) { const y = this.y, vy = this.vy, vx = this.vx; this.y = 0; this.vy = 0; if (this.trySpecial(m, opp, held)) { this.vx = 0; this.invuln = 0; return; } this.y = y; this.vy = vy; this.vx = vx; }
      else if (this.trySpecial(m, opp, held)) return;
    }
    if (this.state === 'attack' && this.chain && this.moveConnected) {
      if (this.tryChain()) return;
    }
    if (this.state === 'air' && !this.airAttackUsed) {
      const p = this.buf.pressedWithin(BTN.LP | BTN.HP | BTN.LK | BTN.HK, 2);
      if (p >= 0) {
        const pb = this.buf.pressedAt(p);
        this.airAttackUsed = true;
        this.startMove(NORMALS[(pb & (BTN.LK | BTN.HK)) ? 'jumpKick' : 'jumpPunch'], 'airAttack');
        return;
      }
    }
    if (!this.actionable) return;

    // Tag (teams): Run + Block together.
    if (m.teamMode && (held & BTN.RUN) && (held & BTN.BL) && (this.buf.pressedWithin(BTN.RUN, 3) >= 0 || this.buf.pressedWithin(BTN.BL, 3) >= 0) && m.tagIn(this.side)) return;
    const blocking = (held & BTN.BL) !== 0;
    const pressed = this.buf.pressedWithin(BTN.LP | BTN.HP | BTN.LK | BTN.HK, 3);
    if (pressed >= 0 && !blocking) {
      const pb = this.buf.pressedAt(pressed);
      // Throw: forward/back + LP up close.
      if ((pb & BTN.LP) && (fwd || back) && !down && Math.abs(opp.x - this.x) < 105 && opp.grounded && opp.state !== 'hitstun' && opp.state !== 'thrown' && !opp.invuln) {
        this.startMove(NORMALS.throw); return;
      }
      let name;
      if (down) name = pb & BTN.HP ? 'uppercut' : pb & BTN.HK ? 'sweep' : pb & BTN.LK ? 'lowKick' : 'lowJab';
      else name = pb & BTN.LP ? 'jab' : pb & BTN.HP ? 'cross' : pb & BTN.LK ? 'snapKick' : 'roundhouse';
      this.chain = null; this.chainStep = 0;
      if (!down) {
        const btn = pb & BTN.LP ? 'LP' : pb & BTN.HP ? 'HP' : pb & BTN.LK ? 'LK' : 'HK';
        const chains = CHAINS[this.data.stats.chains] || [];
        this.chain = chains.find((c) => c[0] === btn) || null;
        this.chainStep = 0;
      }
      this.startMove(NORMALS[name]);
      return;
    }
    if (blocking) { this.setStateKeep(down ? 'crouchBlock' : 'block'); this.vx = 0; return; }
    if (up) { this.setState('jumpsquat'); this.jumpDir = fwd ? 1 : back ? -1 : 0; return; }
    if (down) { this.setStateKeep('crouch'); this.vx = 0; return; }
    // Backdash: B,B quickly.
    if (back && this.buf.motion(['B', 'B'], this.facing, 14) && this.state !== 'backdash') {
      this.setState('backdash'); this.vx = -11 * this.facing; this.vy = 6; this.y = 0.1; this.invuln = 6; return;
    }
    if (this.state === 'backdash') return;
    const slow = m.slowFactor();
    if (fwd && (held & BTN.RUN) && this.run > 0) {
      this.setStateKeep('run'); this.vx = 8.5 * this.facing * slow; this.run -= m.cheats.fastRun ? 2 : 6; return;
    }
    if (fwd) { this.setStateKeep('walk'); this.vx = this.data.stats.walk * this.facing * slow; return; }
    if (back) { this.setStateKeep('walk'); this.vx = -this.data.stats.back * this.facing * slow; return; }
    this.setStateKeep('idle'); this.vx = 0;
  }
  setStateKeep(s) { if (this.state !== s) this.setState(s); }

  tryChain() {
    const next = this.chain[this.chainStep + 1];
    if (!next) return false;
    const mv = this.move;
    if (this.t < mv.startup || this.t > mv.startup + mv.active + 10) return false;
    if (this.buf.pressedWithin(BTN_OF[next], 3) < 0) return false;
    this.chainStep++;
    this.startMove({ ...NORMALS[chainMove(next)], startup: Math.max(3, NORMALS[chainMove(next)].startup - 2) });
    return true;
  }

  trySpecial(m, opp, held) {
    // Finale first (review fix): it shares motions with some specials, e.g. Axe Throw.
    // Finale: available to the winner while the loser is dazed.
    if (m.phase === 'finaleWait' && m.winner === this && opp.state === 'dizzy' &&
        this.buf.pressedWithin(BTN.HP, 3) >= 0 && this.buf.motion(FINALE.in[0], this.facing, 30)) {
      m.startFinale(this);
      return true;
    }
    // Supers: down-forward twice + punch (1 bar) or + kick (Ultimate, 3 bars). Checked before specials.
    if (this.state !== 'air' && this.data.supers) {
      const p = this.buf.pressedWithin(PUNCH, 3) >= 0, k = this.buf.pressedWithin(KICK, 3) >= 0;
      if ((p || k) && this.buf.motion(SUPER_IN, this.facing, 40)) {
        const ult = k && !p, cost = ult ? 3000 : 1000;
        if (this.meter >= cost || m.cheats.freeSpecials) {
          if (!m.cheats.freeSpecials) this.meter -= cost;
          this.ex = false; this.y = 0; this.vy = 0;
          this.startMove(ult ? this.data.supers.ultimate : this.data.supers.superMove, 'special'); this.vx = 0; this.invuln = 12;
          m.superFlash(this, ult);
          return true;
        }
      }
    }
    for (const sp of this.data.specials) {
      const [steps, btn] = sp.in;
      if (this.buf.pressedWithin(BTN_OF[btn], 3) < 0) continue;
      const inAir = this.state === 'air';
      if (!!sp.air !== inAir) continue;
      if (!this.buf.motion(steps, this.facing, 22)) continue;
      if (sp.kind === 'projectile' && m.projectiles.some((p) => p.owner === this && !p.group)) continue;
      this.ex = (held & BTN.BL) !== 0 && (this.meter >= 500 || m.cheats.freeSpecials);
      if (this.ex && !m.cheats.freeSpecials) this.meter -= 500;
      if (this.ex) m.emit('ex', { side: this.side });
      this.startMove(sp, 'special');
      this.vx = 0;
      m.emit('special', { side: this.side, name: sp.name });
      return true;
    }
    return false;
  }

  // Advance the current state by one frame (movement, timers, special behaviour).
  update(m, opp) {
    this.t++;
    if (this.invuln > 0) this.invuln--;
    if (this.superJumpWindow > 0) this.superJumpWindow--;
    if (this.state !== 'blockstun') this.pushblocked = false;
    if (this.run < 1000 && this.state !== 'run') this.run += 2;
    const g = GRAVITY * m.gravityFactor();
    switch (this.state) {
      case 'jumpsquat':
        this.vx = 0;
        if (this.t >= 4) { this.vy = this.data.stats.jump; this.vx = this.jumpDir * 5.2 * this.facing; this.y = 0.1; this.airAttackUsed = false; this.airDashed = false; this.airChain = 0; this.setState('air'); }
        break;
      case 'airdash': this.vy = 0; if (this.t >= 16) { this.setState('air'); this.vx *= 0.6; } break;
      case 'ultimateCine': case 'ultimateVictim': this.vx = 0; if (this.y > 0) this.vy = Math.max(MAX_FALL, this.vy - g); break;
      case 'air': case 'airAttack': case 'backdash': case 'juggle':
        this.vy = Math.max(MAX_FALL, this.vy - g);
        if (this.state === 'airAttack' && this.t > this.move.startup + this.move.active) this.state = 'air';
        break;
      case 'attack': {
        const mv = this.move;
        if (mv.throw && this.t === mv.startup) m.tryThrow(this, opp);
        if (this.t >= mv.startup + mv.active + mv.recovery) { this.move = null; this.chain = null; this.setState('idle'); }
        this.vx *= 0.8;
        break;
      }
      case 'special': this.updateSpecial(m, opp, g); break;
      case 'hitstun': case 'blockstun':
        this.vx *= 0.86;
        if (this.y > 0) this.vy = Math.max(MAX_FALL, this.vy - g);
        if (--this.stun <= 0) { this.setState('idle'); this.comboEnd(); }
        break;
      case 'knockdown':
        this.vx *= 0.8;
        if (this.t >= 45) { this.setState('getup'); this.invuln = 24; }
        break;
      case 'getup': if (this.t >= 22) { this.setState('idle'); this.comboEnd(); } break;
      case 'thrown': break;
      case 'dizzy': this.vx *= 0.8; if (this.y > 0) this.vy = Math.max(MAX_FALL, this.vy - g); break;
      case 'finale': case 'finaleVictim': case 'victory': case 'defeat': this.vx = 0; if (this.y > 0) this.vy = Math.max(MAX_FALL, this.vy - g); break;
      default: break;
    }
    // Integrate.
    this.x += this.vx;
    if (this.y > 0 || this.vy > 0) {
      this.y += this.vy;
      if (this.y <= 0) this.land(m);
    }
  }
  comboEnd() { if (this.comboHits > 1) this.lastCombo = this.comboHits; this.comboHits = 0; this.comboDmg = 0; this.juggle = 0; }

  land(m) {
    this.y = 0; this.vy = 0;
    if (['dizzy', 'finale', 'finaleVictim', 'victory', 'defeat'].includes(this.state)) return; // keep the state, just land
    if (this.state === 'juggle') { this.setState('knockdown'); this.vx *= 0.4; m.emit('land', { side: this.side, heavy: true, x: this.x }); return; }
    if (this.state === 'special') {
      if (this.move.kind === 'dive' || this.move.kind === 'rising') { this.t = this.move.startup + this.move.active; this.landed = true; }
      this.vx = 0;
      return;
    }
    if (this.state === 'ultimateCine' || this.state === 'ultimateVictim') return;
    if (this.state === 'air' || this.state === 'airAttack' || this.state === 'backdash' || this.state === 'airdash') {
      this.move = null; this.vx = 0; this.setState('idle');
      m.emit('land', { side: this.side, x: this.x });
    }
  }

  updateSpecial(m, opp, g) {
    const mv = this.move, t = this.t, a = mv.startup, b = mv.startup + mv.active;
    switch (mv.kind) {
      case 'projectile':
        if (t === a && !this.spawned) { this.spawned = true; m.spawnProjectile(this, mv.proj, this.ex); }
        break;
      case 'teleport':
        if (t === a && !this.teleported) {
          const side = opp.x > this.x ? 1 : -1;
          this.x = Math.max(-m.half + 40, Math.min(m.half - 40, opp.x + side * 95));
          this.facing = opp.x > this.x ? 1 : -1;
          this.teleported = true;
          m.emit('teleport', { side: this.side, x: this.x });
          if (mv.strike) { this.move = { ...mv, box: { x: 20, y: 90, w: 95, h: 80 }, hit: 'mid', dmg: mv.dmg, hitstun: 30, push: 16, knockback: 14, startup: a + 6, active: 6, recovery: mv.recovery }; }
        }
        break;
      case 'dash':
        if (t >= a && t < b && !this.moveConnected) this.vx = mv.vx * this.facing * (this.ex ? 1.2 : 1);
        else this.vx *= 0.75;
        break;
      case 'rising':
        if (t === a) { this.vy = mv.vy; this.vx = mv.vx * this.facing; this.y = 0.1; }
        if (this.y > 0) this.vy = Math.max(MAX_FALL, this.vy - g);
        break;
      case 'dive':
        if (t === a) { this.vx = mv.vx * this.facing; this.vy = mv.vy; }
        if (this.y > 0) this.vy = Math.max(MAX_FALL, this.vy - g * 0.3);
        if (this.y > 0 && t >= b - 1) this.t = b - 2; // keep diving until landing
        break;
      case 'grab':
        if (t >= a && t < b && !this.moveConnected) m.tryCommandGrab(this, opp);
        break;
      case 'spin':
        if (t >= a && t < b) {
          this.vx = mv.vx * this.facing;
          const every = Math.max(4, Math.floor(mv.active / mv.hits));
          if ((t - a) % every === 0) this.hitSet = new Set();
        } else this.vx *= 0.7;
        break;
      case 'superBeam':
        if (t === a && !this.spawned) { this.spawned = true; m.spawnProjectile(this, mv.proj, false); }
        break;
      case 'superRush': case 'ultimate':
        if (t >= a && t < b) {
          this.vx = mv.vx * this.facing * (mv.kind === 'ultimate' && this.moveConnected ? 0 : 1);
          if (mv.kind === 'superRush') { const every = Math.max(4, Math.floor(mv.active / mv.hits)); if ((t - a) % every === 0) this.hitSet = new Set(); }
        } else this.vx *= 0.7;
        break;
      case 'counter': break;
      default: break;
    }
    const airborne = this.y > 0;
    if (t >= b + mv.recovery && !(airborne && (mv.kind === 'rising' || mv.kind === 'dive'))) {
      this.move = null; this.vx = 0;
      this.setState(airborne ? 'air' : 'idle');
      this.airAttackUsed = true;
    }
  }
  inCounterStance() {
    return this.state === 'special' && this.move?.kind === 'counter' && this.t >= this.move.startup && this.t < this.move.startup + this.move.active;
  }
}
