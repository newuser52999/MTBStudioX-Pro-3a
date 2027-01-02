// 40 original stages. Each is wide (2600 units, ~3 screens) with 30-50 parallax layers (max 64)
// and timed environment events. Add a stage by appending an entry.
export const STAGE_WIDTH = 2600;
export const MAX_LAYERS = 64;

// Theme recipes: layer kinds from far to near. The stage view turns each kind into one or more layers.
export const THEMES = {
  temple:   { layers: ['sky', 'sun', 'clouds', 'mountains', 'mountains', 'pagodas', 'trees', 'pillars', 'torches', 'banners', 'floorStone', 'foreProps'], floor: 0x6a5a48 },
  forest:   { layers: ['sky', 'moon', 'clouds', 'hills', 'trees', 'trees', 'trees', 'ruins', 'fireflies', 'foreTrees', 'floorGrass'], floor: 0x3a4a2a },
  city:     { layers: ['sky', 'moon', 'clouds', 'skyline', 'skyline', 'towers', 'neon', 'street', 'crowd', 'floorStreet', 'foreProps'], floor: 0x3a3a44 },
  volcano:  { layers: ['sky', 'sun', 'smoke', 'mountains', 'lavaFalls', 'rocks', 'rocks', 'embers', 'floorRock', 'lavaPool'], floor: 0x3a2a22 },
  ice:      { layers: ['sky', 'aurora', 'moon', 'mountains', 'glaciers', 'icePillars', 'snowDrift', 'floorIce', 'foreIce'], floor: 0xb8d0e0 },
  harbor:   { layers: ['sky', 'sun', 'clouds', 'sea', 'ships', 'docks', 'cranes', 'crates', 'floorWood', 'water'], floor: 0x5a4030 },
  desert:   { layers: ['sky', 'sun', 'dunes', 'dunes', 'monuments', 'ruins', 'pillars', 'floorSand', 'foreProps'], floor: 0xc0965a },
  factory:  { layers: ['sky', 'smoke', 'chimneys', 'pipes', 'machines', 'catwalks', 'sparks', 'floorMetal', 'foreProps'], floor: 0x4a4a4e },
  arena:    { layers: ['sky', 'clouds', 'colosseum', 'crowd', 'crowd', 'banners', 'torches', 'floorSand', 'foreProps'], floor: 0x8a7050 },
  void:     { layers: ['sky', 'stars', 'nebula', 'floaters', 'crystals', 'ruins', 'floorVoid', 'foreCrystals'], floor: 0x2a1a3a },
};

// name, theme, time (0 night .. 1 noon), weather, events ([second, type])
const S = (id, name, theme, time, weather, events) => ({ id, name, theme, time, weather, events });

