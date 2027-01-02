// Frame-rate cap on common screens: the frames per second drawn must be close to min(cap, refresh).
import { makePacer } from '../src/ui/pacer.js';
let fails = 0;
for (const hz of [60, 75, 120, 144, 165, 240, 360, 500]) for (const cap of [60, 120, 144, 165, 240, 360, 500, 0]) {
  const pace = makePacer(); let n = 0;
  for (let k = 0; k < hz * 10; k++) if (pace((k * 1000) / hz, cap)) n++;
  const got = n / 10, want = cap ? Math.min(cap, hz) : hz;
  if (Math.abs(got - want) > want * 0.03 + 1) { fails++; console.log(`FAIL ${hz} Hz screen, cap ${cap || 'MAX'}: ${got} fps, want ~${want}`); }
}
console.log(fails ? fails + ' failed' : 'PASS frame-rate cap hits its target on 60-500 Hz screens (64 cases)'); process.exit(fails ? 1 : 0);
