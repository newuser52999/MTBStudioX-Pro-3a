// MTB RIVALS: game flow (title, modes, select screens, fights, arcade ladder, cheats, options).
import './style.css';
import { Match, FPS } from './core/match.js';
import { RES, OUTPUTS, resById } from './render/resolution.js';
import { ROSTER, buildFighterData, ARCHETYPES } from './core/roster.js';
import { STAGES } from './core/stages.js';
import { CpuPlayer } from './core/ai.js';
import { GameView } from './render/view.js';
import { Audio } from './audio/audio.js';
import { Controls } from './ui/controls.js';
import { makePacer } from './ui/pacer.js';
import { Hud } from './ui/hud.js';

const app = document.getElementById('app');
const canvas = document.getElementById('view');
const ui = document.getElementById('ui');
const audio = new Audio();
const controls = new Controls(app);
const hud = new Hud(app); hud.show(false);

const save = (() => { try { return JSON.parse(localStorage.getItem('mtbrivals') || '{}'); } catch { return {}; } })();
const persist = () => { try { localStorage.setItem('mtbrivals', JSON.stringify(save)); } catch { /* private mode */ } };
const opts = Object.assign({ difficulty: 3, rounds: 2, music: 0.35, sfx: 0.8, voice: true, p2: 'cpu', fps: 120, render: matchMedia('(max-width: 900px)').matches ? '720p' : '2k', output: 'screen' }, save.opts || {});
delete opts.quality;
// If the last session died while a resolution was being tried (browser killed for memory), start at 1080p.
if (save.resPending) { opts.render = '1080p'; opts.output = 'screen'; save.resPending = false; save.opts = opts; try { localStorage.setItem('mtbrivals', JSON.stringify(save)); } catch {} }
const view = new GameView(canvas, { render: opts.render, output: opts.output });
view.onContextLost = () => { opts.render = '1080p'; opts.output = 'screen'; save.opts = opts; persist(); location.reload(); }; // GPU ran out of memory: fall back
const cheats = Object.assign({}, save.cheats || {});
let cheatsUnlocked = !!save.cheatsUnlocked;
audio.setVolumes(opts.sfx, opts.music); audio.voice = opts.voice;

const ARROW = { F: '→', B: '←', D: '↓', U: '↑', DF: '↘', DB: '↙' };
const moveText = (sp) => (sp.air ? 'Air ' : '') + sp.in[0].map((s) => ARROW[s]).join('') + ' + ' + sp.in[1];
const SPECIAL_NAMES = { bolt: 'Bolt', lowBolt: 'Ground Bolt', freeze: 'Frost Orb', missiles: 'Missile Swarm', teleport: 'Phase Step', dashStrike: 'Dash Strike', rising: 'Rising Strike', groundPound: 'Quake Pound', diveKick: 'Dive Kick', slide: 'Slide', grab: 'Command Grab', counter: 'Counter', spin: 'Whirlwind', spear: 'Palm Spear', axeToss: 'Axe Throw', legStorm: 'Leg Storm' };

let portraits = {};
let screen = null, match = null, cpu = [null, null], mode = null, ladder = null, acc = 0, last = performance.now(), paused = false;
let attract = null;

function setScreen(s) {
  screen = s; ui.innerHTML = ''; ui.className = s.cls || ''; if (s.build) s.build(ui);
  // Touch / mouse: tap a list item to choose it; tap anywhere on a "press start" screen to continue.
  ui.querySelectorAll('.panel > ul:not(.tips) > li').forEach((li, k) => { if (!li.dataset.k) li.addEventListener('click', () => { if (screen !== s) return; s.i = k; s.input('ok'); }); });
  if (controls.hasTouch && s.cls !== 'fight' && s !== Title) {
    const b = el('<button class="tback">‹ BACK</button>'); b.addEventListener('click', () => { if (screen === s) s.input('back'); }); ui.appendChild(b);
  }
  if (ui.querySelector('.blink')) ui.firstChild?.addEventListener('click', (e) => { if (screen === s && !e.target.closest('li')) s.input('ok'); });
}
function el(html) { const d = document.createElement('div'); d.innerHTML = html.trim(); return d.firstChild; }

