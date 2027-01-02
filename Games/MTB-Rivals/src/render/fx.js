// Effects: hit sparks, impact rings, dust, projectile visuals, teleport puffs, EX aura, finale.
import * as THREE from 'three';
import { SPRITE } from './stageView.js';

const U = 0.01;

class Burst {
  constructor(scene, n, color, pos, o = {}) {
    const p = new Float32Array(n * 3); this.v = new Float32Array(n * 3);
    for (let i = 0; i < n; i++) {
      p[i * 3] = pos.x; p[i * 3 + 1] = pos.y; p[i * 3 + 2] = pos.z;
      const a = Math.random() * Math.PI * 2, b = (Math.random() - 0.5) * Math.PI, s = (o.speed ?? 0.08) * (0.3 + Math.random());
      this.v[i * 3] = Math.cos(a) * Math.cos(b) * s * (o.dirX ?? 1); this.v[i * 3 + 1] = Math.sin(b) * s + (o.up ?? 0); this.v[i * 3 + 2] = Math.sin(a) * Math.cos(b) * s * 0.5;
    }
    const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(p, 3));
    this.pts = new THREE.Points(g, new THREE.PointsMaterial({ size: o.size ?? 0.12, map: SPRITE, color, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, toneMapped: false }));
    scene.add(this.pts); this.scene = scene; this.life = this.max = o.life ?? 0.45; this.grav = o.grav ?? 0.002;
  }
  update(dt) {
    this.life -= dt;
    const a = this.pts.geometry.attributes.position, p = a.array, v = this.v;
    for (let i = 0; i < p.length; i += 3) { p[i] += v[i]; p[i + 1] += v[i + 1]; p[i + 2] += v[i + 2]; v[i] *= 0.93; v[i + 1] = v[i + 1] * 0.93 - this.grav; v[i + 2] *= 0.93; }
    a.needsUpdate = true; this.pts.material.opacity = Math.max(0, this.life / this.max);
    if (this.life <= 0) { this.scene.remove(this.pts); this.pts.geometry.dispose(); this.pts.material.dispose(); return false; }
    return true;
  }
}
class Ring {
  constructor(scene, color, pos, o = {}) {
    this.m = new THREE.Mesh(new THREE.RingGeometry(0.2, 0.28, 48), new THREE.MeshBasicMaterial({ color, transparent: true, blending: THREE.AdditiveBlending, side: THREE.DoubleSide, depthWrite: false, toneMapped: false }));
    this.m.position.copy(pos); if (o.ground) this.m.rotation.x = -Math.PI / 2; else this.m.rotation.y = o.yaw ?? 0;
    scene.add(this.m); this.scene = scene; this.life = this.max = o.life ?? 0.3; this.grow = o.grow ?? 9;
  }
  update(dt) {
    this.life -= dt; const k = 1 - this.life / this.max;
    this.m.scale.setScalar(1 + k * this.grow); this.m.material.opacity = (1 - k) * 0.9;
    if (this.life <= 0) { this.scene.remove(this.m); this.m.geometry.dispose(); this.m.material.dispose(); return false; }
    return true;
  }
}

