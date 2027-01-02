// Procedural 3D fighter: a jointed body built from the roster "look", plus features
// (kilt, axe, spider legs, missile pods...). Poses are blended per state and move phase.
import * as THREE from 'three';

const U = 0.01; // world units (cm) -> metres
const LEAN = new Set(['root', 'hips', 'spine', 'chest', 'neck', 'head']);

function mat(color, o = {}) {
  return new THREE.MeshStandardMaterial({ color, roughness: o.r ?? 0.55, metalness: o.m ?? 0.05, emissive: o.e ?? 0x000000, emissiveIntensity: o.ei ?? 1, ...o.extra });
}
function plaidTexture(c1, c2) {
  const cv = document.createElement('canvas'); cv.width = cv.height = 128;
  const g = cv.getContext('2d');
  g.fillStyle = '#' + c1.toString(16).padStart(6, '0'); g.fillRect(0, 0, 128, 128);
  g.globalAlpha = 0.55; g.fillStyle = '#' + c2.toString(16).padStart(6, '0');
  for (let i = 0; i < 128; i += 32) { g.fillRect(i, 0, 10, 128); g.fillRect(0, i, 128, 10); }
  g.globalAlpha = 0.35; g.fillStyle = '#111'; for (let i = 16; i < 128; i += 32) { g.fillRect(i, 0, 3, 128); g.fillRect(0, i, 128, 3); }
  const t = new THREE.CanvasTexture(cv); t.wrapS = t.wrapT = THREE.RepeatWrapping; t.repeat.set(3, 1); t.colorSpace = THREE.SRGBColorSpace;
  return t;
}

// Limb: a capsule hanging down from its joint (the joint is the parent group).
function limb(len, rad, material) {
  const m = new THREE.Mesh(new THREE.CapsuleGeometry(rad, Math.max(0.01, len - rad * 2), 6, 12), material);
  m.position.y = -len / 2; m.castShadow = true;
  return m;
}

