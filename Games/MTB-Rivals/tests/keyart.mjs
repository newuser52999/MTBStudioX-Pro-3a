// Full-HD stills from real CPU fights; every 10th frame is kept to pick the best moment.
import { chromium } from 'playwright-core';
// Path to the built game; set CHROME to your Chrome/Edge executable if needed.
const GAME = new URL('../dist/index.html', import.meta.url).href;
import fs from 'fs';
const [,, a, b, st, secs = '30', out = 'art'] = process.argv;
fs.rmSync(`stills_${out}`, { recursive: true, force: true }); fs.mkdirSync(`stills_${out}`);
const br = await chromium.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
const p = await br.newPage({ viewport: { width: 1920, height: 1080 } });
await p.goto(`${GAME}?capture#movie-${a}-${b}-${st}`);
await p.waitForFunction(() => !!window.__tick, null, { timeout: 60000 });
for (let i = 0; i < +secs * 30; i++) {
  const over = await p.evaluate(() => { window.__tick(1 / 30); return !window.__game.match; });
  if (i % 10 === 0) await p.screenshot({ path: `stills_${out}/${String(i).padStart(5, '0')}.png` });
  if (over) break;
}
await br.close();
