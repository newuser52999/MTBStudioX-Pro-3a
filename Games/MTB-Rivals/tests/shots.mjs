import { chromium } from 'playwright-core';
// Path to the built game; set CHROME to your Chrome/Edge executable if needed.
const GAME = new URL('../dist/index.html', import.meta.url).href;
const b = await chromium.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
const p = await b.newPage({ viewport: { width: 1280, height: 720 } });
const errors = [];
p.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
p.on('pageerror', (e) => errors.push('PAGEERROR ' + e.message));
await p.goto(GAME);
await p.waitForTimeout(9000);
await p.screenshot({ path: 'shots/01_title.png' });
const key = async (k, wait = 400) => { await p.keyboard.press(k); await p.waitForTimeout(wait); };
await key('Enter', 800); await p.screenshot({ path: 'shots/02_menu.png' });
await key('Enter', 1200); await p.screenshot({ path: 'shots/03_select.png' });
await key('Enter', 1000); await p.screenshot({ path: 'shots/04_ladder.png' });
await key('Enter', 5000); await p.screenshot({ path: 'shots/05_fight.png' });
// walk forward and attack for a few seconds
await p.keyboard.down('KeyD'); await p.waitForTimeout(1200); await p.keyboard.up('KeyD');
for (let i = 0; i < 6; i++) { await key('KeyU', 120); await key('KeyI', 160); }
await p.keyboard.down('KeyS'); await key('KeyI', 300); await p.keyboard.up('KeyS');
await p.waitForTimeout(300); await p.screenshot({ path: 'shots/06_combat.png' });
console.log('errors:', errors.slice(0, 10));
const st = await p.evaluate(() => { const m = window.__game?.match; if (!window.__game) return 'no game'; return m ? { phase: m.phase, hp: m.f.map((f) => f.health), state: m.f.map((f) => f.state), portraits: window.__game.portraits() } : null; });
console.log(JSON.stringify(st));
console.log('errors:', errors.slice(0, 10));
await b.close();
