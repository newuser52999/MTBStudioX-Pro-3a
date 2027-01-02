// Stage view: sky, 30-50 painted parallax layers (max 64), a lit floor, weather particles,
// and visual stage events (lightning, dusk, eruption, flood...). Procedural, seeded per stage.
import * as THREE from 'three';
import { THEMES, MAX_LAYERS } from '../core/stages.js';

const hex = (c) => '#' + (c >>> 0).toString(16).padStart(6, '0');
const lerpC = (a, b, t) => new THREE.Color(a).lerp(new THREE.Color(b), t);
class R { constructor(s) { this.s = s >>> 0 || 7; } n() { let x = this.s; x ^= x << 13; x ^= x >>> 17; x ^= x << 5; this.s = x >>> 0; return this.s / 4294967296; } r(a, b) { return a + (b - a) * this.n(); } }
const seedOf = (id) => { let h = 2166136261; for (const c of id) h = Math.imul(h ^ c.charCodeAt(0), 16777619); return h >>> 0; };

// Palette by theme and time of day.
function palette(theme, time) {
  const base = {
    temple: [0x1a2a4a, 0x7fb0d8, 0xffd9a0], forest: [0x0c1a1a, 0x4a7a6a, 0xcfe8b0], city: [0x0a0a1a, 0x3a3a6a, 0xff7ad0],
    volcano: [0x1a0606, 0x8a2a10, 0xffa040], ice: [0x0a1a30, 0x8ac0e8, 0xe8f6ff], harbor: [0x10203a, 0x6a9ac8, 0xffd080],
    desert: [0x2a1a10, 0xe0a060, 0xfff0c0], factory: [0x101014, 0x5a5048, 0xffb060], arena: [0x1a1020, 0xc07a50, 0xffe0a0], void: [0x05020a, 0x2a1050, 0xc080ff],
  }[theme];
  const night = [0x03050c, 0x101830, 0x8090c0];
  const dusk = [0x2a1030, 0xd0603a, 0xffa060];
  let top, bottom, sun;
  if (time < 0.25) { const k = time / 0.25; top = lerpC(night[0], dusk[0], k); bottom = lerpC(night[1], dusk[1], k); sun = lerpC(night[2], dusk[2], k); }
  else if (time < 0.45) { const k = (time - 0.25) / 0.2; top = lerpC(dusk[0], base[0], k); bottom = lerpC(dusk[1], base[1], k); sun = lerpC(dusk[2], base[2], k); }
  else { top = new THREE.Color(base[0]); bottom = new THREE.Color(base[1]); sun = new THREE.Color(base[2]); }
  if (theme === 'void' || theme === 'volcano' || theme === 'city') { top.lerp(new THREE.Color(base[0]), 0.6); bottom.lerp(new THREE.Color(base[1]), 0.6); }
  return { top, bottom, sun, night: time < 0.2 };
}