// ---------- attract mode (live CPU fight behind menus) ----------
function startAttract() {
  const a = ROSTER[Math.floor(Math.random() * ROSTER.length)], b = ROSTER[Math.floor(Math.random() * ROSTER.length)];
  const st = STAGES[Math.floor(Math.random() * STAGES.length)];
  attract = new Match(a, b, st, { cheats: {} });
  cpu = [new CpuPlayer(4, (Math.random() * 1e9) | 0), new CpuPlayer(4, (Math.random() * 1e9) | 0)];
  view.startMatch(attract);
  match = null;
}

// ---------- screens ----------
const Title = {
  cls: 'title',
  build(root) {
    root.appendChild(el(`<div class="titlebox"><h1>MTB <span>RIVALS</span></h1><h2>${ROSTER.length} FIGHTERS · ${STAGES.length} REALMS</h2>
      <p class="blink">PRESS START</p><p class="small">Keyboard · Gamepad · Touch</p></div>`));
  },
  input(a) { if (a === 'ok') { audio.ensure(); audio.play('select'); setScreen(Menu); } },
};

const code = ['down', 'up', 'left', 'right', 'bl', 'bl', 'run'];
let codeIdx = 0;
const Menu = {
  cls: 'menu', i: 0,
  items() { return ['ARCADE', 'VERSUS', 'TEAM BATTLE', 'TRAINING', 'HOW TO PLAY', 'OPTIONS', ...(cheatsUnlocked ? ['CHEATS'] : [])]; },
  build(root) {
    const it = this.items();
    root.appendChild(el(`<div class="panel left"><h1 class="logo">MTB <span>RIVALS</span></h1><ul>${it.map((t, k) => `<li class="${k === this.i ? 'sel' : ''}" data-k="${k}">${t}</li>`).join('')}</ul>
      <p class="hint">${cheatsUnlocked ? 'Cheat menu unlocked' : 'Rumour: a secret code on this menu opens a hidden menu… (on touch, the logo hides a secret too)'}</p></div>`));
    root.querySelectorAll('li').forEach((li) => li.addEventListener('click', () => { this.i = +li.dataset.k; this.input('ok'); }));
    root.querySelector('.logo').addEventListener('click', () => { if (++this.taps >= 7) { this.taps = 0; for (const c of code) this.input(c); } });
  },
  taps: 0,
  input(a) {
    if (a === code[codeIdx]) { codeIdx++; if (codeIdx === code.length) { codeIdx = 0; cheatsUnlocked = true; save.cheatsUnlocked = true; persist(); audio.play('cheat'); hud.announce('CHEATS UNLOCKED'); hud.show(true); setTimeout(() => hud.show(!!match), 1500); setScreen(Menu); return; } }
    else if (a !== 'ok' && a !== 'back') codeIdx = a === code[0] ? 1 : 0;
    const it = this.items();
    if (a === 'up') { this.i = (this.i + it.length - 1) % it.length; audio.play('ui'); setScreen(Menu); }
    if (a === 'down') { this.i = (this.i + 1) % it.length; audio.play('ui'); setScreen(Menu); }
    if (a === 'back') setScreen(Title);
    if (a === 'ok') {
      audio.play('select');
      const t = it[this.i];
      if (t === 'ARCADE') { mode = 'arcade'; setScreen(Select(1)); }
      if (t === 'VERSUS') { mode = 'versus'; setScreen(Select(2)); }
      if (t === 'TEAM BATTLE') { mode = 'team'; setScreen(Select(2, 2)); }
      if (t === 'TRAINING') { mode = 'training'; setScreen(Select(2)); }
      if (t === 'OPTIONS') setScreen(Options);
      if (t === 'CHEATS') setScreen(Cheats);
      if (t === 'HOW TO PLAY') setScreen(HowTo);
    }
  },
};

