// Character data files: one JSON file per fighter in fighters/.
//   node tools/fighters.mjs build     validate fighters/*.json and write src/core/roster.data.js (run before vite build)
//   node tools/fighters.mjs check     validate only (exit 1 on any error)
// Format and rules: fighters/README.md
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const DIR = path.join(ROOT, 'fighters'), OUT = path.join(ROOT, 'src/core/roster.data.js');

export const SCHEMA = {
  archetypes: ['striker', 'ninja', 'brute', 'grappler', 'mystic'],
  builds: ['slim', 'athletic', 'heavy'],
  features: ['abdomen', 'armor', 'axe', 'beard', 'bald', 'cape', 'chains', 'chitin', 'circuitry', 'claws', 'crystal', 'furCloak', 'glowEyes', 'helmet', 'hood', 'horns', 'insectHead', 'kilt', 'longHair', 'mask', 'palmEmitter', 'robotic', 'shoulderPods', 'spiderLegs', 'sporran', 'staff', 'sword', 'tail', 'wings'],
  // special move -> tunable parameters [min, max] (color is any #rrggbb)
  specials: {
    bolt: { color: 1, dmg: [20, 200], speed: [4, 20] }, lowBolt: { color: 1, dmg: [20, 200], speed: [4, 20] },
    freeze: { color: 1, speed: [4, 20] }, missiles: { color: 1, count: [1, 12], dmg: [5, 80], speed: [4, 20] },
    teleport: { strike: 'bool' }, dashStrike: { dmg: [20, 200], vx: [6, 24] }, rising: { dmg: [20, 200] },
    groundPound: { color: 1, dmg: [20, 200] }, diveKick: { dmg: [20, 200], vx: [6, 24] }, slide: { dmg: [20, 200], vx: [6, 24] },
    grab: { dmg: [50, 300] }, counter: { dmg: [20, 250] }, spin: { dmg: [5, 60], hits: [1, 10], vx: [0, 16] },
    spear: { color: 1, dmg: [20, 200], speed: [4, 20] }, axeToss: { color: 1, dmg: [20, 200] }, legStorm: {},
  },
  stats: { walk: [2, 7], back: [1.5, 6], health: [600, 1500], dmg: [0.6, 1.5], jump: [16, 32] },
  look: { height: [0.8, 1.3] },
};

