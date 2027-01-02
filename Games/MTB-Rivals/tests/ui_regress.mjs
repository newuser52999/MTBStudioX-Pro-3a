import { chromium } from 'playwright-core';
// Path to the built game; set CHROME to your Chrome/Edge executable if needed.
const GAME = new URL('../dist/index.html', import.meta.url).href;
const br = await chromium.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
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
