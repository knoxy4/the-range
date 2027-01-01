#!/usr/bin/env node
// Checks the site's JavaScript port (site/solver.js) against the C++ solver's range card.
// Usage: node compare_js.js <path to test_ballistics binary>
'use strict';
const { execFileSync } = require('child_process');
const path = require('path');
const solver = require(path.join(__dirname, '..', '..', 'site', 'solver.js'));
const bin = process.argv[2];
if (!bin) { console.error('usage: node compare_js.js <test_ballistics binary>'); process.exit(2); }
const rows = execFileSync(bin, ['--card'], { encoding: 'utf8' }).trim().split('\n').slice(1).map((l) => l.split(',').map(Number));
// The C++ runs in single precision and the port in double, so they cannot agree to the last digit.
// Limits: 0.01 mil elevation and spin drift (a tenth of a scope click), 0.005 s time of flight (two and a half 2 ms steps).
const LIM = { elev: 0.01, tof: 0.005, spin: 0.01 };
let worst = { elev: 0, tof: 0, spin: 0 }, fails = 0;
console.log('range  angle   elev mil  C++ / JS         tof s  C++ / JS        spin mil  C++ / JS');
for (const [range, angle, elev, tof, spin] of rows) {
  const js = solver.solve(solver.LOADS.match, range, angle, 0, 100);
  const d = { elev: Math.abs(js.elev - elev), tof: Math.abs(js.tof - tof), spin: Math.abs(js.spinMils - spin) };
  for (const k of Object.keys(d)) { worst[k] = Math.max(worst[k], d[k]); }
  const bad = d.elev > LIM.elev || d.tof > LIM.tof || d.spin > LIM.spin;
  if (bad) fails++;
  console.log(`${String(range).padStart(5)}  ${angle.toFixed(0).padStart(5)}   ${elev.toFixed(4).padStart(8)} / ${js.elev.toFixed(4).padStart(8)}   ${tof.toFixed(4)} / ${js.tof.toFixed(4)}   ${spin.toFixed(4)} / ${js.spinMils.toFixed(4)}${bad ? '   FAIL' : ''}`);
}
console.log(`\nworst difference: elevation ${worst.elev.toFixed(5)} mil (limit ${LIM.elev}), time ${worst.tof.toFixed(5)} s (limit ${LIM.tof}), spin drift ${worst.spin.toFixed(5)} mil (limit ${LIM.spin})`);
console.log(`${rows.length} rows, ${fails} failed`);
process.exit(fails ? 1 : 0);