const HEX = /^#[0-9a-fA-F]{6}$/;
export function validate(f, file = 'fighter') {
  const e = [], at = (m) => e.push(`${file}: ${m}`);
  const range = (v, [a, b], name) => { if (typeof v !== 'number' || !(v >= a && v <= b)) at(`${name} must be a number ${a}–${b} (got ${JSON.stringify(v)})`); };
  if (!/^[a-z][a-z0-9_]{1,15}$/.test(f.id || '')) at('id must be 2–16 lowercase letters/digits, starting with a letter');
  if (typeof f.name !== 'string' || !f.name.trim() || f.name.length > 12) at('name must be 1–12 characters');
  if (typeof f.title !== 'string' || f.title.length > 24) at('title must be up to 24 characters');
  if (!SCHEMA.archetypes.includes(f.archetype)) at(`archetype must be one of ${SCHEMA.archetypes.join(', ')}`);
  for (const [k, v] of Object.entries(f.stats || {})) SCHEMA.stats[k] ? range(v, SCHEMA.stats[k], 'stats.' + k) : at(`unknown stat "${k}"`);
  const L = f.look || {};
  range(L.height, SCHEMA.look.height, 'look.height');
  if (!SCHEMA.builds.includes(L.build)) at(`look.build must be one of ${SCHEMA.builds.join(', ')}`);
  for (const c of ['skin', 'main', 'accent', 'glow']) if (!HEX.test(L[c] || '')) at(`look.${c} must be a colour like "#ff8800"`);
  for (const ft of L.features || []) if (!SCHEMA.features.includes(ft)) at(`unknown feature "${ft}"`);
  if (!Array.isArray(f.specials) || f.specials.length < 3 || f.specials.length > 6) at('specials must list 3–6 moves');
  const moves = (f.specials || []).map((s) => s?.move);
  for (const mv of new Set(moves)) if (moves.filter((x) => x === mv).length > 1) at(`special "${mv}" is listed twice (each move has its own button input)`);
  // unknown keys are usually typos: reject them
  const allow = (obj, keys, where) => { for (const k of Object.keys(obj || {})) if (!keys.includes(k)) at(`unknown field "${where}${k}" (allowed: ${keys.join(', ')})`); };
  allow(f, ['id', 'name', 'title', 'archetype', 'order', 'stats', 'look', 'specials'], '');
  allow(f.look, ['height', 'build', 'skin', 'main', 'accent', 'glow', 'features'], 'look.');
  for (const [i, s] of (f.specials || []).entries()) {
    const def = SCHEMA.specials[s?.move];
    if (!def) { at(`specials[${i}].move "${s?.move}" is not a known move`); continue; }
    for (const [k, v] of Object.entries(s)) {
      if (k === 'move') continue;
      if (!(k in def)) at(`specials[${i}] (${s.move}) has no "${k}" setting`);
      else if (def[k] === 1) { if (!HEX.test(v)) at(`specials[${i}].${k} must be a colour like "#ff8800"`); }
      else if (def[k] === 'bool') { if (typeof v !== 'boolean') at(`specials[${i}].${k} must be true or false`); }
      else range(v, def[k], `specials[${i}].${k}`);
    }
  }
  return e;
}

const hex = (s) => parseInt(s.slice(1), 16);
// JSON file -> the engine's roster entry
export function toEntry(f) {
  const L = f.look;
  return {
    id: f.id, name: f.name, arch: f.archetype, title: f.title || '', statOverrides: f.stats || {},
    look: { h: L.height, build: L.build, skin: hex(L.skin), c1: hex(L.main), c2: hex(L.accent), glow: hex(L.glow), features: L.features || [] },
    specials: f.specials.map(({ move, ...p }) => [move, Object.fromEntries(Object.entries(p).map(([k, v]) => [k, typeof v === 'string' && HEX.test(v) ? hex(v) : v]))]),
  };
}

export function loadAll(dir = DIR) {
  const files = fs.readdirSync(dir).filter((n) => n.endsWith('.json')).sort();
  const errors = [], list = [], ids = new Set();
  for (const n of files) {
    let f; try { f = JSON.parse(fs.readFileSync(path.join(dir, n), 'utf8')); } catch (err) { errors.push(`${n}: not valid JSON (${err.message})`); continue; }
    errors.push(...validate(f, n));
    if (f.id && n !== f.id + '.json') errors.push(`${n}: file name must be ${f.id}.json`);
    if (ids.has(f.id)) errors.push(`${n}: id "${f.id}" is used twice`); ids.add(f.id);
    list.push(f);
  }
  // keep the roster order stable: "order" field first, then file name
  list.sort((a, b) => (a.order ?? 1e9) - (b.order ?? 1e9) || a.id.localeCompare(b.id));
  return { list, errors };
}

const cmd = process.argv[2];
if (cmd === 'build' || cmd === 'check') {
  const { list, errors } = loadAll();
  if (errors.length) { console.error(errors.join('\n')); console.error(`\n${errors.length} error(s); nothing written.`); process.exit(1); }
  if (cmd === 'build') {
    fs.writeFileSync(OUT, '// GENERATED by tools/fighters.mjs from fighters/*.json. Edit the JSON files, not this file.\nexport const ROSTER_DATA = ' + JSON.stringify(list.map(toEntry), null, 1) + ';\n');
    console.log(`fighters: ${list.length} valid, wrote src/core/roster.data.js`);
  } else console.log(`fighters: ${list.length} valid`);
}
