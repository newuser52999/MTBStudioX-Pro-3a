// Frame pacing for a frame-rate cap. Skipped display refreshes carry their time forward, so a 120 cap
// on a 144 Hz screen really draws ~120 frames a second (not 72). cap 0 = every refresh (MAX).
export function makePacer() {
  let due = -1;
  return (now, cap) => {
    if (!cap) { due = -1; return true; }
    const iv = 1000 / cap;
    if (due < 0 || now - due > iv * 2) due = now; // first frame, or after a stall: restart the schedule
    if (now + 0.5 < due) return false;            // too early for the next frame
    due += iv;
    return true;
  };
}
