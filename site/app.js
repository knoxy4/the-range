(function () {
  'use strict';
  const $ = (s) => document.querySelector(s);
  const S = window.RangeSolver;
  const INK = '#1c1b18', SOFT = '#5f5a50', HAIR = '#b9b2a2', RED = '#b0281c';
  const PLATES = [1000, 1200, 1500, 1800];

  const inRange = $('#inRange'), inRangeN = $('#inRangeN'), inWind = $('#inWind'), inWindN = $('#inWindN');
  const inLoad = $('#inLoad'), inHide = $('#inHide');
  const cv = $('#trajCanvas'), ctx = cv.getContext('2d');
  const ret = $('#reticle'), log = $('#shotLog'), fire = $('#fireBtn');
  const tbody = document.querySelector('#dopeCard tbody');
  let sol = null, busy = false, impact = null;

  const sgn = (n, d = 1) => (n >= 0 ? '+' : '−') + Math.abs(n).toFixed(d);
  const side = (m) => Math.abs(m) < 0.05 ? '0.0' : `${Math.abs(m).toFixed(1)} ${m > 0 ? 'L' : 'R'}`;
  const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
  const hideAngle = (r) => inHide.checked ? -Math.atan2(200, r) * 180 / Math.PI : 0;

  function pair(slider, box, lo, hi) {
    slider.addEventListener('input', () => { box.value = slider.value; compute(); });
    box.addEventListener('change', () => { const v = clamp(+box.value || 0, lo, hi); box.value = v; slider.value = v; compute(); });
  }

  function compute() {
    const range = +inRange.value, wind = +inWind.value, load = S.LOADS[inLoad.value];
    const angle = hideAngle(range);
    sol = S.solve(load, range, angle, wind);
    sol.range = range;
    $('#rdElev').textContent = `E ${sgn(sol.elev)}`;
    $('#rdClicks').textContent = `${Math.round(Math.abs(sol.elev) * 10)} clicks · ${angle.toFixed(1)}°`;
    $('#rdWind').textContent = side(sol.windHold);
    $('#rdSpin').textContent = `spin drift ${sol.spinMils.toFixed(2)} incl.`;
    $('#rdTof').textContent = `${sol.tof.toFixed(2)} s`;
    $('#rdSound').textContent = `you hear it at ${(sol.tof + range / S.SPEED_OF_SOUND).toFixed(1)} s`;
    $('#rdVel').textContent = `${Math.round(sol.vImpact)} m/s`;
    $('#rdEnergy').textContent = `${Math.round(sol.energy)} J${sol.supersonic ? '' : ' · subsonic'}`;
    impact = null;
    drawReticle(); drawPlot(); card(load, wind);
  }

  function card(load, wind) {
    $('#cardCap').textContent = `Dope card · ${load.name} · ${load.mv} m/s · G7 ${load.bc.toFixed(2)} · wind ${Math.abs(wind).toFixed(1)} m/s ${wind >= 0 ? 'L→R' : 'R→L'}${inHide.checked ? ' · from the hide' : ' · flat'}`;
    const sel = Math.round(+inRange.value / 100) * 100;
    let html = '';
    for (let r = 300; r <= 1800; r += 100) {
      const a = hideAngle(r), o = S.solve(load, r, a, wind);
      const cls = [PLATES.includes(r) ? 'plate-line' : '', r === sel ? 'sel' : ''].join(' ').trim();
      html += `<tr${cls ? ` class="${cls}"` : ''}><td>${r}</td><td>${a.toFixed(1)}</td><td>${o.elev.toFixed(1)}</td><td>${side(o.windHold)}</td><td>${o.tof.toFixed(2)}</td><td${o.supersonic ? '' : ' class="sub"'}>${Math.round(o.vImpact)}</td><td>${Math.round(o.energy)}</td></tr>`;
    }
    tbody.innerHTML = html;
  }

  function size() {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    cv.width = cv.clientWidth * dpr; cv.height = cv.clientHeight * dpr; ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }

  // Height above the line of sight, against distance along it.
  function drawPlot(upTo) {
    if (!sol) return;
    const w = cv.clientWidth, h = cv.clientHeight, L = 34, R = 10, T = 12, B = 24;
    ctx.clearRect(0, 0, w, h);
    const A = sol.angle, ca = Math.cos(A), sa = Math.sin(A);
    const pts = sol.path.map((p) => [p[0] * ca + p[2] * sa, -p[0] * sa + p[2] * ca, p[3] || 0]);
    let top = 0.1; pts.forEach((p) => { top = Math.max(top, p[1]); });
    const yMax = Math.ceil(top * 1.15);
    const X = (x) => L + (x / sol.range) * (w - L - R);
    const Y = (y) => h - B - (y / yMax) * (h - T - B);
    ctx.font = '11px "Plex Mono", monospace'; ctx.lineWidth = 1;
    // grid
    const xs = sol.range > 900 ? 200 : 100;
    ctx.strokeStyle = HAIR; ctx.fillStyle = SOFT; ctx.textAlign = 'center';
    for (let m = 0; m <= sol.range; m += xs) { ctx.beginPath(); ctx.moveTo(X(m) + .5, T); ctx.lineTo(X(m) + .5, h - B); ctx.stroke(); ctx.fillText(m, X(m), h - 8); }
    ctx.textAlign = 'right';
    const ys = yMax > 8 ? Math.ceil(yMax / 4) : yMax > 3 ? 1 : 0.5;
    for (let y = 0; y <= yMax; y += ys) { ctx.beginPath(); ctx.moveTo(L, Y(y) + .5); ctx.lineTo(w - R, Y(y) + .5); ctx.stroke(); ctx.fillText(y + (y ? '' : ' m'), L - 5, Y(y) + 4); }
    // line of sight
    ctx.strokeStyle = INK; ctx.beginPath(); ctx.moveTo(L, Y(0) + .5); ctx.lineTo(w - R, Y(0) + .5); ctx.stroke();
    // transonic
    for (let i = 2; i < sol.path.length; i++) {
      const a = sol.path[i - 1], b = sol.path[i];
      const v = Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) / Math.max(b[3] - a[3], 1e-6);
      if (v < S.SPEED_OF_SOUND) {
        const x = X(pts[i][0]); ctx.setLineDash([3, 3]); ctx.strokeStyle = RED;
        ctx.beginPath(); ctx.moveTo(x + .5, T); ctx.lineTo(x + .5, h - B); ctx.stroke(); ctx.setLineDash([]);
        ctx.fillStyle = RED; ctx.textAlign = 'left'; ctx.fillText('Mach 1', x + 4, T + 10);
        break;
      }
    }
    // path
    ctx.strokeStyle = INK; ctx.lineWidth = 2; ctx.beginPath();
    let head = null;
    for (const p of pts) {
      if (upTo !== undefined && p[2] > upTo) break;
      head ? ctx.lineTo(X(p[0]), Y(p[1])) : ctx.moveTo(X(p[0]), Y(p[1]));
      head = p;
    }
    ctx.stroke(); ctx.lineWidth = 1;
    if (upTo !== undefined && head) { ctx.fillStyle = RED; ctx.fillRect(X(head[0]) - 3, Y(head[1]) - 3, 6, 6); }
  }

  function drawReticle() {
    let s = `<g stroke="${INK}" fill="none" stroke-width=".07"><path d="M-12 0H12M0 -12V12"/>`;
    for (let i = -10; i <= 10; i++) {
      if (!i) continue;
      const l = i % 5 ? 0.3 : 0.6;
      s += `<path d="M${i} ${-l}V${l}M${-l} ${i}H${l}"/>`;
    }
    for (let i = -9.5; i <= 9.5; i += 1) s += `<path d="M${i} -.15V.15"/>`;
    s += '</g>';
    for (const i of [-10, -5, 5, 10]) s += `<text x="${i}" y="1.6" font-size=".85" fill="${SOFT}" text-anchor="middle" font-family="monospace">${Math.abs(i)}</text>`;
    const p = Math.min(4, 500 / sol.range);
    s += `<rect x="${-p / 2}" y="${-p / 2}" width="${p}" height="${p}" fill="none" stroke="${SOFT}" stroke-width=".08"/>`;
    const hx = clamp(-sol.windHold, -11, 11);
    s += `<circle cx="${hx}" cy="0" r=".6" fill="none" stroke="${RED}" stroke-width=".16"/>`;
    if (impact) s += `<path d="M${impact.x - .4} ${impact.y - .4}l.8 .8M${impact.x + .4} ${impact.y - .4}l-.8 .8" stroke="${RED}" stroke-width=".16"/>`;
    ret.innerHTML = s;
  }

  const gauss = () => { let u = 0; while (!u) u = Math.random(); return Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * Math.random()); };
  const say = (t, miss) => { const p = document.createElement('p'); if (miss) p.className = 'miss'; p.textContent = t; log.prepend(p); while (log.children.length > 4) log.lastChild.remove(); };

  fire.addEventListener('click', () => {
    if (busy || !sol) return;
    const s = sol;
    // You hold for the called wind. The real wind gusts, and you shake a little.
    const dx = s.windHold * gauss() * 0.15 + gauss() * 0.12;
    const dy = gauss() * 0.12;
    const half = 250 / s.range;
    const hit = Math.abs(dx) <= half && Math.abs(dy) <= half;
    busy = true; fire.disabled = true; fire.textContent = `${s.tof.toFixed(1)} s`;
    const t0 = performance.now();
    const step = (now) => {
      const t = (now - t0) / 1000;
      drawPlot(Math.min(t, s.tof));
      if (t < s.tof) { requestAnimationFrame(step); return; }
      impact = { x: dx, y: -dy }; drawReticle();
      if (hit) say(`Hit at ${s.range} m.`);
      else {
        const v = Math.abs(dy) > half ? (dy > 0 ? 'high' : 'low') : '';
        const hz = Math.abs(dx) > half ? (dx > 0 ? 'right' : 'left') : '';
        say(`Splash ${[v, hz].filter(Boolean).join(' ')}, ${Math.hypot(dx, dy).toFixed(1)} mil off.`, true);
      }
      setTimeout(() => { busy = false; fire.disabled = false; fire.textContent = 'Fire'; drawPlot(); }, Math.min(s.range / S.SPEED_OF_SOUND * 1000, 5000));
    };
    requestAnimationFrame(step);
  });

  pair(inRange, inRangeN, 100, 1800);
  pair(inWind, inWindN, -8, 8);
  inLoad.addEventListener('change', compute);
  inHide.addEventListener('change', compute);
  window.addEventListener('resize', () => { size(); drawPlot(); });
  size(); compute();
})();
