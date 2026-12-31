// Port of Source/TheRange/OverwatchBallistics.cpp: point-mass G7, SI units, 2 ms step, Litz spin drift.
(function (root) {
  'use strict';
  const G7 = [[0,.1198],[.05,.1197],[.1,.1196],[.15,.1194],[.2,.1193],[.25,.1194],[.3,.1194],[.35,.1194],[.4,.1193],[.45,.1193],[.5,.1194],[.55,.1193],[.6,.1194],[.65,.1197],[.7,.1202],[.725,.1207],[.75,.1215],[.775,.1226],[.8,.1242],[.825,.1266],[.85,.1306],[.875,.1368],[.9,.1464],[.925,.166],[.95,.2054],[.975,.2993],[1,.3803],[1.025,.4015],[1.05,.4043],[1.075,.4034],[1.1,.4014],[1.125,.3987],[1.15,.3955],[1.2,.3884],[1.25,.381],[1.3,.3732],[1.35,.3657],[1.4,.358],[1.5,.344],[1.55,.3376],[1.6,.3315],[1.65,.326],[1.7,.3209],[1.75,.316],[1.8,.3117],[1.85,.3078],[1.9,.3042],[1.95,.301],[2,.298],[2.05,.2951],[2.1,.2922],[2.15,.2892],[2.2,.2864],[2.25,.2835],[2.3,.2807],[2.35,.2779],[2.4,.2752],[2.45,.2725],[2.5,.2697],[2.55,.267],[2.6,.2643],[2.65,.2615],[2.7,.2588],[2.75,.2561],[2.8,.2533],[2.85,.2506],[2.9,.2479],[2.95,.2451],[3,.2424]];
  function cd(m) {
    const n = G7.length;
    if (m <= G7[0][0]) return G7[0][1];
    if (m >= G7[n - 1][0]) return G7[n - 1][1];
    let lo = 0, hi = n - 1;
    while (hi - lo > 1) { const mid = (lo + hi) >> 1; if (G7[mid][0] <= m) lo = mid; else hi = mid; }
    const a = (m - G7[lo][0]) / (G7[hi][0] - G7[lo][0]);
    return G7[lo][1] + (G7[hi][1] - G7[lo][1]) * a;
  }
  const AIR = 1.05, VS = 336, DT = 0.002, G = 9.80665, BC_SI = 703.0696;
  const spinIn = (sg, t) => 1.25 * (sg + 1.2) * Math.pow(Math.max(t, 0), 1.83);

  // 2D in the vertical plane (x downrange, z up) plus lateral y. wind: crosswind m/s (+ = left to right).
  function integrate(load, dir, stop, wind, path) {
    const K = AIR * Math.PI / (8 * Math.max(load.bc, 0.05) * BC_SI);
    let px = 0, py = 0, pz = 0, vx = dir[0] * load.mv, vy = 0, vz = dir[1] * load.mv, t = 0, dPrev = 0, step = 0;
    if (path) path.push([0, 0, 0]);
    while (t < 12) {
      const rx = vx, ry = vy - (wind || 0), rz = vz;
      const s = Math.hypot(rx, ry, rz), a = K * cd(s / VS) * s;
      vx -= rx * a * DT; vy -= ry * a * DT; vz -= (rz * a + G) * DT;
      px += vx * DT; py += vy * DT; pz += vz * DT;
      t += DT; ++step;
      const d = spinIn(load.sg, t) * 0.0254; py += d - dPrev; dPrev = d;
      if (path && step % 10 === 0) path.push([px, py, pz, t]);
      if (stop(px, pz)) break;
    }
    return { x: px, y: py, z: pz, t, v: Math.hypot(vx, vy, vz), spin: dPrev };
  }
  function zeroAngle(load, zr) { const r = integrate(load, [1, 0], (x) => x >= zr); return Math.atan2(-r.z, zr); }

  function solve(load, range, angleDeg, wind, zero) {
    zero = zero || 100;
    const z0 = zeroAngle(load, zero), A = angleDeg * Math.PI / 180;
    const los = [Math.cos(A), Math.sin(A)], up = [-Math.sin(A), Math.cos(A)];
    const miss = (th, w, path) => {
      const dir = [los[0] * Math.cos(th) + up[0] * Math.sin(th), los[1] * Math.cos(th) + up[1] * Math.sin(th)];
      const r = integrate(load, dir, (x, z) => x * los[0] + z * los[1] >= range, w, path);
      r.miss = r.x * up[0] + r.z * up[1];
      return r;
    };
    let lo = 0, hi = 6 * Math.PI / 180;
    for (let i = 0; i < 40; i++) { const m = 0.5 * (lo + hi); if (miss(m, 0).miss < 0) lo = m; else hi = m; }
    const th = 0.5 * (lo + hi), path = [];
    const r = miss(th, wind, path);
    return {
      elev: (th - z0) * 1000,
      tof: r.t,
      vImpact: r.v,
      windHold: (r.y / range) * 1000,      // total lateral incl. spin drift, mils (+ = impact right)
      spinMils: (r.spin / range) * 1000,
      energy: 0.5 * (load.grains * 6.479891e-5) * r.v * r.v,
      supersonic: r.v > VS,
      path, angle: A
    };
  }
  const LOADS = {
    match: { name: '.338 Match 300 gr', grains: 300, mv: 820, bc: 0.40, sg: 1.8 },
    vld:   { name: '.338 Long Range 300 gr', grains: 300, mv: 800, bc: 0.44, sg: 1.8 },
    light: { name: '.338 Light 250 gr', grains: 250, mv: 895, bc: 0.34, sg: 2.0 },
    sub:   { name: '.338 Subsonic 300 gr', grains: 300, mv: 320, bc: 0.40, sg: 1.8 }
  };
  const api = { solve, LOADS, SPEED_OF_SOUND: VS };
  if (typeof module !== 'undefined') module.exports = api; else root.RangeSolver = api;
})(this);