export class FighterModel {
  constructor(data, opts = {}) {
    const L = data.look, h = L.h, build = L.build === 'heavy' ? 1.25 : L.build === 'slim' ? 0.88 : 1;
    this.data = data; this.h = h; this.group = new THREE.Group();
    const skin = mat(L.skin, { r: 0.6 });
    const robotic = L.features.includes('robotic');
    const c1 = mat(L.c1, { r: robotic ? 0.3 : 0.7, m: robotic ? 0.7 : 0.05 });
    const c2 = mat(L.c2, { r: 0.4, m: L.features.includes('armor') ? 0.75 : 0.15 });
    const glow = mat(L.glow, { e: L.glow, ei: 2.2 });
    this.glowMat = glow;
    const S = h; // overall scale
    const J = (name, parent, x, y, z) => { const g = new THREE.Group(); g.position.set(x, y, z); g.name = name; parent.add(g); this.j[name] = g; return g; };
    this.j = {};
    const root = J('root', this.group, 0, 0.98 * S, 0);
    const hips = J('hips', root, 0, 0, 0);
    { const hm = new THREE.Mesh(new THREE.SphereGeometry(0.15 * build, 16, 12), c1); hm.scale.set(1.15, 0.8, 0.8); hips.add(hm); }
    const spine = J('spine', hips, 0, 0.08 * S, 0);
    const torso = new THREE.Mesh(new THREE.CapsuleGeometry(0.15 * build, 0.3 * S, 8, 16), robotic ? c2 : c1);
    torso.position.y = 0.2 * S; torso.scale.set(1.15, 1, 0.75); torso.castShadow = true; spine.add(torso);
    const chest = J('chest', spine, 0, 0.36 * S, 0);
    const pecs = new THREE.Mesh(new THREE.SphereGeometry(0.19 * build, 16, 12), robotic ? c2 : c1);
    pecs.scale.set(1.2, 0.75, 0.7); pecs.castShadow = true; chest.add(pecs);
    const neck = J('neck', chest, 0, 0.14 * S, 0);
    { const nm = new THREE.Mesh(new THREE.CylinderGeometry(0.05, 0.06, 0.1, 10), skin); nm.position.y = 0.03; neck.add(nm); }
    const head = J('head', neck, 0, 0.13 * S, 0);
    const headMesh = new THREE.Mesh(new THREE.SphereGeometry(0.105, 24, 18), L.features.includes('mask') || robotic ? c2 : skin);
    headMesh.scale.set(0.9, 1.08, 0.98); headMesh.castShadow = true; head.add(headMesh);
    this.headGroup = head;
    // face direction is +x; eyes
    const eyeMat = L.features.includes('glowEyes') ? glow : mat(0x111111, { r: 0.2 });
    for (const z of [-0.035, 0.035]) { const e = new THREE.Mesh(new THREE.SphereGeometry(0.014, 8, 6), eyeMat); e.position.set(0.085, 0.02, z); head.add(e); }
    // arms
    for (const s of [1, -1]) {
      const side = s > 0 ? 'R' : 'L'; // R = near camera side (+z)
      const sh = J('shoulder' + side, chest, 0, 0.05, 0.23 * s * build);
      sh.add(Object.assign(new THREE.Mesh(new THREE.SphereGeometry(0.075 * build, 12, 10), L.features.includes('armor') ? c2 : c1), { castShadow: true }));
      sh.add(limb(0.3 * S, 0.055 * build, L.features.includes('armor') ? c1 : skin));
      const el = J('elbow' + side, sh, 0, -0.3 * S, 0);
      el.add(limb(0.27 * S, 0.048 * build, skin));
      const hand = J('hand' + side, el, 0, -0.28 * S, 0);
      { const hm = new THREE.Mesh(new THREE.SphereGeometry(0.05 * build, 10, 8), L.features.includes('robotic') ? c2 : skin); hm.scale.set(1, 1.2, 0.8); hand.add(hm); }
      if (L.features.includes('claws')) for (let i = 0; i < 3; i++) { const c = new THREE.Mesh(new THREE.ConeGeometry(0.012, 0.09, 6), mat(0xeeeeee, { m: 0.6, r: 0.3 })); c.position.set(0.02, -0.07, (i - 1) * 0.02); c.rotation.z = Math.PI; hand.add(c); }
    }
    // legs
    for (const s of [1, -1]) {
      const side = s > 0 ? 'R' : 'L';
      const th = J('thigh' + side, hips, 0, -0.04, 0.1 * s * build);
      th.add(limb(0.44 * S, 0.075 * build, L.features.includes('kilt') ? skin : c1));
      const kn = J('knee' + side, th, 0, -0.44 * S, 0);
      kn.add(limb(0.42 * S, 0.06 * build, L.features.includes('kilt') ? skin : c1));
      const ft = J('foot' + side, kn, 0, -0.43 * S, 0);
      const boot = new THREE.Mesh(new THREE.BoxGeometry(0.2, 0.08, 0.1), c2); boot.position.set(0.04, -0.03, 0); boot.castShadow = true; ft.add(boot);
    }
    this.addFeatures(L, { skin, c1, c2, glow, build, S });
    if (opts.bigHead) this.headGroup.scale.setScalar(1.8);
    this.pose = {}; this.time = 0; this.trail = [];
    this.group.traverse((o) => { if (o.isMesh) { o.castShadow = true; if (o.material.emissive) o.material.userData.e = o.material.emissive.getHex(); } });
  }