export class Fx {
  constructor(scene) { this.scene = scene; this.items = []; this.proj = new Map(); this.lights = []; }
  hit(e, heavy) {
    const pos = new THREE.Vector3(e.x * U, e.y * U, 0.3);
    const col = e.color ?? (heavy ? 0xffd080 : 0xfff0c0);
    this.items.push(new Burst(this.scene, heavy ? 70 : 36, col, pos, { speed: heavy ? 0.11 : 0.07, life: heavy ? 0.5 : 0.35, size: heavy ? 0.16 : 0.11 }));
    this.items.push(new Burst(this.scene, 12, 0xffffff, pos, { speed: 0.03, life: 0.15, size: heavy ? 0.6 : 0.4 }));
    this.items.push(new Ring(this.scene, col, pos, { life: heavy ? 0.32 : 0.22, grow: heavy ? 10 : 6, yaw: 0 }));
    this.flashLight(pos, col, heavy ? 6 : 3);
  }
  block(e) { const pos = new THREE.Vector3(e.x * U, e.y * U, 0.3); this.items.push(new Burst(this.scene, 24, 0x88c8ff, pos, { speed: 0.06, life: 0.25, size: 0.1 })); this.items.push(new Ring(this.scene, 0x88c8ff, pos, { life: 0.2, grow: 4 })); }
  dust(x, heavy) { const pos = new THREE.Vector3(x * U, 0.05, 0.1); this.items.push(new Burst(this.scene, heavy ? 50 : 20, 0xb8a890, pos, { speed: 0.05, up: 0.02, grav: 0.0015, life: 0.6, size: 0.22 })); if (heavy) this.items.push(new Ring(this.scene, 0xd8c8b0, pos, { ground: true, life: 0.4, grow: 6 })); }
  puff(x, color) { const pos = new THREE.Vector3(x * U, 1.0, 0.1); this.items.push(new Burst(this.scene, 80, color, pos, { speed: 0.07, life: 0.5, size: 0.2, grav: 0 })); }
  clash(e) { const pos = new THREE.Vector3(e.x * U, e.y * U, 0.3); this.items.push(new Burst(this.scene, 90, e.color ?? 0xffffff, pos, { speed: 0.12, life: 0.5, size: 0.14 })); this.flashLight(pos, 0xffffff, 8); }
  finale(x, color) {
    const pos = new THREE.Vector3(x * U, 1.0, 0);
    for (let i = 0; i < 5; i++) this.items.push(new Ring(this.scene, color, pos.clone().setY(0.3 + i * 0.4), { life: 0.8 + i * 0.15, grow: 14 }));
    this.items.push(new Burst(this.scene, 600, color, pos, { speed: 0.2, life: 1.6, size: 0.18, grav: 0 }));
    this.items.push(new Burst(this.scene, 200, 0xffffff, pos, { speed: 0.08, life: 1.0, size: 0.3, grav: -0.001 }));
    const beam = new THREE.Mesh(new THREE.CylinderGeometry(0.5, 0.9, 30, 24, 1, true), new THREE.MeshBasicMaterial({ color, transparent: true, opacity: 0.7, blending: THREE.AdditiveBlending, depthWrite: false, side: THREE.DoubleSide, toneMapped: false }));
    beam.position.set(x * U, 15, 0); this.scene.add(beam);
    this.items.push({ update: (dt) => { beam.material.opacity -= dt * 0.35; beam.scale.x = beam.scale.z = 1 + (0.7 - beam.material.opacity) * 2; if (beam.material.opacity <= 0) { this.scene.remove(beam); return false; } return true; } });
    this.flashLight(pos, color, 30, 1.5);
  }
  exAura(f, color) { this.items.push(new Burst(this.scene, 40, color, new THREE.Vector3(f.x * U, 1.0, 0), { speed: 0.04, up: 0.03, life: 0.6, size: 0.2, grav: 0 })); }
  flashLight(pos, color, intensity, life = 0.18) {
    const l = new THREE.PointLight(color, intensity, 6, 2); l.position.copy(pos); this.scene.add(l);
    this.items.push({ update: (dt) => { life -= dt; l.intensity = Math.max(0, l.intensity - dt * intensity * 5); if (life <= 0) { this.scene.remove(l); l.dispose(); return false; } return true; } });
  }
  // Projectiles follow the simulation list; meshes are created and removed as needed.
  syncProjectiles(list, dt) {
    const seen = new Set();
    for (const p of list) {
      if (p.delay > 0) continue;
      seen.add(p.id);
      let v = this.proj.get(p.id);
      if (!v) { v = this.makeProjectile(p); this.proj.set(p.id, v); }
      v.g.position.set(p.x * U, p.y * U, 0.2);
      v.g.scale.x = Math.sign(p.vx) || 1;
      if (p.p.spinning) v.core.rotation.z -= dt * 20;
      v.t += dt;
      if (v.trail && v.t > 0.016) { v.t = 0; this.items.push(new Burst(this.scene, p.p.arc ? 3 : 4, p.p.arc ? 0xaaaaaa : p.p.color, v.g.position.clone(), { speed: 0.01, life: p.p.arc ? 0.5 : 0.25, size: p.p.arc ? 0.18 : 0.14, grav: -0.0005 })); }
    }
    for (const [id, v] of this.proj) if (!seen.has(id)) { this.scene.remove(v.g); this.proj.delete(id); if (v.light) v.light.dispose(); }
  }
  makeProjectile(p) {
    const g = new THREE.Group(), c = p.p.color, glow = new THREE.MeshBasicMaterial({ color: c, toneMapped: false });
    let core;
    if (p.p.beam) core = new THREE.Mesh(new THREE.CylinderGeometry(0.04, 0.09, p.w * U * 1.6, 10).rotateZ(Math.PI / 2), new THREE.MeshBasicMaterial({ color: 0xffffff, toneMapped: false }));
    else if (p.p.arc) { core = new THREE.Mesh(new THREE.CapsuleGeometry(0.035, 0.14, 4, 8).rotateZ(Math.PI / 2), new THREE.MeshStandardMaterial({ color: 0x9a9aa0, metalness: 0.8, roughness: 0.3 })); const fl = new THREE.Mesh(new THREE.SphereGeometry(0.05, 8, 6), glow); fl.position.x = -0.12; g.add(fl); }
    else if (p.p.spinning) { core = new THREE.Group(); core.add(new THREE.Mesh(new THREE.CylinderGeometry(0.015, 0.015, 0.6, 6), new THREE.MeshStandardMaterial({ color: 0x5a3a1a }))); const bl = new THREE.Mesh(new THREE.CylinderGeometry(0.16, 0.16, 0.02, 20, 1, false, 0, Math.PI).rotateX(Math.PI / 2), new THREE.MeshStandardMaterial({ color: 0xcfd6dc, metalness: 0.9, roughness: 0.2 })); bl.position.y = 0.25; core.add(bl); }
    else if (p.p.freeze) core = new THREE.Mesh(new THREE.OctahedronGeometry(0.2), new THREE.MeshPhysicalMaterial({ color: c, transmission: 0.6, roughness: 0.05, emissive: c, emissiveIntensity: 0.6 }));
    else core = new THREE.Mesh(new THREE.SphereGeometry(Math.min(p.w, p.h) * U * 0.6, 16, 12), new THREE.MeshBasicMaterial({ color: 0xffffff, toneMapped: false }));
    g.add(core);
    if (!p.p.arc && !p.p.spinning) { const halo = new THREE.Sprite(new THREE.SpriteMaterial({ map: SPRITE, color: c, blending: THREE.AdditiveBlending, depthWrite: false, toneMapped: false })); halo.scale.set(p.p.beam ? 1.9 : 0.9, p.p.beam ? 0.5 : 0.9, 1); g.add(halo); }
    let light = null;
    if (!p.group || p.id % 4 === 0) { light = new THREE.PointLight(c, 3, 4, 2); g.add(light); }
    this.scene.add(g);
    return { g, core, light, t: 0, trail: true };
  }
  update(dt) { this.items = this.items.filter((i) => i.update(dt)); }
  clear() { for (const i of this.items) { i.life = 0; i.update?.(0); } this.items = []; for (const [, v] of this.proj) this.scene.remove(v.g); this.proj.clear(); }
}