function Select(players, per = 1) {
  return {
    cls: 'select', cur: [0, ROSTER.length - 1], picks: [], turn: 0,
    build(root) {
      const p = this.turn, c = ROSTER[this.cur[p]];
      const d = buildFighterData(c), arch = ARCHETYPES[c.arch];
      root.appendChild(el(`<div class="selwrap">
        <h2>${p === 0 ? 'PLAYER 1' : (mode === 'versus' || mode === 'team') && opts.p2 === 'human' ? 'PLAYER 2' : 'CHOOSE OPPONENT'} · ${per > 1 ? 'PICK FIGHTER ' + ((this.picks.length % per) + 1) + ' OF ' + per : 'SELECT YOUR FIGHTER'}</h2>
        <div class="grid">${ROSTER.map((r, k) => `<div class="cell ${k === this.cur[p] ? 'on p' + p : ''} ${this.picks.includes(k) ? 'pk0' : ''}" data-k="${k}" style="--g:#${r.look.glow.toString(16).padStart(6, '0')}"><img src="${portraits[r.id] || ''}" alt=""><span>${r.name}</span></div>`).join('')}</div>
        <div class="info"><img src="${portraits[c.id] || ''}" alt=""><div><h3>${c.name}</h3><h4>${c.title} · ${c.arch.toUpperCase()}</h4>
          <p>Health ${arch.health} · Speed ${arch.walk} · Power ×${arch.dmg}</p>
          <ul>${d.specials.map((s) => `<li><b>${SPECIAL_NAMES[s.name]}</b> ${moveText(s)}</li>`).join('')}<li><b>Super</b> ↓↘→ ↓↘→ + punch (1 bar)</li><li><b>Ultimate</b> ↓↘→ ↓↘→ + kick (3 bars)</li><li><b>Finale</b> ↓↓→ + HP (after winning)</li></ul></div></div>
        <p class="hint">Move: arrows / WASD · Pick: U or Enter · Back: I or Esc</p></div>`));
      root.querySelectorAll('.cell').forEach((cell) => cell.addEventListener('click', () => { if (this.cur[p] === +cell.dataset.k) this.input('ok'); else { this.cur[p] = +cell.dataset.k; setScreen(this); } }));
    },
    input(a) {
      const p = this.turn;
      const move = (dx, dy) => { let k = this.cur[p]; const N = ROSTER.length; k = (k + dx + N) % N; if (dy) k = (k + dy * 8 + N * 8) % N; this.cur[p] = k; audio.play('ui', { f: 520 }); setScreen(this); };
      if (a === 'left') move(-1, 0); if (a === 'right') move(1, 0); if (a === 'up') move(0, -1); if (a === 'down') move(0, 1);
      if (a === 'back') { if (this.picks.length) { this.picks.pop(); this.turn = this.picks.length < per ? 0 : 1; setScreen(this); } else setScreen(Menu); }
      if (a === 'ok') {
        audio.play('select'); audio.say(ROSTER[this.cur[p]].name);
        this.picks.push(this.cur[p]);
        if (this.picks.length < players * per) { this.turn = this.picks.length < per ? 0 : 1; setScreen(this); return; }
        const P = this.picks.map((k) => ROSTER[k]);
        if (mode === 'arcade') startArcade(P[0]);
        else if (per > 1) setScreen(StageSelect(P[0], P[per], [P[1], P[per + 1]]));
        else setScreen(StageSelect(P[0], P[1]));
      }
    },
  };
}

function StageSelect(a, b, partners) {
  return {
    cls: 'select', cur: cheats.randomStage ? Math.floor(Math.random() * STAGES.length) : 0,
    build(root) {
      const s = STAGES[this.cur];
      root.appendChild(el(`<div class="selwrap"><h2>SELECT REALM</h2>
        <div class="grid stages">${STAGES.map((st, k) => `<div class="cell st ${k === this.cur ? 'on p0' : ''} th-${st.theme}" data-k="${k}"><span>${st.name}</span></div>`).join('')}</div>
        <div class="info"><div><h3>${s.name}</h3><h4>${s.theme.toUpperCase()} · ${s.weather === 'none' ? 'clear' : s.weather}</h4>
        <p>Changes during the fight: ${s.events.map(([t, e]) => `${e.replace(/([A-Z])/g, ' $1').toLowerCase()} at ${t}s`).join(', ')}</p></div></div></div>`));
      root.querySelectorAll('.cell').forEach((cell) => cell.addEventListener('click', () => { if (this.cur === +cell.dataset.k) this.input('ok'); else { this.cur = +cell.dataset.k; setScreen(this); } }));
    },
    input(act) {
      const move = (d) => { this.cur = (this.cur + d + STAGES.length) % STAGES.length; audio.play('ui', { f: 520 }); setScreen(this); };
      if (act === 'left') move(-1); if (act === 'right') move(1); if (act === 'up') move(-8); if (act === 'down') move(8);
      if (act === 'back') setScreen(partners ? Select(2, 2) : Select(2));
      if (act === 'ok') { audio.play('select'); startFight(a, b, STAGES[this.cur], { p2Human: (mode === 'versus' || mode === 'team') && opts.p2 === 'human', training: mode === 'training', partners }); }
    },
  };
}