  addFeatures(L, { skin, c1, c2, glow, build, S }) {
    const f = new Set(L.features), j = this.j;
    const add = (parent, mesh, x = 0, y = 0, z = 0) => { mesh.position.set(x, y, z); mesh.castShadow = true; parent.add(mesh); return mesh; };
    if (f.has('kilt')) {
      const k = new THREE.Mesh(new THREE.CylinderGeometry(0.2 * build, 0.3 * build, 0.34 * S, 20, 1, true), new THREE.MeshStandardMaterial({ map: plaidTexture(L.c1, L.c2), side: THREE.DoubleSide, roughness: 0.9 }));
      add(j.hips, k, 0, -0.14 * S, 0);
      add(j.hips, new THREE.Mesh(new THREE.TorusGeometry(0.19 * build, 0.025, 8, 24), mat(0x3a2a1a)), 0, 0.03, 0).rotation.x = Math.PI / 2;
      const sash = new THREE.Mesh(new THREE.BoxGeometry(0.06, 0.55 * S, 0.02), new THREE.MeshStandardMaterial({ map: plaidTexture(L.c1, L.c2) }));
      add(j.spine, sash, 0.13, 0.2 * S, 0).rotation.x = 0.6;
    }
    if (f.has('axe')) {
      const axe = new THREE.Group();
      axe.add(Object.assign(new THREE.Mesh(new THREE.CylinderGeometry(0.018, 0.02, 0.75, 8), mat(0x5a3a1a)), { castShadow: true }));
      const blade = new THREE.Mesh(new THREE.CylinderGeometry(0.16, 0.16, 0.02, 20, 1, false, 0, Math.PI), mat(0xcfd6dc, { m: 0.9, r: 0.25 }));
      blade.rotation.x = Math.PI / 2; blade.position.set(0.02, -0.3, 0); axe.add(blade);
      axe.position.set(0.02, -0.02, 0); axe.rotation.z = Math.PI / 2;
      j.handR.add(axe); this.weapon = axe;
    }
    if (f.has('sword')) {
      const sw = new THREE.Mesh(new THREE.BoxGeometry(0.03, 0.85, 0.015), mat(0xdde6ee, { m: 0.9, r: 0.2 }));
      sw.position.set(0.02, -0.45, 0); j.handR.add(sw); this.weapon = sw;
    }
    if (f.has('staff')) {
      const st = new THREE.Mesh(new THREE.CylinderGeometry(0.02, 0.02, 1.6, 8), mat(0x6a4a2a));
      st.position.set(0, -0.1, 0); j.handL.add(st);
      add(st, new THREE.Mesh(new THREE.OctahedronGeometry(0.06), glow), 0, 0.82, 0);
    }
    if (f.has('spiderLegs')) {
      this.spider = [];
      for (let i = 0; i < 4; i++) for (const s of [1, -1]) {
        const base = new THREE.Group(); base.position.set(-0.1, 0.1 + i * 0.05, 0.12 * s); j.spine.add(base);
        const seg1 = new THREE.Mesh(new THREE.CapsuleGeometry(0.022, 0.42, 4, 8), c2); seg1.position.y = 0.22; base.add(seg1);
        const knee = new THREE.Group(); knee.position.y = 0.44; base.add(knee);
        const seg2 = new THREE.Mesh(new THREE.CapsuleGeometry(0.016, 0.5, 4, 8), c1); seg2.position.y = 0.26; knee.add(seg2);
        const tip = new THREE.Mesh(new THREE.ConeGeometry(0.02, 0.1, 6), glow); tip.position.y = 0.54; knee.add(tip);
        base.rotation.set(s * (0.9 + i * 0.12), 0, 0.6 - i * 0.35); knee.rotation.z = -1.4 + i * 0.15;
        this.spider.push({ base, knee, i, s });
      }
    }
    if (f.has('shoulderPods')) {
      this.pods = [];
      for (const s of [1, -1]) {
        const pod = new THREE.Group(); pod.position.set(-0.06, 0.12, 0.2 * s * build); j.chest.add(pod);
        pod.add(Object.assign(new THREE.Mesh(new THREE.BoxGeometry(0.16, 0.12, 0.12), c2), { castShadow: true }));
        for (let i = 0; i < 4; i++) { const t = new THREE.Mesh(new THREE.CylinderGeometry(0.018, 0.018, 0.04, 8), glow); t.rotation.z = Math.PI / 2; t.position.set(0.08, (i % 2 - 0.5) * 0.05, (Math.floor(i / 2) - 0.5) * 0.05); pod.add(t); }
        this.pods.push(pod);
      }
    }
    if (f.has('horns')) for (const s of [1, -1]) { const h = new THREE.Mesh(new THREE.ConeGeometry(0.025, 0.16, 8), mat(0xe8dcc0)); h.position.set(0.02, 0.1, 0.06 * s); h.rotation.x = -0.5 * s; h.rotation.z = -0.4; this.j.head.add(h); }
    if (f.has('helmet')) { const hm = new THREE.Mesh(new THREE.SphereGeometry(0.118, 20, 12, 0, Math.PI * 2, 0, Math.PI / 1.8), c2); hm.position.y = 0.01; this.j.head.add(hm); }
    if (f.has('hood')) { const hd = new THREE.Mesh(new THREE.SphereGeometry(0.13, 20, 14, Math.PI * 0.15, Math.PI * 1.7), c1); hd.material = hd.material.clone(); hd.material.side = THREE.DoubleSide; hd.rotation.y = Math.PI; hd.position.set(-0.01, 0.01, 0); this.j.head.add(hd); }
    if (f.has('mask')) { const mk = new THREE.Mesh(new THREE.BoxGeometry(0.04, 0.06, 0.15), c2); mk.position.set(0.085, -0.04, 0); this.j.head.add(mk); }
    if (f.has('longHair')) { const hr = new THREE.Mesh(new THREE.ConeGeometry(0.09, 0.42, 12), mat(0x2a1a10, { r: 0.8 })); hr.position.set(-0.07, -0.12, 0); hr.rotation.z = -0.25; this.j.head.add(hr); this.hair = hr; }
    if (f.has('beard')) { const bd = new THREE.Mesh(new THREE.ConeGeometry(0.06, 0.14, 10), mat(0x4a2a14, { r: 0.9 })); bd.position.set(0.06, -0.1, 0); bd.rotation.z = Math.PI + 0.3; this.j.head.add(bd); }
    if (f.has('cape') || f.has('wings')) {
      const shape = f.has('wings') ? new THREE.PlaneGeometry(0.8, 0.6, 6, 4) : new THREE.PlaneGeometry(0.5, 1.0, 6, 8);
      const cm = new THREE.Mesh(shape, new THREE.MeshStandardMaterial({ color: f.has('wings') ? L.glow : L.c1, side: THREE.DoubleSide, roughness: 0.8, transparent: f.has('wings'), opacity: f.has('wings') ? 0.55 : 1, emissive: f.has('wings') ? L.glow : 0, emissiveIntensity: 0.4 }));
      cm.rotation.y = Math.PI / 2; cm.position.set(-0.14, f.has('wings') ? 0.05 : -0.38, 0); this.j.chest.add(cm); this.cape = cm;
    }
    if (f.has('tail')) {
      let p = this.j.hips; this.tail = [];
      for (let i = 0; i < 6; i++) { const g = new THREE.Group(); g.position.set(-0.08, i ? -0.09 : -0.05, 0); p.add(g); g.add(Object.assign(new THREE.Mesh(new THREE.SphereGeometry(0.05 - i * 0.006, 8, 6), this.j.hips.children[0].material), { castShadow: true })); this.tail.push(g); p = g; }
    }
    if (f.has('crystal')) { const c = new THREE.Mesh(new THREE.OctahedronGeometry(0.08), glow); c.position.set(0, 0.32, 0); this.j.head.add(c); this.crystal = c; }
    if (f.has('chains')) for (let i = 0; i < 6; i++) { const t = new THREE.Mesh(new THREE.TorusGeometry(0.03, 0.008, 6, 12), mat(0x999999, { m: 0.9, r: 0.3 })); t.position.set(0.12, 0.3 - i * 0.07, (i % 2 ? 1 : -1) * 0.03); t.rotation.y = i % 2 ? Math.PI / 2 : 0; this.j.spine.add(t); }
    if (f.has('armor')) for (const s of [1, -1]) { const a = new THREE.Mesh(new THREE.SphereGeometry(0.1 * build, 12, 8, 0, Math.PI * 2, 0, Math.PI / 2), c2); a.position.set(0, 0.03, 0); this.j['shoulder' + (s > 0 ? 'R' : 'L')].add(a); }
  }

