// Anatomy helpers: shaped limbs and torsos (lathe profiles), fists, faces, and detail materials.
import * as THREE from 'three';

// Mesh detail: 1 = base, up to 4. Set from the render resolution so a supersampled 4K–16K image gets
// more triangles (smoother silhouettes, rounder joints, separate finger joints).
export let DETAIL = 1;
export function setDetail(k) { DETAIL = Math.max(1, Math.min(4, k)); }
export const seg = (n) => Math.max(3, Math.round(n * DETAIL));
export const detailForWidth = (w) => (w >= 7680 ? 4 : w >= 3840 ? 3 : w >= 2560 ? 2 : w >= 1920 ? 1.5 : 1);

// Smooth a lathe profile with a Catmull-Rom curve, sampled more finely at higher detail.
function smoothProfile(pts, samples) {
  const curve = new THREE.SplineCurve(pts);
  return curve.getPoints(samples);
}

// A limb hanging down from its joint: wide at the top, a muscle bulge, narrow at the end.
export function shapedLimb(len, rad, material, top = 1.15, end = 0.75, bulge = 0.18) {
  const pts = [new THREE.Vector2(0, rad * 0.45)];
  const n = Math.round(14 * DETAIL);
  for (let i = 0; i <= n; i++) {
    const t = i / n;
    const r = rad * (top + (end - top) * t) + Math.sin(Math.min(1, t * 1.6) * Math.PI) * bulge * rad;
    pts.push(new THREE.Vector2(Math.max(0.004, r), -t * len));
  }
  pts.push(new THREE.Vector2(0, -len - rad * end * 0.45));
  const m = new THREE.Mesh(new THREE.LatheGeometry(DETAIL > 1 ? smoothProfile(pts, pts.length * 2) : pts, seg(18)), material);
  m.scale.z = 0.86; m.castShadow = true;
  return m;
}

// Torso from the waist up: waist, ribs, chest and shoulders; heavier builds are broader.
export function shapedTorso(height, width, material, build) {
  const prof = [[0, 0.78], [0.12, 0.72], [0.3, 0.8], [0.55, 0.98], [0.75, 1.05], [0.9, 0.95], [1, 0.55]];
  const pts = [new THREE.Vector2(0, 0)];
  for (const [t, k] of prof) pts.push(new THREE.Vector2(width * k * (build > 1 ? 1 + (t - 0.3) * 0.25 : 1), t * height));
  pts.push(new THREE.Vector2(0, height));
  const m = new THREE.Mesh(new THREE.LatheGeometry(smoothProfile(pts, seg(20)), seg(24)), material);
  m.scale.z = 0.62; m.castShadow = true;
  return m;
}

// A closed fist: palm plus four curled fingers and a thumb.
export function fist(material, size = 1) {
  const g = new THREE.Group();
  const palm = new THREE.Mesh(new THREE.BoxGeometry(0.075, 0.085, 0.05).translate(0, -0.035, 0), material);
  palm.castShadow = true; g.add(palm);
  for (let i = 0; i < 4; i++) {
    const z = (i - 1.5) * 0.0145, len = i === 0 || i === 3 ? 0.9 : 1;
    if (DETAIL >= 2) {
      // two curled joints per finger plus a knuckle, so the fist reads clearly when rendered large
      const k = new THREE.Mesh(new THREE.SphereGeometry(0.012, seg(6), seg(5)), material); k.position.set(0.018, -0.078, z); g.add(k);
      const p1 = new THREE.Mesh(new THREE.CapsuleGeometry(0.0105, 0.018 * len, seg(3), seg(6)), material);
      p1.position.set(0.032, -0.078, z); p1.rotation.z = Math.PI / 2; p1.castShadow = true; g.add(p1);
      const p2 = new THREE.Mesh(new THREE.CapsuleGeometry(0.0095, 0.014 * len, seg(3), seg(6)), material);
      p2.position.set(0.043, -0.062, z); p2.castShadow = true; g.add(p2);
    } else {
      const f = new THREE.Mesh(new THREE.CapsuleGeometry(0.011, 0.028, 3, 6), material);
      f.position.set(0.03, -0.075, z); f.rotation.z = Math.PI / 2; f.castShadow = true; g.add(f);
    }
  }
  const th = new THREE.Mesh(new THREE.CapsuleGeometry(0.011, 0.03, seg(3), seg(6)), material);
  th.position.set(0.025, -0.045, 0.03); th.rotation.set(0.5, 0, 1.1); g.add(th);
  g.scale.setScalar(size);
  return g;
}