const Options = {
  cls: 'menu', i: 0,
  rows() {
    return [['CPU DIFFICULTY', ['', 'EASY', 'NORMAL', 'HARD', 'VERY HARD', 'MASTER'][opts.difficulty]], ['ROUNDS TO WIN', opts.rounds], ['MUSIC', Math.round(opts.music * 10)], ['EFFECTS', Math.round(opts.sfx * 10)],
      ['ANNOUNCER', opts.voice ? 'ON' : 'OFF'], ['VERSUS PLAYER 2', opts.p2 === 'human' ? 'HUMAN' : 'CPU'], ['RENDER RES', resById(opts.render).name + (view.plan.capped ? ' (GPU MAX ' + view.plan.render[0] + '×' + view.plan.render[1] + ')' : '')],
      ['FRAME RATE', (opts.fps ? opts.fps + ' HZ' : 'MAX') + (measured ? ' · NOW ' + measured : '')], ['OUTPUT RES', OUTPUTS.find((o) => o.id === opts.output).name + ' · ' + view.plan.output[0] + '×' + view.plan.output[1] + ' ' + view.plan.mode.toUpperCase() + (opts.output !== 'screen' ? ' (WIDTH, WINDOW SHAPE)' : '')], ['BACK', '']];
  },
  build(root) { root.appendChild(el(`<div class="panel left"><h1 class="logo">OPTIONS</h1><ul>${this.rows().map(([k, v], n) => `<li class="${n === this.i ? 'sel' : ''}">${k} <em>${v}</em></li>`).join('')}</ul><p class="hint">Left / right to change. Render above output = downscale (sharper, heavier). 8K+ needs a strong GPU.</p></div>`)); },
  input(a) {
    const n = this.rows().length;
    if (a === 'up') this.i = (this.i + n - 1) % n; if (a === 'down') this.i = (this.i + 1) % n;
    const d = a === 'left' ? -1 : a === 'right' || a === 'ok' ? 1 : 0;
    if (d) {
      if (this.i === 0) opts.difficulty = Math.max(1, Math.min(5, opts.difficulty + d));
      if (this.i === 1) opts.rounds = Math.max(1, Math.min(3, opts.rounds + d));
      if (this.i === 2) opts.music = Math.max(0, Math.min(1, +(opts.music + d * 0.1).toFixed(1)));
      if (this.i === 3) opts.sfx = Math.max(0, Math.min(1, +(opts.sfx + d * 0.1).toFixed(1)));
      if (this.i === 4) opts.voice = !opts.voice;
      if (this.i === 5) opts.p2 = opts.p2 === 'human' ? 'cpu' : 'human';
      const cyc = (list, id) => list[(list.findIndex((r) => r.id === id) + d + list.length) % list.length].id;
      if (this.i === 6) { opts.render = cyc(RES, opts.render); save.resPending = true; persist(); view.setResolution({ render: opts.render }); view.framesSinceRes = 0; }
      if (this.i === 7) { const L = FRAME_RATES; opts.fps = L[(L.indexOf(opts.fps) + d + L.length) % L.length]; }
      if (this.i === 8) { opts.output = cyc(OUTPUTS, opts.output); view.setResolution({ output: opts.output }); }
      if (this.i === 9 && a === 'ok') { setScreen(Menu); return; }
      audio.setVolumes(opts.sfx, opts.music); audio.voice = opts.voice; save.opts = opts; persist(); audio.play('ui');
    }
    if (a === 'back') { setScreen(Menu); return; }
    setScreen(Options);
  },
};