  // Target pose for a state. Angles in radians: [x, y, z] per joint. +z bends "forward" (towards +x).
  targetPose(f, t) {
    const P = {}, set = (j, x, y, z) => (P[j] = [x, y, z]);
    const st = f.state, mv = f.move, time = this.time;
    const phase = mv ? (f.t < mv.startup ? 'start' : f.t < mv.startup + mv.active ? 'active' : 'recover') : null;
    const k = mv ? (phase === 'start' ? f.t / Math.max(1, mv.startup) : phase === 'active' ? 1 : 1 - (f.t - mv.startup - mv.active) / Math.max(1, mv.recovery)) : 0;
    // guard stance base
    const breathe = Math.sin(time * 3) * 0.03;
    set('root', 0, 0, 0); set('hips', 0, 0, 0);
    set('spine', 0, 0, 0.1 + breathe); set('chest', 0, -0.25, 0.05); set('neck', 0, 0.2, -0.1); set('head', 0, 0.15, 0);
    set('shoulderR', -0.2, 0, 1.2); set('elbowR', 0, 0, 1.9); set('shoulderL', 0.2, 0, 0.7); set('elbowL', 0, 0, 2.1);
    set('thighR', 0.08, 0, 0.35); set('kneeR', 0, 0, -0.5); set('footR', 0, 0, 0.15);
    set('thighL', -0.08, 0, -0.25); set('kneeL', 0, 0, -0.45); set('footL', 0, 0, 0.7);
    this.rootY = -0.04 - Math.abs(breathe) * 0.2;
    const lerpP = (a, b, w) => { for (const j in b) { const A = a[j] || [0, 0, 0]; a[j] = [A[0] + (b[j][0] - A[0]) * w, A[1] + (b[j][1] - A[1]) * w, A[2] + (b[j][2] - A[2]) * w]; } };
    const over = (o, w = 1) => lerpP(P, o, w);
    if (st === 'walk' || st === 'run') {
      const sp = st === 'run' ? 14 : 8, s = Math.sin(time * sp), dir = Math.sign(f.vx * f.facing) || 1;
      set('thighR', 0.08, 0, 0.1 + s * 0.6 * dir); set('kneeR', 0, 0, -0.3 - Math.max(0, -s) * 0.9);
      set('thighL', -0.08, 0, 0.1 - s * 0.6 * dir); set('kneeL', 0, 0, -0.3 - Math.max(0, s) * 0.9);
      if (st === 'run') { set('spine', 0, 0, 0.45); set('shoulderR', 0, 0, -s * 1.1); set('shoulderL', 0, 0, s * 1.1); set('elbowR', 0, 0, 1.6); set('elbowL', 0, 0, 1.6); }
      this.rootY = -0.03 + Math.abs(Math.cos(time * sp)) * 0.03;
    }
    if (st === 'crouch' || st === 'crouchBlock' || (mv && mv.crouch && (st === 'attack'))) {
      set('thighR', 0, 0, 1.5); set('kneeR', 0, 0, -2.2); set('thighL', 0, 0, 0.9); set('kneeL', 0, 0, -1.9); set('footR', 0, 0, 0.7); set('footL', 0, 0, 1.0);
      set('spine', 0, 0, 0.35); this.rootY = -0.42 * this.h;
    }
    if (st === 'block' || st === 'crouchBlock' || st === 'blockstun') {
      set('shoulderR', -0.3, 0, 1.7); set('elbowR', 0, 0, 2.5); set('shoulderL', 0.3, 0, 1.5); set('elbowL', 0, 0, 2.5); set('neck', 0, 0, 0.35); set('chest', 0, -0.1, 0.1);
    }
    if (st === 'jumpsquat') { set('thighR', 0, 0, 1.0); set('kneeR', 0, 0, -1.6); set('thighL', 0, 0, 0.7); set('kneeL', 0, 0, -1.4); this.rootY = -0.25; }
    if (st === 'air' || st === 'backdash') {
      set('thighR', 0, 0, 1.6); set('kneeR', 0, 0, -2.4); set('thighL', 0, 0, 1.2); set('kneeL', 0, 0, -2.3); set('spine', 0, 0, 0.3);
      if (f.jumpDir) { set('root', 0, 0, -((time * 9) % (Math.PI * 2)) * (f.vy < 14 && f.y > 60 ? 1 : 0)); }
    }
    if (st === 'hitstun') { set('spine', 0, 0, -0.5); set('neck', 0, 0, -0.5); set('shoulderR', 0, 0, -0.5); set('shoulderL', 0, 0, -0.8); this.rootY = -0.06; }
    if (st === 'juggle') { set('root', 0, 0, -1.2 - Math.min(1.5, f.t * 0.02)); set('spine', 0, 0, -0.4); set('shoulderR', 0, 0, -1.8); set('shoulderL', 0, 0, -2.2); set('thighR', 0, 0, 0.6); set('thighL', 0, 0, -0.2); }
    if (st === 'knockdown' || st === 'finaleVictim' && this.time % 1 > 2) { set('root', 0, 0, -1.55); set('spine', 0, 0, -0.1); set('shoulderR', 0, 0, -2.6); set('shoulderL', 0, 0, -2.4); set('thighR', 0, 0, 0.2); set('kneeR', 0, 0, -0.4); this.rootY = -0.82 * this.h; }
    if (st === 'getup') { const w = f.t / 22; set('root', 0, 0, -1.55 * (1 - w)); set('thighR', 0, 0, 1.4 * (1 - w)); set('kneeR', 0, 0, -2 * (1 - w)); this.rootY = -0.82 * this.h * (1 - w); }
    if (st === 'dizzy' || st === 'finaleVictim') { set('spine', Math.sin(time * 2.5) * 0.25, 0, -0.2); set('neck', Math.sin(time * 3) * 0.4, 0, 0.3); set('shoulderR', 0, 0, 0.1); set('shoulderL', 0, 0, 0.1); set('elbowR', 0, 0, 0.3); set('elbowL', 0, 0, 0.3); }
    if (st === 'victory') { set('shoulderR', -0.3, 0, 2.9); set('elbowR', 0, 0, 0.4); set('chest', 0, 0.1, -0.1); set('head', 0, -0.3, -0.2); }
    if (st === 'finale') { const w = Math.min(1, f.t / 40); set('shoulderR', -0.2, 0, 2.6 * w); set('shoulderL', 0.2, 0, 2.6 * w); set('elbowR', 0, 0, 0.2); set('elbowL', 0, 0, 0.2); set('spine', 0, 0, -0.2 * w); }
    if (st === 'thrown') set('root', 0, 0, -1);
    if (mv && (st === 'attack' || st === 'special' || st === 'airAttack')) {
      const A = {}; const a = (j, x, y, z) => (A[j] = [x, y, z]);
      switch (mv.anim) {
        case 'jab': case 'lowJab': a('shoulderR', -0.1, 0, 1.55); a('elbowR', 0, 0, 0.05); a('chest', 0, -0.5, 0.1); break;
        case 'cross': a('shoulderL', 0, 0, 1.55); a('elbowL', 0, 0, 0.05); a('chest', 0, 0.55, 0.15); a('spine', 0, 0, 0.25); break;
        case 'uppercut': a('shoulderR', 0, 0, 3.0); a('elbowR', 0, 0, 0.5); a('spine', 0, 0, -0.35); a('thighR', 0, 0, 0.3); a('kneeR', 0, 0, -0.2); break;
        case 'snapKick': a('thighR', 0, 0, 1.6); a('kneeR', 0, 0, -0.15); a('spine', 0, 0, -0.2); break;
        case 'roundhouse': a('thighR', 0.8, 0, 1.9); a('kneeR', 0, 0, -0.1); a('spine', 0, 0, -0.5); a('chest', 0, 0.6, 0); break;
        case 'lowKick': a('thighR', 0, 0, 1.2); a('kneeR', 0, 0, 0); break;
        case 'sweep': a('thighR', 0, 0, 1.45); a('kneeR', 0, 0, 0); a('root', 0, (k * 6) % 6.28, 0); break;
        case 'jumpPunch': a('shoulderR', 0, 0, 1.2); a('elbowR', 0, 0, 0.1); break;
        case 'jumpKick': a('thighR', 0, 0, 1.0); a('kneeR', 0, 0, -0.05); a('thighL', 0, 0, 0.2); a('kneeL', 0, 0, -1.8); break;
        case 'throw': case 'grab': a('shoulderR', 0, 0, 1.6); a('shoulderL', 0, 0, 1.6); a('elbowR', 0, 0, 0.3); a('elbowL', 0, 0, 0.3); if (phase === 'recover') a('spine', 0, 0, -0.9); break;
        case 'cast': case 'palm': a('shoulderR', 0, 0, 1.6); a('elbowR', 0, 0, 0.0); a('shoulderL', 0, 0, 1.5); a('elbowL', 0, 0, 0.2); a('chest', 0, -0.3, 0.1); break;
        case 'castLow': a('shoulderR', 0, 0, 0.9); a('elbowR', 0, 0, 0.1); a('spine', 0, 0, 0.7); a('thighR', 0, 0, 1.2); a('kneeR', 0, 0, -1.6); break;
        case 'dashStrike': a('shoulderR', 0, 0, 1.6); a('elbowR', 0, 0, 0); a('spine', 0, 0, 0.6); a('thighL', 0, 0, -0.6); break;
        case 'rising': a('shoulderR', 0, 0, 3.1); a('elbowR', 0, 0, 0.1); a('thighR', 0, 0, 1.5); a('kneeR', 0, 0, -1.8); a('root', 0, (f.t * 0.5) % 6.28, 0); break;
        case 'pound': a('shoulderR', 0, 0, phase === 'start' ? 3 : 0.6); a('shoulderL', 0, 0, phase === 'start' ? 3 : 0.6); a('spine', 0, 0, phase === 'start' ? -0.3 : 0.8); break;
        case 'diveKick': a('thighR', 0, 0, 0.6); a('kneeR', 0, 0, 0); a('root', 0, 0, -0.5); break;
        case 'slide': a('root', 0, 0, -1.2); a('thighR', 0, 0, 1.5); a('kneeR', 0, 0, 0); a('thighL', 0, 0, 0.6); a('kneeL', 0, 0, -1.5); break;
        case 'counter': a('shoulderR', -0.5, 0, 1.2); a('elbowR', 0, 0, 1.8); a('shoulderL', 0.5, 0, 1.2); a('elbowL', 0, 0, 1.8); a('spine', 0, 0, -0.15); break;
        case 'spin': case 'legStorm': a('root', 0, (f.t * 0.6) % 6.28, mv.anim === 'legStorm' ? -1.1 : 0); a('shoulderR', -1.5, 0, 0); a('shoulderL', 1.5, 0, 0); a('thighR', 0, 0, 1.2); break;
        case 'vanish': a('spine', 0, 0, 0.5); a('shoulderR', 0, 0, 0.3); break;
        default: break;
      }
      over(A, Math.max(0, Math.min(1, k)));
      if (mv.crouch) this.rootY = -0.42 * this.h;
      if (mv.anim === 'slide' || mv.anim === 'legStorm') this.rootY = -0.6 * this.h;
    }
    return P;
  }