// Face details on a head facing +x.
export function face(head, skin, o = {}) {
  const add = (geo, x, y, z, rot, sc, mat = skin) => { const m = new THREE.Mesh(geo, mat); m.position.set(x, y, z); if (rot) m.rotation.set(...rot); if (sc) m.scale.set(...sc); m.castShadow = true; head.add(m); return m; };
  add(new THREE.SphereGeometry(0.07, seg(14), seg(10)), 0.03, -0.06, 0, null, [1.05, 0.7, 1.05]);                 // jaw
  add(new THREE.ConeGeometry(0.016, 0.045, seg(8)), 0.1, -0.005, 0, [0, 0, -Math.PI / 2]);                    // nose
  for (const s of [1, -1]) add(new THREE.BoxGeometry(0.012, 0.007, 0.03), 0.094, 0.045, 0.036 * s, [0.18 * s, 0, -0.3], null, o.brow || skin); // brows
  for (const s of [1, -1]) add(new THREE.SphereGeometry(0.02, seg(8), seg(6)), -0.005, 0, 0.1 * s, null, [0.6, 1, 0.4]); // ears
  if (o.mouth) add(new THREE.BoxGeometry(0.004, 0.006, 0.035), 0.1, -0.06, 0, null, null, o.mouth);
  if (DETAIL >= 2) {
    // cheekbones, upper lip, chin and eyelids: only visible at high resolution
    for (const s of [1, -1]) add(new THREE.SphereGeometry(0.022, seg(8), seg(6)), 0.082, -0.018, 0.045 * s, null, [0.7, 0.55, 1]);
    add(new THREE.SphereGeometry(0.02, seg(8), seg(6)), 0.092, -0.048, 0, null, [0.5, 0.35, 1.2]);
    add(new THREE.SphereGeometry(0.024, seg(8), seg(6)), 0.078, -0.098, 0, null, [0.8, 0.7, 1]);
    for (const s of [1, -1]) add(new THREE.SphereGeometry(0.019, seg(8), seg(5), 0, Math.PI * 2, 0, Math.PI / 2), 0.088, 0.026, 0.037 * s, [0, 0, -0.5], [0.55, 0.45, 1], o.brow ? skin : skin);
  }
}

// Shared subtle surface-detail normal map (fabric / skin pores / metal scratches).
let detailTex = null;
export function detailNormal() {
  if (detailTex) return detailTex;
  const c = document.createElement('canvas'); c.width = c.height = 256;
  const g = c.getContext('2d'), img = g.createImageData(256, 256);
  let s = 7;
  const r = () => ((s = (s * 16807) % 2147483647) / 2147483647);
  for (let i = 0; i < 256 * 256; i++) { const nx = 128 + (r() - 0.5) * 50, ny = 128 + (r() - 0.5) * 50; img.data.set([nx, ny, 255, 255], i * 4); }
  g.putImageData(img, 0, 0);
  detailTex = new THREE.CanvasTexture(c); detailTex.wrapS = detailTex.wrapT = THREE.RepeatWrapping; detailTex.repeat.set(4, 4);
  return detailTex;
}

export function skinMaterial(color) {
  return new THREE.MeshPhysicalMaterial({ color, roughness: 0.52, metalness: 0, sheen: 0.35, sheenRoughness: 0.6, sheenColor: new THREE.Color(color).offsetHSL(0, -0.1, 0.15), normalMap: detailNormal(), normalScale: new THREE.Vector2(0.15, 0.15) });
}
export function clothMaterial(color, o = {}) {
  return new THREE.MeshPhysicalMaterial({ color, roughness: o.r ?? 0.82, metalness: o.m ?? 0, sheen: 0.5, sheenRoughness: 0.8, sheenColor: new THREE.Color(color).offsetHSL(0, 0, 0.2), normalMap: detailNormal(), normalScale: new THREE.Vector2(0.45, 0.45) });
}
export function metalMaterial(color, o = {}) {
  return new THREE.MeshPhysicalMaterial({ color, roughness: o.r ?? 0.32, metalness: 0.85, clearcoat: 0.6, clearcoatRoughness: 0.25, normalMap: detailNormal(), normalScale: new THREE.Vector2(0.25, 0.25) });
}