const CHEAT_LIST = [['infiniteP1', 'INFINITE HEALTH P1'], ['infiniteP2', 'INFINITE HEALTH P2'], ['oneHit', 'ONE-HIT KNOCKOUTS'], ['freeSpecials', 'FREE SURGE SPECIALS'],
  ['noTimer', 'NO TIMER'], ['lowGravity', 'LOW GRAVITY'], ['fastRun', 'ENDLESS RUN'], ['bigHeads', 'BIG HEADS'], ['turbo', 'TURBO SPEED'], ['shadowTrails', 'SHADOW TRAILS'],
  ['randomStage', 'RANDOM REALM'], ['darkStage', 'DARK REALMS']];
const Cheats = {
  cls: 'menu cheats', i: 0,
  build(root) { root.appendChild(el(`<div class="panel left"><h1 class="logo">CHEAT <span>MENU</span></h1><ul>${CHEAT_LIST.map(([k, t], n) => `<li class="${n === this.i ? 'sel' : ''}">${t} <em class="${cheats[k] ? 'on' : ''}">${cheats[k] ? 'ON' : 'OFF'}</em></li>`).join('')}<li class="${this.i === CHEAT_LIST.length ? 'sel' : ''}">BACK</li></ul></div>`)); },
  input(a) {
    const n = CHEAT_LIST.length + 1;
    if (a === 'up') this.i = (this.i + n - 1) % n; if (a === 'down') this.i = (this.i + 1) % n;
    if ((a === 'ok' || a === 'left' || a === 'right')) {
      if (this.i === CHEAT_LIST.length) { if (a === 'ok') { setScreen(Menu); return; } }
      else { const k = CHEAT_LIST[this.i][0]; cheats[k] = !cheats[k]; save.cheats = cheats; persist(); audio.play(cheats[k] ? 'cheat' : 'ui'); }
    }
    if (a === 'back') { setScreen(Menu); return; }
    setScreen(Cheats);
  },
};

const HowTo = {
  cls: 'menu',
  build(root) {
    root.appendChild(el(`<div class="panel wide"><h1 class="logo">HOW TO <span>PLAY</span></h1>
      <table><tr><th></th><th>Player 1</th><th>Player 2</th><th>Gamepad</th></tr>
      <tr><td>Move / jump / crouch</td><td>W A S D</td><td>Arrow keys</td><td>D-pad / stick</td></tr>
      <tr><td>Low punch · High punch</td><td>U · I</td><td>Num 4 · 5 (or [ ])</td><td>X · Y</td></tr>
      <tr><td>Low kick · High kick</td><td>J · K</td><td>Num 1 · 2 (or ; ')</td><td>A · B</td></tr>
      <tr><td>Block · Run</td><td>L or Space · O</td><td>Num 0 · 6 (or / .)</td><td>R1 · R2</td></tr></table>
      <ul class="tips"><li>Block is a button: hold it. Crouch-block stops lows, stand-block stops overheads (jump attacks).</li>
      <li>↓ + High punch is an uppercut launcher: juggle after it. ↓ + High kick sweeps.</li>
      <li>Chains: press buttons in rhythm (for example LP, LP, HP), then cancel into a special when it connects.</li>
      <li>Throw: → or ← + LP up close. Escape a throw by pressing LP as you are grabbed.</li>
      <li>Meter: 3 bars. Surge (half a bar): hold Block while doing a special. Super (1 bar): ↓↘→ ↓↘→ + punch. Ultimate (3 bars): ↓↘→ ↓↘→ + kick, a cinematic finisher.</li>
      <li>Air combos: after an uppercut hits, press ↑ to super-jump after your rival and chain up to 4 air attacks. Ninja and mystic fighters can air-dash: → → in the air.</li>
      <li>Pushblock: press LP + HP while blocking to shove the attacker away.</li>
      <li>Team Battle (2v2): press Run + Block together to tag your partner in. A benched fighter slowly recovers some health. A round ends when both fighters on a team are down.</li>
      <li>Run: hold Run and forward. Backdash: tap ← ←.</li>
      <li>Win the match, then enter ↓ ↓ → + HP while your rival is dazed for a Finale.</li>
      <li>Pause: Esc or Start. Every realm changes during the fight; some changes affect movement.</li></ul>
      <p class="hint">Back: Esc / I</p></div>`));
  },
  input(a) { if (a === 'back' || a === 'ok') setScreen(Menu); },
};