  update(f, dt, opts = {}) {
    this.time += dt;
    const target = this.targetPose(f, this.time);
    const snap = f.state === 'attack' || f.state === 'special' || f.state === 'airAttack' ? 0.55 : 0.25;
    for (const name in this.j) {
      const g = this.j[name], tp = target[name] || [0, 0, 0];
      const cur = this.pose[name] || [0, 0, 0];
      for (let i = 0; i < 3; i++) cur[i] += (tp[i] - cur[i]) * snap;
      this.pose[name] = cur;
      // body joints use 'positive = lean forward' in the pose tables; the z axis leans back, so flip
      g.rotation.set(cur[0], cur[1], LEAN.has(name) ? -cur[2] : cur[2]);
    }
    this.j.root.position.y = 0.98 * this.h + (this.rootY || 0);
    // the fighter faces +x; turn to its facing with a slight 3/4 view towards the camera
    const yaw = f.facing > 0 ? -0.35 : Math.PI + 0.35;
    this.group.rotation.y += (yaw - this.group.rotation.y) * 0.35;
    this.group.position.set(f.x * U, f.y * U, 0);
    if (this.spider) for (const l of this.spider) { l.knee.rotation.z = -1.4 + l.i * 0.15 + Math.sin(this.time * 6 + l.i + (l.s > 0 ? 0 : 1.5)) * 0.18; }
    if (this.tail) this.tail.forEach((g, i) => { g.rotation.z = Math.sin(this.time * 3 + i * 0.6) * 0.25 - 0.15; });
    if (this.cape) this.cape.rotation.z = Math.sin(this.time * 2) * 0.08 - Math.min(0.6, Math.abs(f.vx) * 0.05);
    if (this.crystal) { this.crystal.rotation.y += dt * 2; this.crystal.position.y = 0.32 + Math.sin(this.time * 2) * 0.03; }
    this.glowMat.emissiveIntensity = f.ex && f.state === 'special' ? 5 : opts.charged ? 3.2 : 2.2;
    const flash = f.state === 'hitstun' && f.t < 4;
    this.group.visible = !(f.invuln > 0 && f.state === 'getup' && Math.floor(this.time * 30) % 2);
    if (flash !== this.flashing) { this.flashing = flash; this.group.traverse((o) => { if (o.isMesh && o.material.emissive && o.material !== this.glowMat) o.material.emissiveIntensity = flash ? 0.6 : 1, o.material.emissive?.setHex?.(flash ? 0xffffff : (o.material.userData.e ?? 0)); }); }
  }
}
