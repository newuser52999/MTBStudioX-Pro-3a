// All sound is synthesised live (no sample files): hits, blocks, whooshes, projectiles, thunder,
// a per-theme music loop, and an announcer voice via the browser's speech engine.
const THEME_MUSIC = {
  temple: { bpm: 112, root: 50, scale: [0, 3, 5, 7, 10], lead: 'triangle' }, forest: { bpm: 96, root: 48, scale: [0, 2, 3, 7, 8], lead: 'sine' },
  city: { bpm: 138, root: 45, scale: [0, 3, 5, 6, 7, 10], lead: 'square' }, volcano: { bpm: 150, root: 40, scale: [0, 1, 5, 7, 8], lead: 'sawtooth' },
  ice: { bpm: 100, root: 52, scale: [0, 2, 5, 7, 9], lead: 'sine' }, harbor: { bpm: 120, root: 47, scale: [0, 2, 3, 5, 7, 10], lead: 'triangle' },
  desert: { bpm: 116, root: 49, scale: [0, 1, 4, 5, 7, 8], lead: 'sawtooth' }, factory: { bpm: 146, root: 41, scale: [0, 3, 6, 7, 10], lead: 'square' },
  arena: { bpm: 132, root: 46, scale: [0, 3, 5, 7, 8, 10], lead: 'sawtooth' }, void: { bpm: 90, root: 44, scale: [0, 1, 5, 6, 8], lead: 'sine' },
};
const midi = (n) => 440 * Math.pow(2, (n - 69) / 12);

