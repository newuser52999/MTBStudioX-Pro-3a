// Character data files: every file valid, bad files rejected with clear messages, overrides reach the engine.
import fs from 'node:fs'; import os from 'node:os'; import path from 'node:path';
import { validate, toEntry, loadAll } from '../tools/fighters.mjs';
import { ROSTER, buildFighterData } from '../src/core/roster.js';
import { Match } from '../src/core/match.js';
let fails = 0; const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } };
const { list, errors } = loadAll();
check(errors.length === 0 && list.length === 40, 'all 40 fighter files valid: ' + errors.join('; '));
check(JSON.stringify(list.map(toEntry)) === JSON.stringify(ROSTER), 'roster.data.js matches the JSON files (run npm run fighters)');
const good = JSON.parse(fs.readFileSync('fighters/brann.json', 'utf8'));
const bad = (mut, expect) => { const f = structuredClone(good); mut(f); const e = validate(f, 'x.json'); check(e.some((m) => m.includes(expect)), `rejects: ${expect} (${e.join(' | ') || 'no error'})`); };
bad((f) => { f.archetype = 'wizard'; }, 'archetype');
bad((f) => { f.specials[0].move = 'hadouken'; }, 'not a known move');
bad((f) => { f.specials[1].vx = 99; }, 'specials[1].vx');
bad((f) => { f.specials[0].power = 5; }, 'has no "power"');
bad((f) => { f.look.glow = 'red'; }, 'look.glow');
bad((f) => { f.look.features.push('laserHat'); }, 'unknown feature');
bad((f) => { f.stats = { health: 99999 }; }, 'stats.health');
bad((f) => { f.id = 'Bad Id'; }, 'id must be');
bad((f) => { f.specials = f.specials.slice(0, 2); }, '3–6 moves');
bad((f) => { f.specials[1] = { move: f.specials[0].move }; }, 'listed twice');
bad((f) => { f.look.hieght = 1.1; }, 'unknown field "look.hieght"');
bad((f) => { f.colour = '#ffffff'; }, 'unknown field "colour"');
// review 8: menus must not assume 40 fighters or stages (a 41st file must be reachable)
const main = fs.readFileSync('src/main.js', 'utf8');
check(!/%\s*40\b|\*\s*40\)|\+ 40\)/.test(main), 'main.js has no hard-coded 40 in roster/stage wrapping');
// a duplicate id and a wrong file name are both caught
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftr'));
fs.writeFileSync(path.join(dir, 'brann.json'), JSON.stringify(good)); fs.writeFileSync(path.join(dir, 'other.json'), JSON.stringify(good));
const dup = loadAll(dir).errors.join(' ');
check(/used twice/.test(dup) && /must be brann.json/.test(dup), 'duplicate id / file name caught: ' + dup);
// a new fighter from a file plays in a real match, with its stat overrides applied
const mine = { ...structuredClone(good), id: 'testy', name: 'TESTY', stats: { health: 1400, walk: 5.5 }, specials: [{ move: 'bolt', color: '#ff00ff', dmg: 120 }, { move: 'rising' }, { move: 'slide' }] };
check(validate(mine).length === 0, 'custom fighter valid');
const d = buildFighterData(toEntry(mine));
check(d.stats.health === 1400 && d.stats.walk === 5.5 && d.specials[0].proj.dmg === 120 && d.specials[0].proj.color === 0xff00ff, 'overrides reach the engine');
const m = new Match(toEntry(mine), ROSTER[1], { id: 'x', gameplay: [] }, { roundsToWin: 1 });
check(m.f[0].maxHealth === 1400, 'custom fighter health in a match: ' + m.f[0].maxHealth);
console.log(fails ? fails + ' failed' : 'PASS fighter data files (20 checks)'); process.exit(fails ? 1 : 0);