// ---- painters: draw one silhouette strip on a 1024x256 canvas ----
function paint(kind, g, rnd, col, accent, night) {
  const W = 1024, H = 256;
  g.fillStyle = col; g.strokeStyle = col;
  const ridge = (amp, rough, base) => { g.beginPath(); g.moveTo(0, H); let y = base; for (let x = 0; x <= W; x += 8) { y += (rnd.n() - 0.5) * rough; y = Math.max(base - amp, Math.min(base + amp * 0.3, y)); g.lineTo(x, y); } g.lineTo(W, H); g.fill(); };
  const lights = (x, y, w, h, c, p = 0.35) => { g.fillStyle = c; for (let yy = y + 6; yy < y + h - 4; yy += 10) for (let xx = x + 4; xx < x + w - 4; xx += 9) if (rnd.n() < p) g.fillRect(xx, yy, 4, 5); g.fillStyle = col; };
  switch (kind) {
    case 'mountains': { g.beginPath(); g.moveTo(0, H); for (let x = 0; x <= W; x += 64) g.lineTo(x + rnd.r(-20, 20), rnd.r(30, 150)); g.lineTo(W, H); g.fill(); break; }
    case 'hills': case 'dunes': case 'snowDrift': ridge(60, 10, kind === 'dunes' ? 150 : 170); break;
    case 'trees': case 'foreTrees': for (let i = 0; i < 26; i++) { const x = rnd.r(0, W), h = rnd.r(90, 230), w = h * rnd.r(0.25, 0.45); g.fillRect(x - 4, H - h * 0.4, 8, h * 0.4); g.beginPath(); if (rnd.n() < 0.5) { g.moveTo(x - w, H - h * 0.3); g.lineTo(x, H - h); g.lineTo(x + w, H - h * 0.3); } else g.ellipse(x, H - h * 0.65, w, h * 0.38, 0, 0, 7); g.fill(); } break;
    case 'pagodas': for (let i = 0; i < 4; i++) { const x = rnd.r(60, W - 60), tiers = 3 + (rnd.n() * 3 | 0); let y = H; for (let t = 0; t < tiers; t++) { const w = 90 - t * 14; g.fillRect(x - w * 0.35, y - 30, w * 0.7, 30); g.beginPath(); g.moveTo(x - w, y - 30); g.lineTo(x + w, y - 30); g.lineTo(x + w * 0.5, y - 46); g.lineTo(x - w * 0.5, y - 46); g.fill(); y -= 46; } } break;
    case 'pillars': case 'icePillars': for (let x = 40; x < W; x += rnd.r(110, 170)) { const h = rnd.r(150, 250); g.fillRect(x, H - h, 34, h); g.fillRect(x - 8, H - h, 50, 12); } break;
    case 'ruins': for (let i = 0; i < 10; i++) { const x = rnd.r(0, W), h = rnd.r(40, 180); g.fillRect(x, H - h, rnd.r(20, 50), h); } g.fillRect(0, H - 20, W, 20); break;
    case 'skyline': case 'towers': for (let x = 0; x < W;) { const w = rnd.r(40, kind === 'towers' ? 70 : 110), h = rnd.r(80, kind === 'towers' ? 250 : 190); g.fillRect(x, H - h, w, h); lights(x, H - h, w, h, night ? '#ffd27a' : '#8fb0c8', night ? 0.4 : 0.15); x += w + rnd.r(2, 14); } break;
    case 'neon': for (let i = 0; i < 9; i++) { g.fillStyle = hex([0xff3af0, 0x3af0ff, 0xffe03a, 0x7aff3a][i % 4]); g.fillRect(rnd.r(0, W), rnd.r(60, 200), rnd.r(30, 90), rnd.r(10, 24)); } break;
    case 'street': g.fillRect(0, H - 60, W, 60); for (let x = 20; x < W; x += 140) { g.fillRect(x, H - 200, 6, 140); g.fillStyle = '#ffe9a0'; g.fillRect(x - 10, H - 204, 26, 6); g.fillStyle = col; } break;
    case 'crowd': for (let x = 0; x < W; x += 13) { const h = rnd.r(50, 90); g.beginPath(); g.arc(x, H - h, 8, 0, 7); g.fill(); g.fillRect(x - 7, H - h + 6, 14, h); } break;
    case 'colosseum': for (let t = 0; t < 3; t++) for (let x = 0; x < W; x += 60) { g.fillRect(x, H - 80 * (t + 1), 60, 14); g.fillRect(x, H - 80 * (t + 1), 10, 80); } break;
    case 'banners': for (let x = 30; x < W; x += rnd.r(90, 160)) { g.fillRect(x, 20, 4, 200); g.fillStyle = accent; g.fillRect(x + 4, 30, 36, rnd.r(80, 130)); g.fillStyle = col; } break;
    case 'torches': for (let x = 50; x < W; x += 180) { g.fillRect(x, H - 160, 10, 160); g.fillStyle = '#ffb040'; g.beginPath(); g.ellipse(x + 5, H - 168, 6, 11, 0, 0, 7); g.fill(); g.fillStyle = col; } break;
    case 'rocks': case 'foreProps': case 'crates': for (let i = 0; i < 12; i++) { const x = rnd.r(0, W), w = rnd.r(30, 90), h = rnd.r(20, 80); g.beginPath(); g.moveTo(x, H); g.lineTo(x + w * 0.2, H - h); g.lineTo(x + w * 0.8, H - h * rnd.r(0.7, 1)); g.lineTo(x + w, H); g.fill(); } break;
    case 'lavaFalls': for (let i = 0; i < 4; i++) { const x = rnd.r(0, W); const gr = g.createLinearGradient(0, 0, 0, H); gr.addColorStop(0, '#ff8a20'); gr.addColorStop(1, '#ff2a00'); g.fillStyle = gr; g.fillRect(x, 0, rnd.r(5, 14), H); } break;
    case 'glaciers': case 'crystals': case 'foreCrystals': case 'foreIce': for (let i = 0; i < 14; i++) { const x = rnd.r(0, W), h = rnd.r(40, 200), w = rnd.r(14, 50); g.globalAlpha = 0.85; g.beginPath(); g.moveTo(x - w, H); g.lineTo(x, H - h); g.lineTo(x + w, H); g.fill(); g.globalAlpha = 1; } break;
    case 'sea': { const gr = g.createLinearGradient(0, 120, 0, H); gr.addColorStop(0, col); gr.addColorStop(1, '#0a1a2a'); g.fillStyle = gr; g.fillRect(0, 120, W, H); g.fillStyle = '#ffffff55'; for (let i = 0; i < 80; i++) g.fillRect(rnd.r(0, W), rnd.r(124, H), rnd.r(8, 30), 2); break; }
    case 'ships': for (let i = 0; i < 3; i++) { const x = rnd.r(80, W - 80); g.fillRect(x - 60, H - 40, 120, 26); g.fillRect(x - 4, H - 150, 6, 110); g.beginPath(); g.moveTo(x + 2, H - 150); g.lineTo(x + 60, H - 60); g.lineTo(x + 2, H - 60); g.fill(); } break;
    case 'docks': g.fillRect(0, H - 50, W, 14); for (let x = 0; x < W; x += 40) g.fillRect(x, H - 50, 8, 50); break;
    case 'cranes': case 'chimneys': for (let i = 0; i < 4; i++) { const x = rnd.r(0, W), h = rnd.r(140, 240); g.fillRect(x, H - h, 16, h); if (kind === 'cranes') g.fillRect(x - 60, H - h, 160, 10); } break;
    case 'pipes': case 'catwalks': for (let y = 60; y < H - 20; y += rnd.r(30, 60)) g.fillRect(0, y, W, rnd.r(6, 16)); for (let x = 0; x < W; x += 120) g.fillRect(x, 40, 10, H); break;
    case 'machines': for (let x = 0; x < W; x += rnd.r(80, 140)) { const h = rnd.r(60, 150); g.fillRect(x, H - h, rnd.r(50, 100), h); lights(x, H - h, 60, h, '#ff9a30', 0.08); } break;
    case 'monuments': for (let i = 0; i < 3; i++) { const x = rnd.r(80, W - 80), w = rnd.r(80, 160); g.beginPath(); if (rnd.n() < 0.6) { g.moveTo(x - w, H); g.lineTo(x, H - w * 0.9); g.lineTo(x + w, H); } else { g.rect(x - 12, H - 200, 24, 200); } g.fill(); } break;
    case 'floaters': for (let i = 0; i < 10; i++) { const x = rnd.r(0, W), y = rnd.r(20, 200), w = rnd.r(20, 80); g.beginPath(); g.moveTo(x - w, y); g.lineTo(x + w, y); g.lineTo(x, y + w * 0.9); g.fill(); } break;
    default: break;
  }
}

