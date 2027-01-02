// Render/output resolution planning (node).
import { plan, RES, shadowSize, memoryBudget, bytesPerPixel } from '../src/render/resolution.js';
let fails = 0; const check = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } };
let p = plan('12k', '4k', 1920, 1080, 1, 16384, 2048 * 1024 * 1024);
check(p.render[0] === 11520 && p.render[1] === 6480 && p.output[0] === 3840 && p.mode === 'downscale' && p.ratio === 3, '12K -> 4K ' + JSON.stringify(p));
p = plan('12k', '1080p', 1920, 1080, 1, 16384, 2048 * 1024 * 1024);
check(p.output[0] === 1920 && p.ratio === 6, '12K -> 1080p');
p = plan('720p', '4k', 1920, 1080, 1, 16384);
check(p.mode === 'upscale' && p.render[0] === 1280 && p.output[0] === 3840, '720p -> 4K upscale');
p = plan('16k', 'screen', 1920, 1080, 2, 8192);
check(p.capped && p.render[0] === 8192 && p.output[0] === 3840, '16K capped by GPU, screen at dpr 2 ' + JSON.stringify(p));
p = plan('4k', 'screen', 800, 1200, 1, 16384, 2048 * 1024 * 1024);
check(p.render[1] === 5760 && p.output[0] === 800, 'portrait window keeps its shape');
// review 8: 16K on a GPU that reports 16384 max texture size must be capped by memory, not crash the tab
p = plan('16k', 'screen', 1920, 1080, 1, 16384, memoryBudget(8));
check(p.capped && p.render[0] * p.render[1] * bytesPerPixel(p.msaa) <= memoryBudget(8) && !p.msaa, '16K capped by memory budget: ' + JSON.stringify(p));
p = plan('1080p', 'screen', 1920, 1080, 1, 16384);
check(p.msaa && !p.capped, 'native 1080p keeps MSAA');
p = plan('12k', '4k', 1920, 1080, 1, 16384, memoryBudget(8));
check(p.render[0] === 11520 && !p.msaa, '12K -> 4K fits an 8 GB device without MSAA: ' + p.render[0]);
check(RES.map((r) => r.id).join() === '720p,1080p,2k,4k,6k,8k,10k,12k,16k', 'all presets present');
check(shadowSize(11520) === 8192 && shadowSize(1280) === 1024, 'shadow detail follows render res');
console.log(fails ? fails + ' failed' : 'PASS resolution planning (10 checks)'); process.exit(fails ? 1 : 0);