// ---------- fights ----------
function startFight(a, b, stage, o = {}) {
  attract = null;
  const st = cheats.randomStage ? STAGES[Math.floor(Math.random() * STAGES.length)] : stage;
  match = new Match(a, b, st, { cheats, roundsToWin: o.training ? 99 : opts.rounds, training: o.training, partners: o.partners });
  match.partnersEntries = o.partners;
  cpu = [null, o.p2Human || o.training ? null : new CpuPlayer(o.level ?? opts.difficulty, (Math.random() * 1e9) | 0)];
  match.p2Human = o.p2Human; match.isTraining = o.training;
  const layers = view.startMatch(match);
  hud.setup(match); hud.show(true); controls.showTouch(true);
  audio.startMusic(st.theme, st.id.length * 97);
  setScreen({ cls: 'fight', usesPause: true, build(root) { root.appendChild(el(`<div class="vsbar"><b>${a.name}</b> vs <b>${b.name}</b><span>${st.name} · ${layers} layers</span></div>`)); setTimeout(() => root.querySelector('.vsbar')?.classList.add('gone'), 2500); }, input(x) { if (x === 'pause') pause(); } });
  paused = false;
}
function startArcade(player) {
  const others = ROSTER.filter((r) => r.id !== player.id && r.id !== 'omen' && r.id !== 'cairn');
  for (let i = others.length - 1; i > 0; i--) { const j = Math.floor(Math.random() * (i + 1)); [others[i], others[j]] = [others[j], others[i]]; }
  const foes = [...others.slice(0, 8), ROSTER.find((r) => r.id === 'cairn'), ROSTER.find((r) => r.id === 'omen')].filter((r) => r.id !== player.id);
  ladder = { player, foes, i: 0 };
  showLadder();
}
function showLadder() {
  const L = ladder;
  setScreen({
    cls: 'select',
    build(root) {
      root.appendChild(el(`<div class="selwrap ladder"><h2>ARCADE · FIGHT ${L.i + 1} OF ${L.foes.length}</h2><div class="tower">${L.foes.map((f, k) => `<div class="rung ${k === L.i ? 'now' : k < L.i ? 'done' : ''}"><img src="${portraits[f.id]}"><span>${f.name}</span></div>`).reverse().join('')}</div><p class="blink">PRESS START</p></div>`));
    },
    input(a) {
      if (a === 'ok') { const lvl = Math.min(5, Math.max(1, opts.difficulty - 1 + Math.floor(L.i / 3))); startFight(L.player, L.foes[L.i], STAGES[(L.i * 4 + 3) % STAGES.length], { level: lvl }); }
      if (a === 'back') { ladder = null; setScreen(Menu); }
    },
  });
}
function endFight() {
  const won = match.winner?.side === 0;
  hud.show(false); controls.showTouch(false); audio.stopMusic();
  const w = match.winner;
  if (mode === 'arcade' && ladder) {
    if (won) {
      ladder.i++;
      if (ladder.i >= ladder.foes.length) {
        const p = ladder.player; ladder = null; match = null; startAttract();
        setScreen({ cls: 'menu', build(root) { root.appendChild(el(`<div class="panel wide ending"><img src="${portraits[p.id]}"><h1 class="logo">${p.name} <span>CHAMPION</span></h1><p>${p.title} has conquered all forty realms. The rifts close, and a new legend is written.</p><p class="blink">PRESS START</p></div>`)); }, input(a) { if (a === 'ok' || a === 'back') setScreen(Menu); } });
        return;
      }
      match = null; startAttract(); showLadder(); return;
    }
    const L = ladder; match = null; startAttract();
    setScreen({ cls: 'menu', i: 0, build(root) { root.appendChild(el(`<div class="panel left"><h1 class="logo">CONTINUE?</h1><ul><li class="${this.i === 0 ? 'sel' : ''}">YES</li><li class="${this.i === 1 ? 'sel' : ''}">NO</li></ul></div>`)); },
      input(a) { if (a === 'back') { ladder = null; setScreen(Menu); return; } if (a === 'up' || a === 'down') { this.i ^= 1; setScreen(this); } if (a === 'ok') { if (this.i === 0) showLadder(); else { ladder = null; setScreen(Menu); } void L; } } });
    return;
  }
  const again = { a: match.team ? match.team[0][0].data : match.f[0].data, b: match.team ? match.team[1][0].data : match.f[1].data, stage: match.stage, p2Human: match.p2Human, training: match.isTraining, partners: match.partnersEntries };
  match = null; startAttract();
  setScreen({ cls: 'menu', i: 0, build(root) { root.appendChild(el(`<div class="panel left"><h1 class="logo">${w ? w.data.name : 'DRAW'} <span>${w ? 'WINS' : ''}</span></h1><ul>${['REMATCH', 'CHARACTER SELECT', 'MAIN MENU'].map((t, k) => `<li class="${k === this.i ? 'sel' : ''}">${t}</li>`).join('')}</ul></div>`)); },
    input(a) { if (a === 'back') { setScreen(Menu); return; } if (a === 'up') this.i = (this.i + 2) % 3; if (a === 'down') this.i = (this.i + 1) % 3; if (a === 'ok') { if (this.i === 0) { startFight(ROSTER.find((r) => r.id === again.a.id), ROSTER.find((r) => r.id === again.b.id), again.stage, again); return; } if (this.i === 1) { setScreen(again.partners ? Select(2, 2) : Select(2)); return; } setScreen(Menu); return; } setScreen(this); } });
}
function pause() {
  if (!match) return;
  paused = true; audio.stopMusic(); hud.show(false); controls.showTouch(false);
  const me = match.f[0].data;
  setScreen({ cls: 'menu', usesPause: true, i: 0, build(root) { root.appendChild(el(`<div class="panel left"><h1 class="logo">PAUSED</h1><ul>${['RESUME', 'RESTART', 'QUIT'].map((t, k) => `<li class="${k === this.i ? 'sel' : ''}">${t}</li>`).join('')}</ul>
      <div class="moves"><h3>${me.name} · MOVES</h3>${me.specials.map((s) => `<p><b>${SPECIAL_NAMES[s.name]}</b> ${moveText(s)}</p>`).join('')}<p><b>Uppercut</b> ↓ + HP</p><p><b>Sweep</b> ↓ + HK</p><p><b>Throw</b> → + LP close</p><p><b>Super</b> ↓↘→↓↘→ + P</p><p><b>Ultimate</b> ↓↘→↓↘→ + K</p><p><b>Super jump</b> ↑ after an uppercut hits</p><p><b>Pushblock</b> LP+HP while blocking</p><p><b>Finale</b> ↓↓→ + HP</p></div></div>`)); },
    input(a) {
      if (a === 'up') this.i = (this.i + 2) % 3; if (a === 'down') this.i = (this.i + 1) % 3;
      if (a === 'back' || a === 'pause' || (a === 'ok' && this.i === 0)) { paused = false; hud.show(true); controls.showTouch(true); audio.startMusic(match.stage.theme, match.stage.id.length * 97); setScreen({ cls: 'fight', usesPause: true, build() {}, input(x) { if (x === 'pause') pause(); } }); return; }
      if (a === 'ok' && this.i === 1) { const m = match; const lead = (i) => (m.team ? m.team[i][0] : m.f[i]).data.id; startFight(ROSTER.find((r) => r.id === lead(0)), ROSTER.find((r) => r.id === lead(1)), m.stage, { p2Human: m.p2Human, training: m.isTraining, partners: m.partnersEntries }); return; }
      if (a === 'ok' && this.i === 2) { hud.show(false); controls.showTouch(false); match = null; ladder = null; startAttract(); setScreen(Menu); return; }
      setScreen(this);
    } });
}