const KIND_DEPTHS = {
  mountains: [-220, -150], hills: [-90, -60], dunes: [-120, -70, -40], trees: [-45, -30, -20], foreTrees: [5.5], pagodas: [-70, -40],
  pillars: [-14, -9], icePillars: [-16, -10], ruins: [-35, -18], skyline: [-160, -110], towers: [-70, -45], neon: [-44, -25], street: [-12],
  crowd: [-10, -7], colosseum: [-30], banners: [-8], torches: [-6], rocks: [-40, -22, -12], foreProps: [4.5], crates: [-7], lavaFalls: [-80, -50],
  glaciers: [-120, -60], crystals: [-50, -25, -14], foreCrystals: [5], foreIce: [5], sea: [-100], ships: [-70], docks: [-15], cranes: [-45],
  chimneys: [-90, -50], pipes: [-20, -12], machines: [-25, -14], catwalks: [-9], monuments: [-90, -55], floaters: [-80, -40, -20], snowDrift: [-30],
};
// Apparent height (metres, as seen at the fighters' depth) of each layer kind.
const BASE_H = { mountains: 7, hills: 3.2, dunes: 3.2, trees: 4.2, foreTrees: 2.4, pagodas: 4.2, pillars: 3.6, icePillars: 3.4, ruins: 2.4, skyline: 6, towers: 6.5,
  neon: 3.5, street: 2.6, crowd: 1.35, colosseum: 3.6, banners: 3.2, torches: 2.4, rocks: 1.8, foreProps: 0.9, crates: 1.3, lavaFalls: 3.2, glaciers: 5, crystals: 2.8,
  foreCrystals: 0.9, foreIce: 0.9, sea: 2.5, ships: 2.6, docks: 1.1, cranes: 4.5, chimneys: 5, pipes: 3, machines: 2.4, catwalks: 3.2, monuments: 5, floaters: 2.6, snowDrift: 1.3 };
// Sky-side kinds handled by the sky / particles rather than strips.
const SKY_KINDS = new Set(['sky', 'sun', 'moon', 'clouds', 'stars', 'nebula', 'aurora', 'smoke', 'embers', 'sparks', 'fireflies', 'water', 'lavaPool',
  'floorStone', 'floorGrass', 'floorStreet', 'floorRock', 'floorIce', 'floorWood', 'floorSand', 'floorMetal', 'floorVoid']);

