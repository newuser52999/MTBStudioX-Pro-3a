// Game view: renderer with bloom, a tracking camera, fighters, stage, effects, and event handling.
import * as THREE from 'three';
import { EffectComposer } from 'three/examples/jsm/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/examples/jsm/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/examples/jsm/postprocessing/UnrealBloomPass.js';
import { OutputPass } from 'three/examples/jsm/postprocessing/OutputPass.js';
import { FighterModel } from './fighterModel.js';
import { StageView } from './stageView.js';
import { Fx } from './fx.js';
import { plan, gpuMaxWidth, shadowSize, makeResampler, memoryBudget } from './resolution.js';
import { setDetail, detailForWidth } from './anatomy.js';

const U = 0.01;

// Camera target that frames both fighters horizontally AND vertically (super jumps, air combos).
export function cameraTarget(a, b, fov, aspect) {
  const sep = Math.abs(a.x - b.x) * U;
  const top = Math.max(a.y, b.y) * U + 2.1, bottom = Math.min(a.y, b.y) * U;
  let z = Math.max(6.2, Math.min(12.5, 4.6 + sep * 0.95));
  const half = Math.tan((fov * Math.PI) / 360);
  z = Math.max(z, Math.min(36, ((top - bottom) / 2 + 0.6) / (half * 0.78))); // pull back until the highest fighter fits
  const y = Math.max(1.25, (top + bottom) / 2 - 0.15);
  return { x: (a.x + b.x) / 2 * U, y, z };
}