// ---------- main loop ----------
// Frame rate: 60 Hz lowest, 120 Hz default, up to 500 Hz or MAX (whatever the display refreshes at).
// The browser can never draw faster than the monitor; the cap only holds frames back.
export const FRAME_RATES = [60, 120, 144, 165, 240, 360, 500, 0]; // 0 = MAX
let measured = 0, mCount = 0, mStart = -1;
const pace = makePacer();
function loop(now) {
  requestAnimationFrame(loop);
  const cap = opts.fps || 0;
  if (!pace(now, cap)) return; // hold this display refresh, the cap is lower
  const dt = Math.min(0.1, (now - last) / 1000); last = now;
  if (mStart < 0) mStart = now;
  if (++mCount >= 30) { measured = Math.round((mCount * 1000) / (now - mStart)); mCount = 0; mStart = now; }
  tick(dt);
}
function tick(dt) {
  for (let a of controls.menu()) {
    const s = screen; if (!s?.input) continue;
    if (a === 'pause' && !s.usesPause) { if (controls.lastWasEsc) continue; a = 'ok'; } // Start = OK on menus
    s.input(a); if (screen !== s) break;
  } // one press never acts on two screens
  const m = match || attract;
  if (!m) return;
  if (!paused) {
    const speed = (match && cheats.turbo ? 1.3 : 1) * (view.slowmo ? 0.35 : 1);
    if (view.slowmo) view.slowmo = Math.max(0, view.slowmo - dt);
    acc += dt * FPS * speed;
    let steps = 0;
    while (acc >= 1 && steps < 14) {
      acc--; steps++;
      for (const f of m.team ? m.team.flat() : m.f) { f.px = f.x; f.py = f.y; } // for smooth drawing between ticks
      const i0 = match && !match.demo ? controls.read(0) : cpu[0].input(m.f[0], m.f[1], m);
      const i1 = match ? (cpu[1] ? cpu[1].input(m.f[1], m.f[0], m) : match.p2Human ? controls.read(1) : { dir: 5, held: 0 }) : cpu[1].input(m.f[1], m.f[0], m);
      const ev = m.step([i0, i1]);
      if (match) { view.onEvents(ev, audio, hud); if (ev.some((e) => e.type === 'matchOver')) { endFight(); return; } }
      else { view.onEvents(ev.filter((e) => e.type !== 'announce'), { play() {}, say() {} }, { combo() {}, announce() {}, flashText() {}, stageEvent() {} }); if (ev.some((e) => e.type === 'matchOver')) { startAttract(); return; } }
    }
    if (acc > 8) acc = 0;
  }
  view.alpha = paused ? 1 : Math.min(1, acc);
  if (match) hud.update(match, dt);
  view.frame(paused ? 0 : dt);
  // the new resolution has drawn 10 frames without the tab dying: it is safe to keep
  if (save.resPending && view.framesSinceRes !== undefined && ++view.framesSinceRes >= 10) { save.resPending = false; persist(); }
}