function spriteTexture() {
  const c = document.createElement('canvas'); c.width = c.height = 64;
  const g = c.getContext('2d'), gr = g.createRadialGradient(32, 32, 0, 32, 32, 32);
  gr.addColorStop(0, 'rgba(255,255,255,1)'); gr.addColorStop(0.3, 'rgba(255,255,255,0.6)'); gr.addColorStop(1, 'rgba(255,255,255,0)');
  g.fillStyle = gr; g.fillRect(0, 0, 64, 64);
  return new THREE.CanvasTexture(c);
}
export const SPRITE = typeof document !== 'undefined' ? spriteTexture() : null;

const WEATHER = {
  rain: { n: 1400, color: 0x9ab0d0, size: 0.06, vy: -0.45, vx: -0.05, stretch: true }, downpour: { n: 2400, color: 0x9ab0d0, size: 0.07, vy: -0.6, vx: -0.08 },
  snow: { n: 900, color: 0xffffff, size: 0.09, vy: -0.04, vx: 0.01, wobble: 1 }, blizzard: { n: 2200, color: 0xffffff, size: 0.1, vy: -0.08, vx: -0.25, wobble: 1 },
  leaves: { n: 160, color: 0xd08a30, size: 0.16, vy: -0.02, vx: 0.04, wobble: 2 }, petals: { n: 240, color: 0xffa0c0, size: 0.12, vy: -0.02, vx: 0.03, wobble: 2 },
  embers: { n: 500, color: 0xff7a20, size: 0.08, vy: 0.03, vx: 0.01, wobble: 1, glow: true }, ash: { n: 700, color: 0x8a8a8a, size: 0.07, vy: -0.015, vx: 0.01, wobble: 1 },
  sparks: { n: 300, color: 0xffc060, size: 0.06, vy: -0.05, vx: 0.02, glow: true }, fireflies: { n: 140, color: 0xcfff70, size: 0.12, vy: 0.0, vx: 0.0, wobble: 3, glow: true },
  sand: { n: 900, color: 0xd8b070, size: 0.06, vy: 0.0, vx: 0.2, wobble: 1 }, dust: { n: 400, color: 0xb09a80, size: 0.06, vy: 0, vx: 0.05, wobble: 1 },
  confetti: { n: 400, color: 0xffffff, size: 0.1, vy: -0.03, vx: 0.0, wobble: 2, rainbow: true }, motes: { n: 500, color: 0xc0a0ff, size: 0.08, vy: 0.01, vx: 0.0, wobble: 2, glow: true },
  stars: { n: 0 }, gulls: { n: 0 }, fog: { n: 0 }, heat: { n: 0 }, wind: { n: 200, color: 0xffffff, size: 0.04, vy: 0, vx: 0.3 }, none: { n: 0 },
};

