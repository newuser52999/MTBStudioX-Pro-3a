// Camera framing test (node): both fighters stay inside the frame during super jumps.
import { cameraTarget } from '../src/render/view.js';
let fails = 0;
const fov = 26, aspect = 16 / 9, half = Math.tan((fov * Math.PI) / 360);
for (const [ya, yb, sep] of [[0, 0, 300], [500, 420, 200], [700, 650, 120], [800, 0, 500], [0, 900, 900]]) {
  const a = { x: -sep / 2, y: ya }, b = { x: sep / 2, y: yb };
  const c = cameraTarget(a, b, fov, aspect);
  const camY = c.y + 0.35; // view.frame lifts the camera 0.35 m above its target
  for (const f of [a, b]) for (const h of [f.y * 0.01, f.y * 0.01 + 1.95]) {
    const ndc = (h - camY) / (half * c.z);
    if (Math.abs(ndc) > 0.92) { fails++; console.log(`FAIL fighter at y=${f.y} point ${h.toFixed(2)} m outside frame (ndc ${ndc.toFixed(2)})`); }
  }
}
console.log(fails ? `${fails} framing failures` : 'PASS camera keeps both fighters in frame (5 cases)');
process.exit(fails ? 1 : 0);