export class GameView {
  constructor(canvas, res = { render: '1080p', output: 'screen' }) {
    this.res = { ...res };
    this.renderer = new THREE.WebGLRenderer({ canvas, antialias: true, powerPreference: 'high-performance' });
    this.renderer.setPixelRatio(1);
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping; this.renderer.toneMappingExposure = 1.25;
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.shadowMap.enabled = true; this.renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    this.scene = new THREE.Scene();
    this.camera = new THREE.PerspectiveCamera(26, 16 / 9, 0.1, 2000);
    // The scene is drawn into an off-screen target at the render resolution, then resampled to the output size.
    this.target = new THREE.WebGLRenderTarget(16, 16, { type: THREE.HalfFloatType, samples: 4 });
    this.composer = new EffectComposer(this.renderer, this.target);
    this.composer.renderToScreen = false;
    this.composer.addPass(new RenderPass(this.scene, this.camera));
    this.bloom = new UnrealBloomPass(new THREE.Vector2(512, 512), 0.55, 0.5, 0.82);
    this.composer.addPass(this.bloom);
    this.composer.addPass(new OutputPass());
    this.resampler = makeResampler();
    this.cam = { x: 0, y: 1.3, z: 9, shake: 0, zoomPunch: 0, focus: null };
    canvas.addEventListener('webglcontextlost', (e) => { e.preventDefault(); this.onContextLost?.(); });
    addEventListener('resize', () => this.resize()); this.resize();
  }
  // res = { render: '720p'…'16k', output: 'screen' | '1080p'…'16k' }
  setResolution(res) { this.res = { ...this.res, ...res }; this.resize(); if (this.stage) this.stage.setShadowSize(shadowSize(this.plan.render[0])); }
  resize() {
    const w = innerWidth || 1280, h = innerHeight || 720;
    const gl = this.renderer.getContext();
    this.plan = plan(this.res.render, this.res.output, w, h, devicePixelRatio || 1, gpuMaxWidth(gl, w / h), memoryBudget(navigator.deviceMemory || 4));
    const samples = this.plan.msaa ? 4 : 0;
    if (this.composer.renderTarget1.samples !== samples) { this.composer.renderTarget1.samples = samples; this.composer.renderTarget2.samples = samples; this.composer.renderTarget1.dispose(); this.composer.renderTarget2.dispose(); }
    const [rw, rh] = this.plan.render, [ow, oh] = this.plan.output;
    this.renderer.setSize(ow, oh, false); // canvas backing store = output resolution; CSS keeps it window-sized
    this.composer.setPixelRatio(1); this.composer.setSize(rw, rh);
    this.camera.aspect = w / h; this.camera.updateProjectionMatrix();
    this.resampler.mat.uniforms.srcSize.value.set(rw, rh); this.resampler.mat.uniforms.ratio.value = this.plan.ratio;
  }
  present() {
    this.composer.render();
    const r = this.resampler; r.mat.uniforms.src.value = this.composer.readBuffer.texture;
    this.renderer.setRenderTarget(null); this.renderer.setViewport(0, 0, this.plan.output[0], this.plan.output[1]);
    this.renderer.render(r.scene, r.camera);
  }
  clear() {
    if (this.stage) this.stage.dispose();
    if (this.fx) this.fx.clear();
    for (const m of this.modelMap?.values() || this.models || []) this.scene.remove(m.group);
    this.scene.fog = null; this.stage = null; this.models = []; this.ghosts = [];
  }
  startMatch(match, opts = {}) {
    this.clear();
    this.match = match; this.opts = opts;
    this.stage = new StageView(this.scene, match.stage, { dark: match.cheats.darkStage, shadow: shadowSize(this.plan.render[0]) });
    // One model per fighter (four in a tag-team match); only the two active fighters are shown.
    setDetail(detailForWidth(this.plan.render[0])); // more triangles when the image is rendered larger
    const all = match.team ? match.team.flat() : match.f;
    this.modelMap = new Map(all.map((f) => [f, new FighterModel(f.data, { bigHead: match.cheats.bigHeads })]));
    for (const m of this.modelMap.values()) this.scene.add(m.group);
    this.models = match.f.map((f) => this.modelMap.get(f));
    this.fx = new Fx(this.scene);
    this.ghosts = match.cheats.shadowTrails && !match.team ? this.models.map((m, i) => this.makeGhosts(match.f[i].data)) : [];
    this.cam.x = 0; this.cam.z = 9;
    return this.stage.layerCount;
  }
  makeGhosts(data) {
    const list = [];
    for (let i = 0; i < 4; i++) {
      const g = new FighterModel(data);
      g.group.traverse((o) => { if (o.isMesh) { o.material = o.material.clone(); o.material.transparent = true; o.material.opacity = 0.32 - i * 0.07; o.material.emissive = new THREE.Color(data.look.glow); o.material.emissiveIntensity = 0.8; o.castShadow = false; } });
      this.scene.add(g.group); list.push({ model: g, hist: [] });
    }
    return list;
  }
  // Handle simulation events: effects, camera, sound, HUD.
  onEvents(events, audio, hud) {
    const m = this.match;
    for (const e of events) {
      switch (e.type) {
        case 'hit': this.fx.hit(e, e.heavy); audio.play('hit', { heavy: e.heavy }); this.cam.shake = Math.max(this.cam.shake, e.heavy ? 0.09 : 0.04); if (e.heavy) this.cam.zoomPunch = 0.35; hud.combo(e.side, e.combo); break;
        case 'block': this.fx.block(e); audio.play('block'); break;
        case 'projectile': audio.play(e.count > 1 ? 'missiles' : 'projectile', { count: e.count }); break;
        case 'special': audio.play('whoosh'); break;
        case 'teleport': this.fx.puff(e.x, m.f[e.side].data.look.glow); audio.play('teleport'); break;
        case 'freeze': audio.play('freeze'); break;
        case 'clash': this.fx.clash(e); audio.play('hit', { heavy: true }); break;
        case 'counter': this.fx.hit(e, true); audio.play('hit', { heavy: true }); hud.flashText('COUNTER', e.side === 0 ? 1 : 0); break;
        case 'ex': this.fx.exAura(m.f[e.side], m.f[e.side].data.look.glow); audio.play('ex'); hud.flashText('SURGE', e.side); break;
        case 'land': this.fx.dust(e.x, e.heavy); audio.play('land', { heavy: e.heavy }); if (e.heavy) this.cam.shake = Math.max(this.cam.shake, 0.05); break;
        case 'throwEscape': audio.play('block'); hud.flashText('ESCAPE', 0.5); break;
        case 'ko': audio.play('ko'); this.cam.shake = 0.2; this.slowmo = 0.9; break;
        case 'announce': hud.announce(e.text, e.delay); if (!e.delay) audio.say(e.text); else setTimeout(() => audio.say(e.text), e.delay * 10); break;
        case 'stageEvent': this.stage.event(e.name, { thunder: () => audio.play('thunder'), rumble: () => audio.play('rumble'), crowd: () => audio.play('crowd') }); hud.stageEvent(e.name); break;
        case 'finale': { const v = m.f[1 - e.side]; this.finaleT = 0; this.cam.focus = v; setTimeout(() => { this.fx.finale(v.x, e.color); audio.play('finale'); this.cam.shake = 0.35; this.finaleHide = v.side; }, 900); break; }
        case 'superFlash': this.superDim = e.ult ? 1.2 : 0.9; this.cam.focus = m.f[e.side]; this.focusT = e.ult ? 0.55 : 0.4; this.fx.exAura(m.f[e.side], e.color); this.fx.flashLight(new THREE.Vector3(m.f[e.side].x * U, 1.2, 0.5), e.color, 12, 0.5); audio.play('super', { ult: e.ult }); hud.flashText(e.ult ? 'ULTIMATE' : 'SUPER', e.side); break;
        case 'ultimate': this.cam.focus = m.f[1 - e.side]; this.focusT = 2.0; this.fx.exAura(m.f[1 - e.side], e.color); this.fx.hit({ x: e.x, y: 120, color: e.color }, true); audio.play('finale'); break; // no white-out
        case 'ultimateEnd': this.cam.focus = null; break;
        case 'tag': this.fx.puff(m.f[e.side].x, m.f[e.side].data.look.glow); audio.play('whoosh'); hud.flashText(e.name + ' IN', e.side); hud.setup(m); break;
        case 'superJump': this.fx.dust(m.f[e.side].x, true); audio.play('whoosh'); break;
        case 'airDash': audio.play('whoosh'); break;
        case 'pushblock': this.fx.block({ x: e.x, y: 110 }); audio.play('block'); hud.flashText('PUSH', e.side); break;
        case 'roundStart': this.finaleHide = null; this.cam.focus = null; for (const g of this.models) g.group.visible = true; break;
        default: break;
      }
    }
  }
  frame(dt) {
    const m = this.match; if (!m) return;
    this.models = m.f.map((f) => this.modelMap.get(f));
    for (const [f, mdl] of this.modelMap) if (!m.f.includes(f)) mdl.group.visible = false;
    for (let i = 0; i < 2; i++) {
      const f = m.f[i], model = this.models[i];
      const k = this.alpha ?? 1, lerp = (p, c) => (p === undefined || Math.abs(c - p) > 200 ? c : p + (c - p) * k); // no smoothing across teleports/tags
      model.update(f, dt, { charged: f.meter >= 1000, ix: lerp(f.px, f.x), iy: lerp(f.py, f.y) });
      if (this.finaleHide === i) { model.group.scale.multiplyScalar(0.92); model.group.position.y += 0.02; if (model.group.scale.x < 0.02) model.group.visible = false; }
      else model.group.scale.setScalar(1);
      const gh = this.ghosts[i];
      if (gh) {
        const snap = { pos: model.group.position.clone(), rot: model.group.rotation.y, pose: JSON.parse(JSON.stringify(model.pose)) };
        gh.forEach((g, k) => { g.hist.unshift(snap); g.hist.length = 6 + k * 3; const s = g.hist[g.hist.length - 1] || snap; g.model.group.position.copy(s.pos); g.model.group.rotation.y = s.rot; for (const n in s.pose) { const r = s.pose[n]; g.model.j[n].rotation.set(r[0], r[1], ['root', 'hips', 'spine', 'chest', 'neck', 'head'].includes(n) ? -r[2] : r[2]); } g.model.j.root.position.y = model.j.root.position.y; });
      }
    }
    this.fx.syncProjectiles(m.projectiles, dt); this.fx.update(dt);
    // camera: frame both fighters, widen as they separate, clamp to the stage
    const [a, b] = m.f, sep = Math.abs(a.x - b.x) * U;
    const k = this.alpha ?? 1, ip = (f) => ({ x: f.px === undefined ? f.x : f.px + (f.x - f.px) * k, y: f.py === undefined ? f.y : f.py + (f.y - f.py) * k });
    let { x: tx, y: ty, z: tz } = cameraTarget(ip(a), ip(b), this.camera.fov, this.camera.aspect);
    if (this.cam.focus && m.phase === 'matchEnd' && m.phaseT > 60) this.cam.focus = m.winner; // show the winner's victory
    if (this.focusT > 0) { this.focusT -= dt; if (this.focusT <= 0 && !m.cine && m.phase === 'fight') this.cam.focus = null; }
    if (this.superDim > 0) { this.superDim = Math.max(0, this.superDim - dt * 1.6); this.renderer.toneMappingExposure = 1.25 * (1 - Math.min(0.65, this.superDim * 0.6)); }
    if (this.cam.focus) { tx = this.cam.focus.x * U; tz = 5.2; ty = 1.2; }
    const halfView = Math.tan(THREE.MathUtils.degToRad(this.camera.fov / 2)) * tz * this.camera.aspect;
    const lim = m.half * U - halfView + 0.2;
    tx = Math.max(-lim, Math.min(lim, tx));
    const c = this.cam;
    c.x += (tx - c.x) * Math.min(1, dt * 6); c.z += (tz - c.z) * Math.min(1, dt * 3); c.y += (ty - c.y) * Math.min(1, dt * 4);
    c.zoomPunch *= Math.pow(0.02, dt);
    const shakeAmt = (c.shake + (this.stage.shake || 0) * 0.2);
    c.shake *= Math.pow(0.004, dt); this.stage.shake *= Math.pow(0.05, dt);
    const sx = (Math.random() - 0.5) * shakeAmt, sy = (Math.random() - 0.5) * shakeAmt;
    this.camera.position.set(c.x + sx, c.y + 0.35 + sy, c.z - c.zoomPunch);
    this.camera.lookAt(c.x + sx * 0.5, c.y, 0);
    this.stage.sun.position.set(c.x - 4, 10, 8); this.stage.sun.target.position.set(c.x, 0, 0);
    this.stage.update(dt, c.x);
    this.present();
  }
  // Small renders for menus: a portrait of a fighter (data URL).
  static portraits(list, size = 160) {
    const r = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true, alpha: true });
    r.setSize(size, size); r.outputColorSpace = THREE.SRGBColorSpace; r.toneMapping = THREE.ACESFilmicToneMapping;
    const scene = new THREE.Scene(), cam = new THREE.PerspectiveCamera(30, 1, 0.1, 50);
    scene.add(new THREE.HemisphereLight(0xffffff, 0x202030, 1.4));
    const key = new THREE.DirectionalLight(0xffffff, 2.4); key.position.set(3, 4, 5); scene.add(key);
    const out = {};
    for (const d of list) {
      const m = new FighterModel(d);
      const rim = new THREE.DirectionalLight(d.look.glow, 3); rim.position.set(-3, 2, -3); scene.add(rim);
      m.update({ state: 'portrait', t: 0, x: 0, y: 0, vx: 0, facing: 1, invuln: 0 }, 0.016);
      for (let i = 0; i < 20; i++) m.update({ state: 'portrait', t: 0, x: 0, y: 0, vx: 0, facing: 1, invuln: 0 }, 0.016);
      m.group.rotation.y = -0.6;
      scene.add(m.group);
      const hy = 1.55 * d.look.h;
      cam.position.set(0.9, hy + 0.05, 1.5); cam.lookAt(0, hy - 0.08, 0);
      r.render(scene, cam);
      out[d.id] = r.domElement.toDataURL('image/png');
      scene.remove(m.group); scene.remove(rim);
    }
    r.dispose();
    return out;
  }
}