export class StageView {
  setShadowSize(n) {
    if (!this.sun || this.sun.shadow.mapSize.x === n) return;
    this.sun.shadow.mapSize.set(n, n); this.sun.shadow.map?.dispose(); this.sun.shadow.map = null;
  }
  constructor(scene, stage, opts = {}) {
    this.scene = scene; this.stage = stage; this.group = new THREE.Group(); scene.add(this.group);
    const theme = THEMES[stage.theme], rnd = new R(seedOf(stage.id));
    this.pal = palette(stage.theme, opts.dark ? 0.02 : stage.time);
    this.baseTime = stage.time; this.time = stage.time; this.targetTime = stage.time;
    this.flash = 0; this.flashColor = new THREE.Color(1, 1, 1); this.shake = 0; this.waterY = -0.4; this.waterTarget = -0.4;
    // sky dome
    const skyMat = new THREE.ShaderMaterial({ side: THREE.BackSide, depthWrite: false, uniforms: { top: { value: this.pal.top }, bottom: { value: this.pal.bottom }, flash: { value: 0 }, fc: { value: this.flashColor } },
      vertexShader: 'varying vec3 vp; void main(){ vp = normalize(position); gl_Position = projectionMatrix * modelViewMatrix * vec4(position,1.); }',
      fragmentShader: 'uniform vec3 top; uniform vec3 bottom; uniform float flash; uniform vec3 fc; varying vec3 vp; void main(){ float h = clamp(vp.y*1.6+0.25,0.,1.); vec3 c = mix(bottom, top, h); gl_FragColor = vec4(c + fc*flash, 1.); }' });
    this.sky = new THREE.Mesh(new THREE.SphereGeometry(900, 32, 16), skyMat); this.group.add(this.sky);
    // sun / moon
    const orb = new THREE.Mesh(new THREE.SphereGeometry(14, 24, 16), new THREE.MeshBasicMaterial({ color: this.pal.night ? 0xe0e8ff : this.pal.sun, fog: false }));
    orb.position.set(rnd.r(-260, 260), 150 + this.baseTime * 90, -650); this.group.add(orb); this.orb = orb;
    if (['void', 'ice'].includes(stage.theme) || this.pal.night) this.addStars(rnd);
    if (stage.theme === 'ice' || stage.events.some(([, e]) => e === 'auroraSurge')) this.addAurora();
    // clouds as soft sprites
    for (let i = 0; i < 14; i++) { const s = new THREE.Sprite(new THREE.SpriteMaterial({ map: SPRITE, color: this.pal.night ? 0x303848 : 0xffffff, opacity: 0.25, transparent: true, depthWrite: false, fog: false })); s.position.set(rnd.r(-400, 400), rnd.r(40, 160), rnd.r(-500, -300)); s.scale.set(rnd.r(120, 260), rnd.r(30, 60), 1); this.group.add(s); }
    // painted layers
    this.layers = [];
    const kinds = theme.layers.filter((k) => !SKY_KINDS.has(k));
    const slots = [];
    for (const k of kinds) for (const d of KIND_DEPTHS[k] || [-30]) slots.push([k, d]);
    // add depth variety until 30+ layers (each a distinct painted strip), capped at 64
    let extra = 0;
    while (slots.length < 34 && kinds.length) { const k = kinds[extra % kinds.length]; const ds = KIND_DEPTHS[k] || [-30]; slots.push([k, ds[extra % ds.length] * (1.12 + (extra % 3) * 0.1)]); extra++; }
    slots.sort((a, b) => a[1] - b[1]);
    const accent = hex(theme === THEMES.city ? 0xff3af0 : 0xa02020);
    for (const [k, depth] of slots.slice(0, MAX_LAYERS)) this.addLayer(k, depth, rnd, accent);
    this.layerCount = this.layers.length;
    // floor
    this.addFloor(theme, rnd);
    if (theme.layers.includes('water') || theme.layers.includes('lavaPool') || stage.events.some(([, e]) => ['flood', 'tideRise', 'lavaRise'].includes(e))) this.addLiquid(stage.theme === 'volcano');
    // lights
    const hemi = new THREE.HemisphereLight(this.pal.bottom.clone().lerp(new THREE.Color(0xffffff), 0.3), new THREE.Color(theme.floor), 0.9); this.group.add(hemi); this.hemi = hemi;
    const sun = new THREE.DirectionalLight(this.pal.night ? 0x9ab0ff : this.pal.sun, this.pal.night ? 1.4 : 2.6);
    sun.position.set(-4, 10, 8); sun.castShadow = true; sun.shadow.mapSize.set(opts.shadow || 2048, opts.shadow || 2048); this.sun = sun;
    Object.assign(sun.shadow.camera, { left: -8, right: 8, top: 6, bottom: -2, near: 1, far: 40 }); sun.shadow.bias = -0.0005;
    this.group.add(sun); this.group.add(sun.target); this.sun = sun;
    // fill from the camera side so fighters always read clearly, day or night
    const fill = new THREE.DirectionalLight(0xffffff, 1.3); fill.position.set(0, 3, 12); this.group.add(fill);
    const rim = new THREE.DirectionalLight(this.pal.sun, 1.6); rim.position.set(3, 4, -8); this.group.add(rim); this.rim = rim;
    this.baseSun = sun.intensity; this.baseHemi = hemi.intensity;
    scene.fog = new THREE.Fog(this.pal.bottom, 30, 320); this.baseFogFar = 320;
    // weather
    this.weather = null; this.setWeather(opts.dark && stage.weather === 'none' ? 'none' : stage.weather);
    this.events = []; this.movers = [];
  }

