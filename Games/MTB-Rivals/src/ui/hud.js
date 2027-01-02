// In-fight HUD: health bars with damage trails, round medals, timer, surge meters, combos, announcer.
export class Hud {
  constructor(root) {
    this.el = document.createElement('div'); this.el.id = 'hud'; root.appendChild(this.el);
    this.el.innerHTML = `
      <div class="bars">
        ${[0, 1].map((i) => `<div class="side s${i}"><div class="name" id="n${i}"></div>
          <div class="bar"><div class="trail" id="tr${i}"></div><div class="hp" id="hp${i}"></div></div>
          <div class="partner" id="pt${i}"><span></span><i><em></em></i></div><div class="meta"><div class="wins" id="w${i}"></div><div class="meter"><div id="m${i}"></div><span class="seg"></span><span class="seg s2"></span></div><b class="lv" id="lv${i}">0</b></div></div>`).join('<div class="timer" id="timer">99</div>')}
      </div>
      <div class="combo c0" id="c0"></div><div class="combo c1" id="c1"></div>
      <div class="announce" id="ann"></div><div class="event" id="evt"></div><div class="flash" id="flashText"></div>`;
    this.$ = (id) => this.el.querySelector('#' + id);
    this.trail = [1, 1]; this.comboT = [0, 0];
  }
  show(on) { this.el.style.display = on ? 'block' : 'none'; }
  setup(m) { for (let i = 0; i < 2; i++) { this.$('n' + i).textContent = m.f[i].data.name; this.$('pt' + i).style.display = m.teamMode ? 'flex' : 'none'; } this.trail = [1, 1]; }
  update(m, dt) {
    for (let i = 0; i < 2; i++) {
      const f = m.f[i], k = Math.max(0, f.health / f.maxHealth);
      this.$('hp' + i).style.transform = `scaleX(${k})`;
      if (this.trail[i] > k) this.trail[i] = Math.max(k, this.trail[i] - dt * (f.state === 'hitstun' || f.state === 'juggle' ? 0.05 : 0.6)); else this.trail[i] = k;
      this.$('tr' + i).style.transform = `scaleX(${this.trail[i]})`;
      this.$('hp' + i).classList.toggle('low', k < 0.25);
      this.$('w' + i).innerHTML = Array.from({ length: m.roundsToWin }, (_, r) => `<i class="${r < f.wins ? 'on' : ''}"></i>`).join('');
      if (m.teamMode) { const pf = m.partner(i), el = this.$('pt' + i); el.querySelector('span').textContent = pf.data.name + (pf.health <= 0 ? ' · KO' : ''); el.querySelector('em').style.transform = `scaleX(${Math.max(0, pf.health / pf.maxHealth)})`; }
      const mt = this.$('m' + i); mt.style.transform = `scaleX(${f.meter / 3000})`; mt.classList.toggle('ready', f.meter >= 1000);
      this.$('lv' + i).textContent = Math.floor(f.meter / 1000);
      if ((this.comboT[i] -= dt) <= 0) this.$('c' + i).classList.remove('on');
    }
    const secs = Math.max(0, Math.ceil(m.timer / 100));
    this.$('timer').textContent = m.cheats.noTimer || m.training ? '∞' : secs;
    this.$('timer').classList.toggle('low', secs <= 10 && !m.cheats.noTimer);
  }
  combo(defSide, hits) {
    if (hits < 2) return;
    const side = 1 - defSide, el = this.$('c' + side);
    el.innerHTML = `<b>${hits}</b> HITS`; el.classList.remove('on'); void el.offsetWidth; el.classList.add('on');
    this.comboT[side] = 1.6;
  }
  announce(text, delay = 0) {
    setTimeout(() => { const a = this.$('ann'); a.textContent = text; a.classList.remove('on'); void a.offsetWidth; a.classList.add('on'); }, delay * 10);
  }
  flashText(text, side) { const el = this.$('flashText'); el.textContent = text; el.style.left = side === 0 ? '22%' : side === 1 ? '78%' : '50%'; el.classList.remove('on'); void el.offsetWidth; el.classList.add('on'); }
  stageEvent(name) {
    const label = name.replace(/([A-Z])/g, ' $1').toUpperCase();
    const el = this.$('evt'); el.textContent = label; el.classList.remove('on'); void el.offsetWidth; el.classList.add('on');
  }
}
