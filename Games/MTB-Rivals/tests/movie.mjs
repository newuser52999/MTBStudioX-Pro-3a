// Frame-exact capture of a CPU vs CPU fight for the trailer.
import { chromium } from 'playwright-core';
// Path to the built game; set CHROME to your Chrome/Edge executable if needed.
const GAME = new URL('../dist/index.html', import.meta.url).href;
import fs from 'fs';
const [,, a, b, st, secs = '20', out = 'movie'] = process.argv;
fs.rmSync(`frames_${out}`, { recursive: true, force: true }); fs.mkdirSync(`frames_${out}`);
const br = await chromium.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
const p = await br.newPage({ viewport: { width: 1280, height: 720 } });
p.on('pageerror', (e) => console.log('PAGEERROR', e.message));
await p.goto(`${GAME}?capture#movie-${a}-${b}-${st}`);
await p.waitForFunction(() => !!window.__tick, null, { timeout: 60000 });
const n = Math.round(+secs * 30);
for (let i = 0; i < n; i++) {
  const over = await p.evaluate(() => { window.__tick(1 / 30); return !window.__game.match; });
  await p.screenshot({ path: `frames_${out}/${String(i).padStart(5, '0')}.jpg`, type: 'jpeg', quality: 88 });
  if (over) break;
}
await br.close();