  addLayer(kind, depth, rnd, accent) {
    const c = document.createElement('canvas'); c.width = 1024; c.height = 256;
    const g = c.getContext('2d');
    // atmospheric perspective: far layers fade towards the horizon colour
    const far = Math.min(1, Math.max(0, -depth / 240));
    const near = depth > 0;
    const base = near ? new THREE.Color(0x05060a) : new THREE.Color(0x141820).lerp(this.pal.bottom, 0.15 + far * 0.75);
    // accents (banners, flames) are blended into the layer colour so they sit in the scene
    const acc = '#' + new THREE.Color(accent).lerp(base, 0.7 + far * 0.25).getHexString();
    paint(kind, g, rnd, '#' + base.getHexString(), acc, this.pal.night || this.stage.theme === 'city');
    const tex = new THREE.CanvasTexture(c); tex.colorSpace = THREE.SRGBColorSpace; tex.anisotropy = 4;
    const dist = 9 - depth; // camera ~9 m in front of the fighters
    const h = (BASE_H[kind] ?? 3) * dist / 9;         // keeps a believable size at any depth
    const w = (38 + 14) * dist / 9 + 10;              // covers the whole camera pan range
    tex.wrapS = THREE.RepeatWrapping; tex.repeat.x = Math.max(1, w / (h * 4));
    const emissive = ['neon', 'lavaFalls', 'torches', 'crystals', 'foreCrystals'].includes(kind);
    const m = new THREE.Mesh(new THREE.PlaneGeometry(w, h), new THREE.MeshBasicMaterial({ map: tex, transparent: true, depthWrite: false, fog: !near, toneMapped: !emissive, opacity: near ? 0.92 : 1 }));
    m.position.set(0, h / 2 - (near ? 0.35 : 0.02) + (kind === 'floaters' ? 2.5 * dist / 9 : 0), depth);
    m.renderOrder = -1000 - depth * -1;
    this.group.add(m); this.layers.push({ mesh: m, kind, depth, emissive, base: m.position.clone() });
  }
  addFloor(theme, rnd) {
    const c = document.createElement('canvas'); c.width = c.height = 512;
    const g = c.getContext('2d');
    const fc = new THREE.Color(theme.floor);
    g.fillStyle = '#' + fc.getHexString(); g.fillRect(0, 0, 512, 512);
    for (let i = 0; i < 2500; i++) { const v = rnd.r(-0.12, 0.12); g.fillStyle = '#' + fc.clone().offsetHSL(0, 0, v).getHexString(); g.fillRect(rnd.r(0, 512), rnd.r(0, 512), rnd.r(2, 10), rnd.r(2, 10)); }
    if (['temple', 'arena', 'factory'].includes(this.stage.theme)) { g.strokeStyle = 'rgba(0,0,0,0.35)'; g.lineWidth = 3; for (let x = 0; x <= 512; x += 64) { g.beginPath(); g.moveTo(x, 0); g.lineTo(x, 512); g.stroke(); g.beginPath(); g.moveTo(0, x); g.lineTo(512, x); g.stroke(); } }
    const tex = new THREE.CanvasTexture(c); tex.wrapS = tex.wrapT = THREE.RepeatWrapping; tex.repeat.set(66, 43); tex.colorSpace = THREE.SRGBColorSpace;
    const floor = new THREE.Mesh(new THREE.PlaneGeometry(400, 260), new THREE.MeshStandardMaterial({ map: tex, roughness: this.stage.theme === 'ice' ? 0.15 : 0.8, metalness: this.stage.theme === 'ice' || this.stage.theme === 'factory' ? 0.3 : 0 }));
    floor.rotation.x = -Math.PI / 2; floor.position.z = -110; floor.receiveShadow = true; this.group.add(floor);
  }
  addLiquid(lava) {
    const m = new THREE.Mesh(new THREE.PlaneGeometry(120, 30), new THREE.MeshStandardMaterial({ color: lava ? 0xff4a10 : 0x2a5a7a, emissive: lava ? 0xff3a00 : 0x001020, emissiveIntensity: lava ? 1.5 : 0.3, transparent: true, opacity: lava ? 0.95 : 0.6, roughness: 0.1, metalness: 0.3 }));
    m.rotation.x = -Math.PI / 2; m.position.set(0, this.waterY, -6); this.group.add(m); this.liquid = m; this.lava = lava;
  }
  addStars(rnd) {
    const n = 1500, p = new Float32Array(n * 3);
    for (let i = 0; i < n; i++) { p[i * 3] = rnd.r(-800, 800); p[i * 3 + 1] = rnd.r(20, 500); p[i * 3 + 2] = rnd.r(-700, -500); }
    const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(p, 3));
    this.group.add(new THREE.Points(g, new THREE.PointsMaterial({ size: 1.6, color: 0xffffff, fog: false, transparent: true, opacity: 0.85 })));
  }
  addAurora() {
    const m = new THREE.Mesh(new THREE.PlaneGeometry(900, 160, 64, 1), new THREE.ShaderMaterial({ transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, uniforms: { t: { value: 0 }, k: { value: 0.5 } },
      vertexShader: 'varying vec2 vu; uniform float t; void main(){ vu=uv; vec3 p=position; p.y+=sin(p.x*0.02+t)*18.; gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.); }',
      fragmentShader: 'varying vec2 vu; uniform float t; uniform float k; void main(){ float a=smoothstep(0.,0.5,vu.y)*smoothstep(1.,0.5,vu.y); vec3 c=mix(vec3(0.1,1.,0.5),vec3(0.5,0.2,1.),vu.x+0.2*sin(t+vu.x*8.)); gl_FragColor=vec4(c*a*k,a*k); }' }));
    m.position.set(0, 170, -550); this.group.add(m); this.aurora = m;
  }
  setWeather(type) {
    if (this.weather) { this.group.remove(this.weather.points); this.weather = null; }
    const w = WEATHER[type] || WEATHER.none;
    if (!w.n) return;
    const n = w.n, p = new Float32Array(n * 3), c = new Float32Array(n * 3), rnd = new R(n * 7 + 3);
    for (let i = 0; i < n; i++) {
      p[i * 3] = rnd.r(-20, 20); p[i * 3 + 1] = rnd.r(0, 12); p[i * 3 + 2] = rnd.r(-12, 5);
      const col = w.rainbow ? new THREE.Color().setHSL(rnd.n(), 0.9, 0.6) : new THREE.Color(w.color);
      c[i * 3] = col.r; c[i * 3 + 1] = col.g; c[i * 3 + 2] = col.b;
    }
    const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(p, 3)); g.setAttribute('color', new THREE.BufferAttribute(c, 3));
    const pts = new THREE.Points(g, new THREE.PointsMaterial({ size: w.size, map: SPRITE, vertexColors: true, transparent: true, depthWrite: false, blending: w.glow ? THREE.AdditiveBlending : THREE.NormalBlending, opacity: 0.9 }));
    this.group.add(pts); this.weather = { points: pts, w, type };
  }

  // Visual side of a stage event (the gameplay side runs in the simulation).
  event(name, fx) {
    const flash = (c, k) => { this.flashColor.set(c); this.flash = k; };
    switch (name) {
      case 'lightning': flash(0xcfe0ff, 1.4); fx?.thunder?.(); break;
      case 'downpour': this.setWeather('downpour'); break;
      case 'dusk': this.targetTime = 0.3; break;
      case 'night': case 'blackout': this.targetTime = 0.02; if (name === 'blackout') { this.blackout = 1; } break;
      case 'dawn': case 'sunReturn': case 'clear': this.targetTime = 0.75; if (name === 'clear') this.setWeather('none'); break;
      case 'moonbreak': flash(0x8090ff, 0.4); break;
      case 'fog': case 'smokeOut': this.fogTarget = 60; break;
      case 'eruption': flash(0xff5010, 1.0); this.shake = 0.5; this.burst(0xff6a20, 300); fx?.rumble?.(); break;
      case 'quake': case 'avalanche': case 'craneDrop': case 'treefall': this.shake = 0.6; fx?.rumble?.(); break;
      case 'lavaRise': case 'flood': case 'tideRise': this.waterTarget = 0.06; break;
      case 'blizzard': this.setWeather('blizzard'); this.fogTarget = 90; break;
      case 'sandstorm': this.setWeather('sand'); this.fogTarget = 70; break;
      case 'eclipse': case 'redMoon': this.targetTime = 0.05; flash(name === 'redMoon' ? 0xff2020 : 0x000000, 0.3); break;
      case 'supernova': flash(0xffffff, 2.2); this.shake = 0.3; break;
      case 'fireworks': case 'lanternsRise': case 'meteors': case 'crystalGrow': case 'geysers': case 'pour': this.burst(name === 'lanternsRise' ? 0xffb050 : name === 'meteors' ? 0xffffff : 0xffd040, 220, name !== 'geysers'); break;
      case 'riftPulse': case 'auroraSurge': case 'meltdownGlow': case 'neonFlicker': flash(name === 'meltdownGlow' ? 0x40ff60 : 0xa060ff, 0.6); if (this.aurora) this.aurora.material.uniforms.k.value = 1.4; break;
      case 'trainPass': this.addMover(0xffe0a0, -12, 60, 2.2); break;
      case 'helicopter': case 'searchlights': case 'lighthouse': this.addMover(0xffffff, -40, 8, 1); break;
      case 'crowdSurge': case 'fanfare': case 'bells': case 'shipHorn': this.crowdJump = 1; fx?.crowd?.(); break;
      case 'gravityShift': flash(0x8040ff, 0.5); break;
      case 'wind': case 'waves': case 'steam': case 'conveyor': case 'alarm': case 'storm': case 'mirage': case 'iceCrack': case 'wildfire': flash(name === 'alarm' ? 0xff0000 : 0xffffff, 0.25); break;
      default: break;
    }
  }
  burst(color, n, sky = true) {
    const p = new Float32Array(n * 3), v = [];
    const cx = (Math.random() - 0.5) * 30, cy = sky ? 14 + Math.random() * 6 : 0.5;
    for (let i = 0; i < n; i++) { p[i * 3] = cx; p[i * 3 + 1] = cy; p[i * 3 + 2] = -40; const a = Math.random() * 6.28, s = Math.random() * 0.35; v.push(Math.cos(a) * s, Math.sin(a) * s + (sky ? 0 : 0.3), 0); }
    const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(p, 3));
    const pts = new THREE.Points(g, new THREE.PointsMaterial({ size: 0.9, map: SPRITE, color, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, fog: false }));
    this.group.add(pts); this.movers.push({ pts, v, life: 1.8, kind: 'burst' });
  }
  addMover(color, z, speed, size) {
    const s = new THREE.Sprite(new THREE.SpriteMaterial({ map: SPRITE, color, transparent: true, blending: THREE.AdditiveBlending, depthWrite: false, fog: false }));
    s.scale.set(size * 6, size * 2, 1); s.position.set(-60, 2 + Math.random() * 4, z); this.group.add(s);
    this.movers.push({ s, speed, life: 6, kind: 'sprite' });
  }

  update(dt, camX) {
    this.time += (this.targetTime - this.time) * Math.min(1, dt * 0.5);
    const pal = palette(this.stage.theme, this.time);
    const sm = this.sky.material.uniforms;
    sm.top.value.copy(pal.top); sm.bottom.value.copy(pal.bottom);
    this.flash = Math.max(0, this.flash - dt * 3); sm.flash.value = this.flash * 0.6;
    const dark = this.blackout ? 0.35 : 1;
    this.sun.intensity = (this.baseSun * (0.5 + this.time * 0.7) + this.flash * 3) * dark;
    this.hemi.intensity = (this.baseHemi * (0.6 + this.time * 0.6) + this.flash) * dark;
    this.scene.fog.color.copy(pal.bottom);
    if (this.fogTarget) this.scene.fog.far += (this.fogTarget - this.scene.fog.far) * dt * 0.5;
    this.waterY += (this.waterTarget - this.waterY) * dt * 0.3;
    if (this.liquid) { this.liquid.position.y = this.waterY; if (this.lava) this.liquid.material.emissiveIntensity = 1.3 + Math.sin(performance.now() * 0.003) * 0.3; }
    if (this.aurora) { const u = this.aurora.material.uniforms; u.t.value += dt * 0.4; u.k.value += (0.55 - u.k.value) * dt * 0.3; }
    for (const l of this.layers) {
      if (l.kind === 'floaters') l.mesh.position.y = l.base.y + Math.sin(performance.now() * 0.0006 + l.depth) * 0.6;
      if (l.kind === 'crowd' && this.crowdJump) l.mesh.position.y = l.base.y + Math.abs(Math.sin(performance.now() * 0.02)) * 0.15 * this.crowdJump;
      if (l.kind === 'neon' || l.kind === 'torches') l.mesh.material.opacity = 0.85 + Math.sin(performance.now() * 0.01 + l.depth) * 0.15;
    }
    if (this.crowdJump) this.crowdJump = Math.max(0, this.crowdJump - dt * 0.3);
    // weather drift, wrapped around the camera
    if (this.weather) {
      const { w, points } = this.weather, a = points.geometry.attributes.position, p = a.array, t = performance.now() * 0.001;
      for (let i = 0; i < p.length; i += 3) {
        p[i] += (w.vx + (w.wobble ? Math.sin(t * w.wobble + i) * 0.01 : 0)) * dt * 60;
        p[i + 1] += w.vy * dt * 60;
        if (p[i + 1] < 0) p[i + 1] += 12; if (p[i + 1] > 12) p[i + 1] -= 12;
        if (p[i] < camX - 20) p[i] += 40; if (p[i] > camX + 20) p[i] -= 40;
      }
      a.needsUpdate = true;
    }
    for (const m of this.movers) {
      m.life -= dt;
      if (m.kind === 'burst') { const a = m.pts.geometry.attributes.position, p = a.array; for (let i = 0; i < m.v.length; i += 3) { p[i] += m.v[i]; p[i + 1] += m.v[i + 1]; m.v[i + 1] -= 0.004; } a.needsUpdate = true; m.pts.material.opacity = Math.max(0, m.life / 1.8); }
      else m.s.position.x += m.speed * dt;
      if (m.life <= 0) this.group.remove(m.pts || m.s);
    }
    this.movers = this.movers.filter((m) => m.life > 0);
  }
  dispose() { this.scene.remove(this.group); this.group.traverse((o) => { o.geometry?.dispose(); if (o.material) { o.material.map?.dispose(); o.material.dispose(); } }); }
}
