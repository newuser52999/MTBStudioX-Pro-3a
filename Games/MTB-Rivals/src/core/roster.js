// 40 original fighters, defined in fighters/*.json. Add a fighter by adding a file (see fighters/README.md).
// look: body shape + colours + features the 3D model builder understands.
// specials: names from SPECIALS (moves.js) with optional tuning.
import { compileSpecial, makeSupers } from './moves.js';

export const ARCHETYPES = {
  striker:  { walk: 4.2, back: 3.4, health: 1000, dmg: 1.0, chains: 'striker',  jump: 24 },
  ninja:    { walk: 4.8, back: 3.9, health: 950,  dmg: 0.95, chains: 'ninja',   jump: 26 },
  brute:    { walk: 3.3, back: 2.7, health: 1150, dmg: 1.15, chains: 'brute',   jump: 21 },
  grappler: { walk: 3.6, back: 3.0, health: 1100, dmg: 1.08, chains: 'grappler', jump: 22 },
  mystic:   { walk: 3.9, back: 3.3, health: 980,  dmg: 1.0, chains: 'mystic',   jump: 24 },
};

// The 40 fighters live in fighters/*.json (one editable file each). tools/fighters.mjs validates them
// and generates roster.data.js, which this module re-exports.
import { ROSTER_DATA } from './roster.data.js';
export const ROSTER = ROSTER_DATA;

export function buildFighterData(entry) {
  const a = ARCHETYPES[entry.arch];
  if (!a) throw new Error('unknown archetype ' + entry.arch);
  const d = { ...entry, stats: { ...a, ...(entry.statOverrides || {}) }, specials: entry.specials.map(([n, p]) => compileSpecial(n, p)) };
  d.supers = makeSupers(d);
  d.airDash = entry.arch === 'ninja' || entry.arch === 'mystic';
  return d;
}