// ---------- boot ----------
ui.innerHTML = `<div class="boot">Forging ${ROSTER.length} fighters…</div>`;
setTimeout(() => {
  portraits = GameView.portraits(ROSTER.map(buildFighterData));
  const hm = /^#movie-(\w+)-(\w+)-(\w+)/.exec(location.hash);
  if (hm) {
    // Cinematic demo: two CPU fighters, HUD on, no menus (used to record the trailer).
    startFight(ROSTER.find((r) => r.id === hm[1]), ROSTER.find((r) => r.id === hm[2]), STAGES.find((s) => s.id === hm[3]), { level: 5 });
    match.demo = true; match.roundsToWin = 1; cpu[0] = new CpuPlayer(5, 99); controls.showTouch(false); ui.innerHTML = '';
  } else { startAttract(); setScreen(Title); }
  if (/-capture$/.test(location.hash) || /capture/.test(location.search)) window.__tick = (d) => tick(d); else requestAnimationFrame(loop);
  window.__game = { __tickDt: (d) => tick(d), testOpt: (row) => { if (screen !== Options) setScreen(Options); Options.i = Options.rows().findIndex((r) => r[0] === row); Options.input('right'); }, get match() { return match; }, get screen() { return screen; }, portraits: () => Object.keys(portraits).length, view };
}, 30);