export const STAGES = [
  S('jade_steps', 'Jade Steps', 'temple', 0.8, 'leaves', [[30, 'wind'], [60, 'dusk']]),
  S('bell_tower', 'Bell Tower at Dusk', 'temple', 0.35, 'none', [[20, 'bells'], [50, 'night']]),
  S('storm_shrine', 'Storm Shrine', 'temple', 0.5, 'rain', [[15, 'lightning'], [45, 'lightning'], [70, 'downpour']]),
  S('lantern_court', 'Lantern Court', 'temple', 0.1, 'none', [[25, 'lanternsRise'], [60, 'fireworks']]),
  S('old_wood', 'The Old Wood', 'forest', 0.15, 'fireflies', [[30, 'fog'], [65, 'moonbreak']]),
  S('root_hollow', 'Root Hollow', 'forest', 0.55, 'leaves', [[40, 'treefall'], [70, 'wind']]),
  S('rain_grove', 'Rain Grove', 'forest', 0.45, 'rain', [[20, 'lightning'], [50, 'flood']]),
  S('ember_glade', 'Ember Glade', 'forest', 0.3, 'embers', [[35, 'wildfire'], [75, 'smokeOut']]),
  S('neon_alley', 'Neon Alley', 'city', 0.05, 'rain', [[30, 'neonFlicker'], [60, 'blackout']]),
  S('rooftop_nine', 'Rooftop Nine', 'city', 0.2, 'wind', [[25, 'helicopter'], [55, 'searchlights']]),
  S('subway_end', 'End of the Line', 'city', 0.0, 'none', [[20, 'trainPass'], [50, 'trainPass'], [80, 'trainPass']]),
  S('market_riot', 'Market Square', 'city', 0.7, 'none', [[30, 'crowdSurge'], [60, 'dusk']]),
  S('caldera', 'The Caldera', 'volcano', 0.4, 'embers', [[30, 'eruption'], [70, 'lavaRise']]),
  S('obsidian_bridge', 'Obsidian Bridge', 'volcano', 0.25, 'ash', [[40, 'quake'], [75, 'eruption']]),
  S('forge_of_ash', 'Forge of Ash', 'volcano', 0.2, 'embers', [[25, 'lavaRise'], [55, 'quake']]),
  S('sulfur_flats', 'Sulfur Flats', 'volcano', 0.6, 'ash', [[35, 'geysers'], [65, 'eruption']]),
  S('frost_gate', 'Frost Gate', 'ice', 0.65, 'snow', [[30, 'blizzard'], [70, 'clear']]),
  S('aurora_lake', 'Aurora Lake', 'ice', 0.05, 'snow', [[25, 'auroraSurge'], [60, 'iceCrack']]),
  S('glacier_heart', 'Glacier Heart', 'ice', 0.5, 'none', [[40, 'avalanche'], [75, 'blizzard']]),
  S('white_pass', 'White Pass', 'ice', 0.3, 'blizzard', [[30, 'clear'], [60, 'blizzard']]),
  S('iron_harbor', 'Iron Harbor', 'harbor', 0.75, 'gulls', [[30, 'shipHorn'], [60, 'tideRise']]),
  S('smuggler_cove', 'Smuggler Cove', 'harbor', 0.1, 'fog', [[25, 'lighthouse'], [55, 'storm']]),
  S('storm_pier', 'Storm Pier', 'harbor', 0.4, 'rain', [[20, 'lightning'], [45, 'waves'], [70, 'lightning']]),
  S('sunset_docks', 'Sunset Docks', 'harbor', 0.38, 'none', [[40, 'dusk'], [70, 'lanternsRise']]),
  S('glass_dunes', 'Glass Dunes', 'desert', 0.9, 'sand', [[30, 'sandstorm'], [70, 'clear']]),
  S('sun_tomb', 'Sun Tomb', 'desert', 0.7, 'none', [[35, 'eclipse'], [65, 'sunReturn']]),
  S('mirage_road', 'Mirage Road', 'desert', 0.85, 'heat', [[25, 'mirage'], [60, 'sandstorm']]),
  S('star_oasis', 'Star Oasis', 'desert', 0.0, 'none', [[30, 'meteors'], [60, 'dawn']]),
  S('smelter', 'The Smelter', 'factory', 0.2, 'sparks', [[25, 'pour'], [55, 'steam']]),
  S('assembly_7', 'Assembly Line 7', 'factory', 0.5, 'none', [[20, 'conveyor'], [50, 'alarm']]),
  S('reactor_core', 'Reactor Core', 'factory', 0.1, 'sparks', [[30, 'meltdownGlow'], [70, 'blackout']]),
  S('scrap_yard', 'Scrap Yard', 'factory', 0.6, 'dust', [[40, 'craneDrop'], [70, 'wind']]),
  S('grand_arena', 'The Grand Arena', 'arena', 0.8, 'confetti', [[30, 'crowdSurge'], [60, 'fireworks']]),
  S('red_moon_pit', 'Red Moon Pit', 'arena', 0.05, 'none', [[30, 'redMoon'], [65, 'crowdSurge']]),
  S('emperors_ring', "Emperor's Ring", 'arena', 0.5, 'petals', [[35, 'fanfare'], [70, 'dusk']]),
  S('sand_circle', 'Sand Circle', 'arena', 0.9, 'dust', [[40, 'sandstorm'], [75, 'crowdSurge']]),
  S('void_rift', 'The Rift', 'void', 0.0, 'motes', [[30, 'riftPulse'], [60, 'gravityShift']]),
  S('crystal_spire', 'Crystal Spire', 'void', 0.1, 'motes', [[25, 'crystalGrow'], [60, 'riftPulse']]),
  S('last_light', 'Last Light', 'void', 0.2, 'stars', [[40, 'eclipse'], [75, 'supernova']]),
  S('floating_ruin', 'Floating Ruin', 'void', 0.05, 'motes', [[30, 'gravityShift'], [65, 'meteors']]),
];

// Events that change gameplay (not just visuals): applied by the match simulation.
export const GAMEPLAY_EVENTS = {
  wind: { push: 0.6, seconds: 8 },        // fighters drift slightly
  quake: { stun: 12 },                     // brief stagger for grounded fighters
  gravityShift: { gravity: 0.75, seconds: 10 }, // floatier jumps
  lavaRise: { cornerDamage: 1, seconds: 10 },   // standing in a corner burns
  flood: { slow: 0.85, seconds: 12 },      // slower walking
  tideRise: { slow: 0.9, seconds: 12 },
  blizzard: { slow: 0.9, seconds: 10 },
};
