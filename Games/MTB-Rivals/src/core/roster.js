// 40 original fighters. Add your own by appending an entry: the engine, menus and tests pick it up.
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

const F = (id, name, arch, title, look, specials) => ({ id, name, arch, title, look, specials });
const L = (h, build, skin, c1, c2, glow, features) => ({ h, build, skin, c1, c2, glow, features });

export const ROSTER = [
  F('vyre', 'VYRE', 'mystic', 'Storm Lancer', L(1.02, 'athletic', 0xc8a486, 0x1d2b4a, 0x9fb7d8, 0x66aaff, ['shoulderPods', 'glowEyes', 'armor', 'longHair', 'circuitry', 'palmEmitter']),
    [['spear', { color: 0x77bbff }], ['missiles', { count: 8 }], ['teleport'], ['rising']]),
  F('brann', 'BRANN', 'brute', 'Highland Axe', L(1.08, 'heavy', 0xd9a77f, 0x2f5d3a, 0x8a1c1c, 0xffcc66, ['kilt', 'axe', 'beard', 'longHair', 'furCloak', 'sporran']),
    [['axeToss'], ['dashStrike', { vx: 16 }], ['groundPound'], ['grab']]),
  F('skitter', 'SKITTER', 'ninja', 'Hive Stalker', L(0.98, 'slim', 0x3a4a2a, 0x2a3320, 0xb7d94a, 0xbfff3a, ['spiderLegs', 'glowEyes', 'claws', 'insectHead', 'abdomen', 'chitin']),
    [['legStorm'], ['lowBolt', { color: 0xb7ff44 }], ['diveKick'], ['teleport', { strike: false }]]),
  F('kaida', 'KAIDA', 'ninja', 'Moon Blade', L(0.97, 'slim', 0xe8c3a0, 0x2a1838, 0xd8d0f0, 0xcc88ff, ['hood', 'sword', 'cape']),
    [['bolt', { color: 0xcc88ff }], ['slide'], ['teleport'], ['diveKick']]),
  F('torvan', 'TORVAN', 'grappler', 'Iron Bastion', L(1.12, 'heavy', 0xb58863, 0x55575c, 0xc9a23a, 0xffaa33, ['armor', 'helmet', 'bald']),
    [['grab', { dmg: 200 }], ['groundPound'], ['counter'], ['dashStrike', { vx: 14 }]]),
  F('ixel', 'IXEL', 'mystic', 'Glass Oracle', L(1.0, 'slim', 0x9ad6e6, 0x1c5a6e, 0xe0fbff, 0x88ffff, ['crystal', 'glowEyes', 'bald']),
    [['freeze'], ['bolt', { color: 0x99ffff, speed: 13 }], ['teleport', { strike: false }], ['counter']]),
  F('rook', 'ROOK', 'striker', 'Street Titan', L(1.03, 'athletic', 0x8d5a3b, 0x2b2b2b, 0xe04a2a, 0xff6633, ['beard']),
    [['dashStrike'], ['rising'], ['bolt', { color: 0xff6633 }], ['slide']]),
  F('selka', 'SELKA', 'striker', 'Tide Dancer', L(0.96, 'athletic', 0xf0cdb0, 0x0e5a7a, 0xf6e7c1, 0x44ddff, ['longHair']),
    [['lowBolt', { color: 0x44ddff }], ['spin'], ['diveKick'], ['rising', { dmg: 95 }]]),
  F('gorm', 'GORM', 'brute', 'Mountain Tusk', L(1.18, 'heavy', 0x6e7a5a, 0x4a3520, 0xcfc6a0, 0xaaff88, ['horns', 'tail', 'claws']),
    [['groundPound', { dmg: 95 }], ['grab'], ['dashStrike', { vx: 13, dmg: 120 }], ['counter']]),
  F('nyx', 'NYX', 'ninja', 'Night Veil', L(0.99, 'slim', 0xd7b59a, 0x101018, 0x5a2a6a, 0x9955ff, ['mask', 'hood', 'glowEyes']),
    [['teleport'], ['freeze', { color: 0x9955ff }], ['slide'], ['spin', { hits: 6 }]]),
  F('orrin', 'ORRIN', 'mystic', 'Ember Sage', L(1.04, 'athletic', 0xc09070, 0x6a1a10, 0xf0b040, 0xff7722, ['beard', 'staff', 'cape']),
    [['bolt', { color: 0xff7722, dmg: 100 }], ['lowBolt', { color: 0xffaa22 }], ['rising'], ['counter']]),
  F('zell', 'ZELL', 'striker', 'Circuit Fist', L(1.0, 'athletic', 0xa0a8b0, 0x303844, 0x22e0a0, 0x22ffaa, ['robotic', 'glowEyes', 'helmet', 'circuitry']),
    [['missiles', { count: 4, color: 0x22ffaa }], ['dashStrike'], ['rising'], ['freeze', { color: 0x22ffaa }]]),
  F('maera', 'MAERA', 'grappler', 'Serpent Queen', L(1.01, 'athletic', 0xcfa07a, 0x21432b, 0xd4af37, 0x77ff55, ['tail', 'longHair', 'armor']),
    [['grab'], ['slide', { vx: 17 }], ['lowBolt', { color: 0x77ff55 }], ['spin']]),
  F('halvar', 'HALVAR', 'brute', 'Frost Warden', L(1.14, 'heavy', 0xe8d0c0, 0x2c4a66, 0xdfe9f2, 0xaaddff, ['beard', 'helmet', 'axe']),
    [['freeze'], ['axeToss', { color: 0xaaddff }], ['groundPound'], ['grab']]),
  F('juno', 'JUNO', 'striker', 'Sky Pilot', L(0.95, 'slim', 0xf2d0b5, 0x8a3a1a, 0xf0e0c0, 0xffdd55, ['helmet', 'shoulderPods']),
    [['missiles', { count: 6 }], ['diveKick', { vx: 14 }], ['dashStrike'], ['rising']]),
  F('krag', 'KRAG', 'brute', 'Bone Breaker', L(1.2, 'heavy', 0x8a6a50, 0x3a2a1a, 0x9a9a9a, 0xff3322, ['bald', 'chains', 'claws']),
    [['grab', { dmg: 220 }], ['groundPound'], ['counter'], ['dashStrike', { vx: 12 }]]),
  F('liora', 'LIORA', 'mystic', 'Sun Weaver', L(0.98, 'slim', 0xe9c39c, 0xe0a020, 0xffffff, 0xffee88, ['longHair', 'cape', 'wings']),
    [['bolt', { color: 0xffee88 }], ['rising'], ['teleport', { strike: false }], ['freeze', { color: 0xffffaa }]]),
  F('drex', 'DREX', 'ninja', 'Razor Wind', L(1.0, 'athletic', 0xc49a78, 0x3a0a0a, 0xb0b0b0, 0xff4444, ['mask', 'claws']),
    [['spin', { hits: 7, dmg: 22 }], ['slide'], ['diveKick'], ['bolt', { color: 0xff4444, speed: 14 }]]),
  F('oona', 'OONA', 'grappler', 'Reef Crusher', L(1.06, 'heavy', 0x7fb0a0, 0x1a4a5a, 0xe8c070, 0x55ffdd, ['tail', 'claws', 'glowEyes']),
    [['grab'], ['groundPound', { color: 0x55ffdd }], ['spin', { hits: 4, dmg: 34 }], ['counter']]),
  F('vask', 'VASK', 'striker', 'Iron Lotus', L(0.99, 'athletic', 0xe0b894, 0x5a0e2a, 0xf2c14e, 0xff88aa, ['longHair', 'armor']),
    [['rising'], ['dashStrike'], ['lowBolt', { color: 0xff88aa }], ['counter']]),
  F('thane', 'THANE', 'brute', 'Storm Hammer', L(1.15, 'heavy', 0xd8b090, 0x3a3a4a, 0xc0c8d0, 0x88aaff, ['beard', 'helmet', 'armor']),
    [['groundPound', { color: 0x88aaff, dmg: 100 }], ['bolt', { color: 0x88aaff, speed: 9, dmg: 110 }], ['grab'], ['dashStrike', { vx: 12 }]]),
  F('pix', 'PIX', 'ninja', 'Spark Sprite', L(0.9, 'slim', 0xf5d6c0, 0x2a6a2a, 0xffe14a, 0xffff55, ['wings', 'glowEyes']),
    [['bolt', { color: 0xffff55, speed: 15, dmg: 70 }], ['diveKick'], ['teleport'], ['spin', { hits: 5 }]]),
  F('morrow', 'MORROW', 'mystic', 'Grave Bell', L(1.05, 'slim', 0xb0b8a8, 0x1a1a22, 0x6a6a7a, 0x99ffcc, ['hood', 'chains', 'glowEyes']),
    [['freeze', { color: 0x99ffcc }], ['lowBolt', { color: 0x99ffcc }], ['teleport'], ['counter']]),
  F('raya', 'RAYA', 'striker', 'Desert Comet', L(0.97, 'athletic', 0xb07850, 0xc06a20, 0x2a1a10, 0xffaa44, ['longHair', 'sword']),
    [['slide', { vx: 18 }], ['rising'], ['bolt', { color: 0xffaa44 }], ['diveKick']]),
  F('ulfric', 'ULFRIC', 'grappler', 'Wolf Father', L(1.1, 'heavy', 0xd0a888, 0x4a3a2a, 0x8a8a8a, 0xffcc88, ['beard', 'cape', 'claws']),
    [['grab'], ['dashStrike', { vx: 15 }], ['counter'], ['spin', { hits: 4, dmg: 32 }]]),
  F('sable', 'SABLE', 'ninja', 'Smoke Thief', L(0.98, 'slim', 0xd2ad90, 0x2a2a2a, 0x4a6a4a, 0xaaaaaa, ['hood', 'mask']),
    [['teleport'], ['lowBolt', { color: 0x888888 }], ['slide'], ['grab', { dmg: 150 }]]),
  F('quell', 'QUELL', 'mystic', 'Void Monk', L(1.0, 'athletic', 0x9a7a6a, 0x3a1a5a, 0xe0c0ff, 0xaa66ff, ['bald', 'glowEyes', 'cape']),
    [['bolt', { color: 0xaa66ff }], ['counter'], ['teleport', { strike: false }], ['rising']]),
  F('brick', 'BRICK', 'brute', 'Steel Mill', L(1.16, 'heavy', 0x9a7050, 0x5a4a3a, 0xff8800, 0xff8800, ['helmet', 'robotic', 'shoulderPods']),
    [['missiles', { count: 6, dmg: 26 }], ['groundPound'], ['grab'], ['dashStrike', { vx: 11 }]]),
  F('esme', 'ESME', 'mystic', 'Rose Hex', L(0.96, 'slim', 0xf0c8b8, 0x5a0a1a, 0xff6a8a, 0xff5588, ['longHair', 'cape']),
    [['freeze', { color: 0xff5588 }], ['bolt', { color: 0xff5588 }], ['spin'], ['teleport']]),
  F('cairn', 'CAIRN', 'grappler', 'Stone Giant', L(1.22, 'heavy', 0x8a8a80, 0x5a5a50, 0x3a6a3a, 0x77ff77, ['bald', 'crystal', 'armor']),
    [['groundPound', { color: 0x77ff77 }], ['grab', { dmg: 210 }], ['counter'], ['axeToss', { color: 0x999988 }]]),
  F('fenn', 'FENN', 'striker', 'Fox Runner', L(0.94, 'slim', 0xe0b090, 0xd06020, 0xf0f0f0, 0xffaa55, ['tail', 'longHair']),
    [['slide'], ['dashStrike', { vx: 20 }], ['diveKick'], ['spin', { hits: 5 }]]),
  F('ashka', 'ASHKA', 'mystic', 'Cinder Witch', L(0.99, 'slim', 0xc8a080, 0x2a1a1a, 0xff5522, 0xff5522, ['hood', 'staff', 'glowEyes']),
    [['lowBolt', { color: 0xff5522 }], ['bolt', { color: 0xff3311 }], ['rising'], ['teleport', { strike: false }]]),
  F('garro', 'GARRO', 'striker', 'Bull Runner', L(1.07, 'athletic', 0x8a5a3a, 0x7a1a1a, 0xe0d0b0, 0xff3333, ['horns', 'beard']),
    [['dashStrike', { vx: 19, dmg: 120 }], ['rising'], ['groundPound'], ['grab']]),
  F('yuri', 'YURI', 'ninja', 'Silver Fang', L(0.97, 'athletic', 0xe8c8a8, 0xc0c0c8, 0x1a3a6a, 0x88ccff, ['longHair', 'sword', 'mask']),
    [['bolt', { color: 0xc0c0ff, speed: 14 }], ['teleport'], ['diveKick'], ['counter']]),
  F('mok', 'MOK', 'brute', 'Jungle King', L(1.13, 'heavy', 0x5a3a2a, 0x2a5a1a, 0xc0a040, 0xccff55, ['claws', 'tail', 'bald']),
    [['grab'], ['groundPound'], ['spin', { hits: 4, dmg: 36 }], ['dashStrike', { vx: 13 }]]),
  F('tessa', 'TESSA', 'striker', 'Arc Welder', L(0.98, 'athletic', 0xf0d0b0, 0x2a3a5a, 0xffcc22, 0x55ccff, ['helmet', 'robotic']),
    [['bolt', { color: 0x55ccff }], ['freeze', { color: 0x55ccff }], ['rising'], ['slide']]),
  F('vorn', 'VORN', 'grappler', 'Chain Lord', L(1.09, 'heavy', 0xb09080, 0x2a2a2a, 0x8a0000, 0xff2222, ['chains', 'helmet', 'armor']),
    [['grab', { dmg: 190 }], ['spin', { hits: 5, dmg: 28 }], ['counter'], ['lowBolt', { color: 0xff2222 }]]),
  F('wren', 'WREN', 'ninja', 'Leaf Shadow', L(0.93, 'slim', 0xe0c0a0, 0x3a5a2a, 0xa0c060, 0x99ff66, ['hood', 'wings']),
    [['diveKick', { vx: 15 }], ['teleport'], ['lowBolt', { color: 0x99ff66 }], ['slide']]),
  F('solace', 'SOLACE', 'mystic', 'Dawn Keeper', L(1.03, 'athletic', 0xd8b090, 0xf0f0f0, 0xe0b040, 0xffffcc, ['cape', 'staff', 'longHair']),
    [['bolt', { color: 0xffffcc }], ['counter'], ['rising'], ['freeze', { color: 0xffffee }]]),
  F('omen', 'OMEN', 'brute', 'Last Eclipse', L(1.19, 'heavy', 0x3a3a44, 0x0a0a10, 0x5a1a7a, 0xcc44ff, ['horns', 'wings', 'glowEyes', 'armor']),
    [['bolt', { color: 0xcc44ff, dmg: 120, speed: 8 }], ['teleport'], ['groundPound', { color: 0xcc44ff }], ['grab', { dmg: 200 }]]),
];

export function buildFighterData(entry) {
  const a = ARCHETYPES[entry.arch];
  if (!a) throw new Error('unknown archetype ' + entry.arch);
  const d = { ...entry, stats: a, specials: entry.specials.map(([n, p]) => compileSpecial(n, p)) };
  d.supers = makeSupers(d);
  d.airDash = entry.arch === 'ninja' || entry.arch === 'mystic';
  return d;
}
