import { chromium } from 'playwright-core';
// Path to the built game; set CHROME to your Chrome/Edge executable if needed.
const GAME = new URL('../dist/index.html', import.meta.url).href;
let br = await chromium.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
const errs = []; let fails = 0;
const ok = (c, m) => { console.log((c ? 'PASS ' : 'FAIL ') + m); if (!c) fails++; };
// desktop: HP during a fight must not pause
let p = await br.newPage({ viewport: { width: 1280, height: 720 } });
p.on('pageerror', (e) => errs.push(e.message));
await p.goto(GAME); await p.waitForFunction(() => window.__game, null, { timeout: 60000 });
for (const k of ['Enter', 'ArrowDown', 'Enter', 'Enter', 'Enter', 'Enter']) { await p.keyboard.press(k); await p.waitForTimeout(700); }
await p.waitForTimeout(3000);
for (let i = 0; i < 3; i++) { await p.keyboard.press('KeyI'); await p.waitForTimeout(300); }
ok(!(await p.evaluate(() => !!document.querySelector('.logo')?.textContent.includes('PAUSED'))), 'High Punch does not pause');
// art regression: a crouching model keeps both ankles above the floor (posed directly; checks both fighters in the current match)
const feet = await p.evaluate(() => {
  const v = window.__game.view, out = [];
  for (const m of v.models) { for (let i = 0; i < 40; i++) m.update({ state: 'crouch', t: 0, x: 0, y: 0, vx: 0, facing: 1, invuln: 0, meter: 0 }, 0.016); m.group.updateMatrixWorld(true); out.push(...[m.j.footR, m.j.footL].map((j) => j.matrixWorld.elements[13])); }
  return out;
});
ok(feet.every((y) => y > 0.04), 'crouch keeps feet on the floor: ankles at ' + feet.map((y) => y.toFixed(3)).join(', '));
await p.keyboard.press('Escape'); await p.waitForTimeout(500);
ok(await p.evaluate(() => !!document.querySelector('.logo')?.textContent.includes('PAUSED')), 'Esc pauses');
await p.keyboard.press('Escape'); await p.waitForTimeout(500);
ok(!(await p.evaluate(() => !!document.querySelector('.logo')?.textContent.includes('PAUSED'))), 'Esc again resumes');
await p.close();
// team battle: pick 4, fight, tag; exactly two fighters visible and the HUD name changes
p = await br.newPage({ viewport: { width: 1280, height: 720 } });
p.on('pageerror', (e) => errs.push(e.message));
await p.goto(GAME); await p.waitForFunction(() => window.__game, null, { timeout: 60000 });
for (const k of ['Enter', 'ArrowDown', 'ArrowDown', 'Enter', 'Enter', 'ArrowRight', 'Enter', 'Enter', 'ArrowLeft', 'Enter', 'Enter']) { await p.keyboard.press(k); await p.waitForTimeout(500); }
await p.waitForFunction(() => window.__game.match?.phase === 'fight', null, { timeout: 30000 });
const before = await p.evaluate(() => document.getElementById('n0').textContent);
await p.keyboard.down('KeyO'); await p.keyboard.down('KeyL'); await p.waitForTimeout(400); await p.keyboard.up('KeyO'); await p.keyboard.up('KeyL');
await p.waitForTimeout(800);
const t = await p.evaluate(() => { const g = window.__game; return { team: g.match.teamMode, name: document.getElementById('n0').textContent, visible: [...g.view.modelMap.values()].filter((m) => m.group.visible).length, partner: document.getElementById('pt0').style.display }; });
ok(t.team && t.partner === 'flex', 'team battle started with a partner bar');
ok(t.name !== before, 'tag swaps the active fighter: ' + before + ' -> ' + t.name);
ok(t.visible === 2, 'exactly two fighters visible: ' + t.visible);
await p.close();
// render/output resolution: 12K downscaled to 4K, 720p upscaled, settings survive a reload
p = await br.newPage({ viewport: { width: 1280, height: 720 } });
p.on('pageerror', (e) => errs.push(e.message));
await p.goto(GAME); await p.waitForFunction(() => window.__game, null, { timeout: 60000 });
await p.evaluate(() => localStorage.clear()); await p.reload(); await p.waitForFunction(() => window.__game, null, { timeout: 60000 });
const opt = await p.evaluate(() => [...document.querySelectorAll('.panel li')].map((l) => l.textContent.trim()).indexOf('OPTIONS'));
await p.keyboard.press('Enter'); await p.waitForTimeout(400);
const idx = await p.evaluate(() => [...document.querySelectorAll('.panel li')].map((l) => l.textContent.trim()).indexOf('OPTIONS'));
for (let k = 0; k < idx; k++) { await p.keyboard.press('ArrowDown'); await p.waitForTimeout(150); }
await p.keyboard.press('Enter'); await p.waitForTimeout(400);
const setRow = async (row, value) => {
  for (let t = 0; t < 12; t++) {
    const txt = await p.evaluate((r) => [...document.querySelectorAll('.panel li')].find((l) => l.textContent.startsWith(r))?.textContent, row);
    if (txt.includes(value)) return txt;
    await p.evaluate((r) => window.__game.testOpt(r), row);
  }
};
// software GPU in CI is slow, so the live check uses 4K -> 1080p; the 12K maths is in tests/resolution.test.js
await setRow('RENDER RES', '4K'); await setRow('OUTPUT RES', '1080p');
const g = await p.evaluate(() => ({ cw: document.querySelector('canvas').width, rw: window.__game.view.composer.renderTarget1.width, max: window.__game.view.plan, css: document.querySelector('canvas').clientWidth }));
ok(g.cw === 1920 && g.rw === 3840 && g.max.mode === 'downscale', `4K render downscaled to 1080p output: render ${g.rw}px (GPU cap ${g.max.capped}), output ${g.cw}px, shown at ${g.css}px`);
await setRow('RENDER RES', '720p');
const u = await p.evaluate(() => ({ cw: document.querySelector('canvas').width, rw: window.__game.view.composer.renderTarget1.width, mode: window.__game.view.plan.mode }));
ok(u.rw === 1280 && u.cw === 1920 && u.mode === 'upscale', `720p render upscaled to 1080p: ${u.rw} -> ${u.cw}`);
await p.waitForFunction(() => !JSON.parse(localStorage.getItem('mtbrivals')).resPending, null, { timeout: 60000 });
await p.reload(); await p.waitForFunction(() => window.__game, null, { timeout: 60000 }); await p.waitForTimeout(300);
ok(await p.evaluate(() => [document.querySelector('canvas').width, window.__game.view.composer.renderTarget1.width].join()) === '1920,1280', 'resolution settings kept after reload');
await p.evaluate(() => localStorage.clear());
await p.close();
// frame rate option and drawing between sim ticks
p = await br.newPage({ viewport: { width: 1280, height: 720 } });
p.on('pageerror', (e) => errs.push(e.message));
await p.goto(GAME); await p.waitForFunction(() => window.__game, null, { timeout: 60000 });
await p.evaluate(() => localStorage.clear()); await p.reload(); await p.waitForFunction(() => window.__game, null, { timeout: 60000 }); await p.waitForTimeout(500);
await p.evaluate(() => window.__game.testOpt('FRAME RATE'));
const fr = await p.evaluate(() => [...document.querySelectorAll('.panel li')].find((l) => l.textContent.startsWith('FRAME RATE'))?.textContent);
ok(/FRAME RATE\s*144 HZ/.test(fr), 'frame rate default 120 Hz, one step right = 144 Hz: ' + fr);
await p.evaluate(() => localStorage.clear());
await p.goto(GAME.replace(/\?.*$/, '') + '?capture#movie-brann-skitter-jade_steps-capture'); await p.waitForFunction(() => window.__tick && window.__game.view.models?.length, null, { timeout: 90000 });
const lp = await p.evaluate(() => { const g = window.__game; for (let k = 0; k < 2000; k++) { g.__tickDt(0.016); const f = g.match.f[0]; if (Math.abs(f.x - f.px) > 1 && g.view.alpha > 0.2 && g.view.alpha < 0.8) { const mx = g.view.models[0].group.position.x / 0.01; return { px: f.px, x: f.x, mx, a: g.view.alpha }; } } return null; });
ok(lp && Math.abs(lp.mx - (lp.px + (lp.x - lp.px) * lp.a)) < 0.01, 'fighter drawn between sim ticks: ' + JSON.stringify(lp));
await p.close();
// the software GPU used in tests slows down after many pages, so start a fresh browser here
await br.close(); br = await chromium.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
// review 8: a resolution that killed the tab before it drew is undone on the next start
p = await br.newPage({ viewport: { width: 1280, height: 720 } });
await p.goto(GAME, { waitUntil: 'domcontentloaded', timeout: 120000 }); await p.waitForFunction(() => window.__game, null, { timeout: 60000 });
await p.evaluate(() => localStorage.setItem('mtbrivals', JSON.stringify({ resPending: true, opts: { render: '16k', output: 'screen' } })));
await p.reload({ waitUntil: 'domcontentloaded', timeout: 120000 }); await p.waitForFunction(() => window.__game, null, { timeout: 60000 });
const rb = await p.evaluate(() => ({ w: window.__game.view.composer.renderTarget1.width, s: JSON.parse(localStorage.getItem('mtbrivals')) }));
ok(rb.w === 1920 && rb.s.opts.render === '1080p' && !rb.s.resPending, 'crashed 16K setting falls back to 1080p on the next start: ' + rb.w);
await p.evaluate(() => localStorage.clear()); await p.close();
// phone with touch: tap through title, menu, select
p = await br.newPage({ viewport: { width: 844, height: 390 }, hasTouch: true, isMobile: true });
p.on('pageerror', (e) => errs.push(e.message));
await p.goto(GAME); await p.waitForFunction(() => window.__game, null, { timeout: 60000 });
await p.tap('.titlebox'); await p.waitForTimeout(600);
ok(await p.evaluate(() => !!document.querySelector('.menu li')), 'tap passes the title');
await p.tap('.menu li'); await p.waitForTimeout(900);
ok(await p.evaluate(() => document.querySelectorAll('.cell').length === 40), 'tap opens character select');
const h = await p.evaluate(() => document.querySelector('.cell').getBoundingClientRect().height);
ok(h >= 40, 'portrait cells readable on phone: ' + Math.round(h) + 'px');
await p.screenshot({ path: 'shots/phone_select.png' });
for (let i = 0; i < 7; i++) { /* logo secret is on the main menu */ }
await p.goto(GAME + '#x'); await p.waitForTimeout(100);
ok(errs.length === 0, 'no page errors ' + errs.join(' | '));
await br.close(); process.exit(fails ? 1 : 0);