export class Audio {
  constructor() { this.ctx = null; this.musicOn = true; this.sfxVol = 0.8; this.musicVol = 0.35; this.voice = true; }
  ensure() {
    if (this.ctx) { if (this.ctx.state === 'suspended') this.ctx.resume(); return true; }
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return false;
    const c = (this.ctx = new AC());
    this.comp = c.createDynamicsCompressor(); this.comp.threshold.value = -14; this.comp.ratio.value = 4; this.comp.connect(c.destination);
    this.sfx = c.createGain(); this.sfx.gain.value = this.sfxVol; this.sfx.connect(this.comp);
    this.music = c.createGain(); this.music.gain.value = this.musicVol; this.music.connect(this.comp);
    // shared noise buffer
    const len = c.sampleRate; const b = c.createBuffer(1, len, c.sampleRate); const d = b.getChannelData(0);
    for (let i = 0; i < len; i++) d[i] = Math.random() * 2 - 1;
    this.noiseBuf = b;
    // small room reverb for weight
    this.verb = c.createConvolver(); const ir = c.createBuffer(2, c.sampleRate * 1.2, c.sampleRate);
    for (let ch = 0; ch < 2; ch++) { const x = ir.getChannelData(ch); for (let i = 0; i < x.length; i++) x[i] = (Math.random() * 2 - 1) * Math.pow(1 - i / x.length, 3); }
    this.verb.buffer = ir; const vg = c.createGain(); vg.gain.value = 0.22; this.verb.connect(vg); vg.connect(this.comp);
    return true;
  }
  noise(dur, f0, f1, q, vol, type = 'bandpass', t = 0) {
    const c = this.ctx, s = c.createBufferSource(), fl = c.createBiquadFilter(), g = c.createGain(), now = c.currentTime + t;
    s.buffer = this.noiseBuf; fl.type = type; fl.Q.value = q; fl.frequency.setValueAtTime(f0, now); fl.frequency.exponentialRampToValueAtTime(Math.max(30, f1), now + dur);
    g.gain.setValueAtTime(vol, now); g.gain.exponentialRampToValueAtTime(0.001, now + dur);
    s.connect(fl); fl.connect(g); g.connect(this.sfx); g.connect(this.verb); s.start(now, Math.random() * 0.5); s.stop(now + dur + 0.05);
  }
  tone(type, f0, f1, dur, vol, t = 0, dest) {
    const c = this.ctx, o = c.createOscillator(), g = c.createGain(), now = c.currentTime + t;
    o.type = type; o.frequency.setValueAtTime(f0, now); o.frequency.exponentialRampToValueAtTime(Math.max(20, f1), now + dur);
    g.gain.setValueAtTime(vol, now); g.gain.exponentialRampToValueAtTime(0.001, now + dur);
    o.connect(g); g.connect(dest || this.sfx); o.start(now); o.stop(now + dur + 0.05);
  }
  play(name, o = {}) {
    if (!this.ensure()) return;
    switch (name) {
      case 'hit': {
        const h = o.heavy;
        this.tone('sine', h ? 140 : 190, 45, h ? 0.28 : 0.16, h ? 0.9 : 0.6);
        this.noise(h ? 0.22 : 0.12, h ? 2600 : 3800, 300, 0.8, h ? 0.9 : 0.6);
        if (h) this.noise(0.35, 900, 80, 0.5, 0.5, 'lowpass');
        break;
      }
      case 'block': this.tone('square', 1500, 700, 0.06, 0.18); this.noise(0.08, 6000, 2000, 2, 0.35, 'highpass'); break;
      case 'whoosh': this.noise(0.16, 700, 2600, 1.2, 0.25); break;
      case 'projectile': this.tone('sawtooth', 220, 880, 0.25, 0.22); this.noise(0.3, 1200, 4000, 3, 0.2); break;
      case 'missiles': for (let i = 0; i < (o.count || 8); i++) this.noise(0.18, 800, 3000, 2, 0.18, 'bandpass', i * 0.05); break;
      case 'teleport': this.tone('sine', 1200, 100, 0.3, 0.3); this.tone('sine', 300, 1600, 0.25, 0.2, 0.1); break;
      case 'freeze': this.tone('triangle', 2000, 3000, 0.4, 0.2); this.noise(0.4, 8000, 5000, 4, 0.2, 'highpass'); break;
      case 'land': this.tone('sine', 110, 40, 0.15, o.heavy ? 0.7 : 0.3); if (o.heavy) this.noise(0.3, 500, 60, 0.7, 0.5, 'lowpass'); break;
      case 'ko': this.tone('sine', 90, 30, 1.2, 1.0); this.noise(1.2, 400, 40, 0.5, 0.8, 'lowpass'); break;
      case 'thunder': this.noise(2.2, 300, 40, 0.4, 0.9, 'lowpass'); this.noise(0.3, 4000, 800, 0.6, 0.6); break;
      case 'rumble': this.noise(1.6, 120, 30, 0.5, 0.9, 'lowpass'); break;
      case 'crowd': this.noise(1.5, 1200, 700, 0.4, 0.35); break;
      case 'ui': this.tone('square', o.f || 660, (o.f || 660) * 1.5, 0.06, 0.12); break;
      case 'select': this.tone('square', 440, 880, 0.12, 0.2); this.tone('square', 660, 1320, 0.12, 0.15, 0.08); break;
      case 'cheat': [523, 659, 784, 1047].forEach((f, i) => this.tone('square', f, f, 0.12, 0.18, i * 0.09)); break;
      case 'finale': this.tone('sawtooth', 60, 30, 2.5, 0.6); this.noise(2.5, 200, 3000, 0.5, 0.5); [262, 330, 392, 523].forEach((f, i) => this.tone('triangle', f, f, 1.6, 0.15, i * 0.1)); break;
      case 'super': this.tone('sawtooth', 80, 800, o.ult ? 0.7 : 0.45, 0.35); this.noise(o.ult ? 0.8 : 0.5, 300, 6000, 0.7, 0.4); [392, 523, 659].forEach((f, i) => this.tone('square', f, f, 0.18, 0.12, 0.05 + i * 0.07)); break;
      case 'ex': this.tone('sawtooth', 300, 1200, 0.35, 0.25); break;
      default: break;
    }
  }
  say(text) {
    if (!this.voice || typeof speechSynthesis === 'undefined') return;
    try {
      const u = new SpeechSynthesisUtterance(text.replace('K.O.', 'K O'));
      u.pitch = 0.35; u.rate = 0.85; u.volume = 1;
      const v = speechSynthesis.getVoices().find((x) => /en(-|_)(GB|US|AU)/i.test(x.lang) && /male|daniel|david|george|fred/i.test(x.name));
      if (v) u.voice = v;
      speechSynthesis.cancel(); speechSynthesis.speak(u);
    } catch { /* speech not available */ }
  }
  // Music: a looping pattern (kick, snare, hats, bass, lead arpeggio) scheduled ahead of time.
  startMusic(theme, seed = 1) {
    this.stopMusic();
    if (!this.ensure() || !this.musicOn) return;
    const m = THEME_MUSIC[theme] || THEME_MUSIC.temple, c = this.ctx;
    let s = seed >>> 0 || 1; const rnd = () => { s ^= s << 13; s ^= s >>> 17; s ^= s << 5; return (s >>> 0) / 4294967296; };
    const steps = 16, beat = 60 / m.bpm / 4;
    const lead = Array.from({ length: 32 }, () => (rnd() < 0.55 ? m.scale[Math.floor(rnd() * m.scale.length)] + (rnd() < 0.3 ? 12 : 0) : null));
    const bass = Array.from({ length: 16 }, (_, i) => (i % 4 === 0 || rnd() < 0.25 ? m.scale[i % 8 === 0 ? 0 : Math.floor(rnd() * 3)] : null));
    let step = 0, next = c.currentTime + 0.1;
    const drum = (t, kind) => {
      if (kind === 'k') { this.tone('sine', 150, 40, 0.18, 0.7, t - c.currentTime, this.music); }
      else if (kind === 's') { const src = c.createBufferSource(), f = c.createBiquadFilter(), g = c.createGain(); src.buffer = this.noiseBuf; f.type = 'bandpass'; f.frequency.value = 1800; g.gain.setValueAtTime(0.35, t); g.gain.exponentialRampToValueAtTime(0.001, t + 0.15); src.connect(f); f.connect(g); g.connect(this.music); src.start(t, rnd() * 0.5); src.stop(t + 0.2); }
      else { const src = c.createBufferSource(), f = c.createBiquadFilter(), g = c.createGain(); src.buffer = this.noiseBuf; f.type = 'highpass'; f.frequency.value = 7000; g.gain.setValueAtTime(0.08, t); g.gain.exponentialRampToValueAtTime(0.001, t + 0.04); src.connect(f); f.connect(g); g.connect(this.music); src.start(t, rnd() * 0.5); src.stop(t + 0.06); }
    };
    const note = (t, n, type, dur, vol) => { const o = c.createOscillator(), g = c.createGain(), f = c.createBiquadFilter(); o.type = type; o.frequency.value = midi(n); f.type = 'lowpass'; f.frequency.value = type === 'sine' ? 4000 : 1800; g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(vol, t + 0.01); g.gain.exponentialRampToValueAtTime(0.001, t + dur); o.connect(f); f.connect(g); g.connect(this.music); o.start(t); o.stop(t + dur + 0.02); };
    this.timer = setInterval(() => {
      while (next < c.currentTime + 0.2) {
        const i = step % steps;
        if (i % 4 === 0) drum(next, 'k');
        if (i === 4 || i === 12) drum(next, 's');
        if (i % 2 === 0) drum(next, 'h');
        if (m.bpm > 125 && i === 10) drum(next, 'k');
        const b = bass[i]; if (b !== null) note(next, m.root + b - 12, 'sawtooth', beat * 1.8, 0.16);
        const l = lead[step % 32]; if (l !== null && step % 64 >= 16) note(next, m.root + 12 + l, m.lead, beat * 1.5, 0.07);
        next += beat; step++;
      }
    }, 50);
  }
  stopMusic() { if (this.timer) clearInterval(this.timer); this.timer = null; }
  setVolumes(sfx, music) { this.sfxVol = sfx; this.musicVol = music; if (this.ctx) { this.sfx.gain.value = sfx; this.music.gain.value = music; } }
}
