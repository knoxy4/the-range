// Firing point for shoot.html. Flies every round with solver.js (the port of OverwatchBallistics.cpp).
(function () {
  'use strict';
  const $ = (s) => document.querySelector(s);
  const S = window.RangeSolver;
  const INK = '#1c1b18', SOFT = '#5f5a50', HAIR = '#b9b2a2', RED = '#b0281c', PAPER = '#f3efe5', STEEL = '#d8d2c3';
  const VIEW = 6.5;            // mils from the centre of the scope to its edge
  const PLATE = 0.5;           // m, square
  const HIDE = 200;            // m above the valley floor
  const HOLD_MAX = 5.5, DIAL_MAX = 30;

  const cv = $('#scope'), ctx = cv.getContext('2d');
  const strBtn = $('#strBtn'), copyBtn = $('#copyBtn'), sndBtn = $('#sndBtn');
  const log = $('#fpLog'), sendBtn = $('#sendBtn'), laseBtn = $('#laseBtn'), nextBtn = $('#nextBtn'), loadSel = $('#shLoad');
  const still = window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
  const r1 = (v) => Math.round(v * 10) / 10;
  const gauss = () => { let u = 0; while (!u) u = Math.random(); return Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * Math.random()); };
  const sgn = (n) => (n >= 0 ? '+' : '−') + Math.abs(n).toFixed(1);
  const angleFor = (r) => -Math.atan2(HIDE, r) * 180 / Math.PI;

  const STRING_PLATES = 5, STRING_ROUNDS = 3;
  const st = { str: null, range: 0, wind: 0, ranged: false, dial: 0, hx: 0, hy: 0, shots: 0, hits: 0, onPlate: 0, flight: null, marks: [], swing: 0 };
  let W = 0, H = 0, ppm = 1, streaks = [], last = 0;

  // The wind you see is the wind the round gets: a base value with a slow gust on top.
  const windNow = (t) => st.wind * (1 + 0.16 * Math.sin(t / 3.1 + st.ph) + 0.08 * Math.sin(t / 1.27 + 2 * st.ph));

  // ---- sound: off until asked for. The shot is heard at once, the strike only after it has walked back at the speed of sound. ----
  let ac = null, soundOn = false;
  function noise(dur, at, gain, freq) {
    const n = Math.floor(ac.sampleRate * dur), buf = ac.createBuffer(1, n, ac.sampleRate), d = buf.getChannelData(0);
    for (let i = 0; i < n; i++) d[i] = (Math.random() * 2 - 1) * Math.pow(1 - i / n, 3);
    const src = ac.createBufferSource(), f = ac.createBiquadFilter(), g = ac.createGain();
    src.buffer = buf; f.type = 'lowpass'; f.frequency.value = freq; g.gain.value = gain;
    src.connect(f); f.connect(g); g.connect(ac.destination); src.start(at);
  }
  function sndShot() { if (soundOn && ac) noise(0.35, ac.currentTime, 0.5, 1800); }
  function sndStrike(hit, range) {
    if (!soundOn || !ac) return;
    const at = ac.currentTime + range / S.SPEED_OF_SOUND, far = clamp(600 / range, 0.25, 1);
    if (!hit) { noise(0.25, at, 0.12 * far, 300); return; }
    for (const [hz, amp, dec] of [[1180, 0.14, 1.1], [1870, 0.08, 0.8], [2950, 0.04, 0.5]]) {
      const o = ac.createOscillator(), g = ac.createGain();
      o.type = 'sine'; o.frequency.value = hz;
      g.gain.setValueAtTime(amp * far, at); g.gain.exponentialRampToValueAtTime(0.0001, at + dec);
      o.connect(g); g.connect(ac.destination); o.start(at); o.stop(at + dec + 0.05);
    }
  }

  function say(text, miss) {
    const p = document.createElement('p');
    if (miss) p.className = 'miss';
    p.textContent = text; log.prepend(p);
    while (log.children.length > 5) log.lastChild.remove();
  }

  function readouts() {
    $('#rdRange').textContent = st.ranged ? `${st.range} m` : '?';
    $('#rdAngle').textContent = st.ranged ? `${Math.abs(angleFor(st.range)).toFixed(1)}° down` : 'not ranged';
    $('#rdDial').textContent = `E ${sgn(st.dial)}`;
    $('#rdClicks').textContent = `${Math.round(Math.abs(st.dial) * 10)} clicks`;
    const hx = r1(st.hx), hy = r1(st.hy);
    $('#rdHold').textContent = hx ? `${Math.abs(hx).toFixed(1)} ${hx < 0 ? 'L' : 'R'}` : '0.0';
    $('#rdHoldV').textContent = hy ? `${Math.abs(hy).toFixed(1)} ${hy > 0 ? 'high' : 'low'}` : (hx ? 'level' : 'centre');
    $('#rdShots').textContent = st.shots;
    $('#rdHits').textContent = `${st.hits} hit${st.hits === 1 ? '' : 's'}`;
  }

  function card() {
    const load = S.LOADS[loadSel.value];
    $('#fpCap').textContent = `Dope card · ${load.name} · ${load.mv} m/s · G7 ${load.bc.toFixed(2)} · zero 100 m · from the hide`;
    const near = st.ranged ? Math.round(st.range / 100) * 100 : 0;
    let html = '';
    for (let r = 500; r <= 1500; r += 100) {
      const a = angleFor(r), o0 = S.solve(load, r, a, 0), o1 = S.solve(load, r, a, 1);
      html += `<tr${r === near ? ' class="sel"' : ''}><td>${r}</td><td>${o0.elev.toFixed(1)}</td><td>${(o1.windHold - o0.windHold).toFixed(2)}</td><td>${o0.spinMils.toFixed(2)} R</td><td>${o0.tof.toFixed(2)}</td></tr>`;
    }
    $('#fpCard tbody').innerHTML = html;
  }

  function newPlate(first, spec) {
    st.range = spec ? spec.range : 500 + Math.floor(Math.random() * 1001);
    st.wind = spec ? spec.wind : (Math.random() < 0.5 ? -1 : 1) * (0.6 + Math.random() * 4.4);
    st.ph = Math.random() * 6.28;
    st.ranged = false; st.hx = 0; st.hy = 0; st.onPlate = 0; st.marks = []; st.flight = null; st.swing = 0;
    sendBtn.disabled = false; sendBtn.textContent = 'Send it';
    if (spec) say(`Plate ${st.str.i + 1} of ${STRING_PLATES} is up. ${STRING_ROUNDS} rounds.`);
    else if (!first) say('New plate. Range and wind unknown.');
    readouts(); card();
  }

  function send() {
    if (st.flight || sendBtn.disabled) return;
    const load = S.LOADS[loadSel.value], t = performance.now() / 1000;
    const wind = windNow(t), sol = S.solve(load, st.range, angleFor(st.range), wind);
    // Where it lands, in mils from the plate centre (x right, y up): the hold, plus what the dial got wrong, plus drift.
    const ix = st.hx + sol.windHold + gauss() * 0.04;
    const iy = st.hy + (st.dial - sol.elev) + gauss() * 0.04;
    const half = (PLATE / 2) / st.range * 1000;
    st.shots++;
    st.flight = { t0: t, tof: sol.tof, ix, iy, ax: st.hx, ay: st.hy, hit: Math.abs(ix) <= half && Math.abs(iy) <= half, arc: clamp(st.dial * 0.3, 0.4, 3.5) };
    sendBtn.disabled = true;
    sndShot();
    readouts();
  }

  // ---- the string: five plates, near to far, three rounds each, one wind that shifts a little between plates ----
  const mmss = (s) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;
  function stringUI() {
    const on = !!st.str;
    strBtn.textContent = on ? 'Abandon string' : 'Five-plate string';
    nextBtn.disabled = on; loadSel.disabled = on;
  }
  function startString() {
    const base = (Math.random() < 0.5 ? -1 : 1) * (1 + Math.random() * 3.5), plates = [];
    for (let i = 0; i < STRING_PLATES; i++) plates.push({ range: 500 + i * 200 + Math.floor(Math.random() * 200), wind: base * (0.75 + Math.random() * 0.5), rounds: 0, hit: false });
    st.str = { i: 0, plates, t0: performance.now(), load: S.LOADS[loadSel.value].name };
    st.shots = 0; st.hits = 0;
    $('#fpResult').hidden = true;
    stringUI(); newPlate(false, plates[0]);
  }
  function endString(done) {
    const s = st.str; st.str = null; stringUI();
    if (!done) { say('String abandoned.'); newPlate(false); return; }
    const secs = (performance.now() - s.t0) / 1000;
    const hit = s.plates.filter((p) => p.hit).length, rounds = s.plates.reduce((a, p) => a + p.rounds, 0);
    const first = s.plates.filter((p) => p.hit && p.rounds === 1).length;
    const lines = [`THE RANGE · five-plate string · ${s.load}`];
    s.plates.forEach((p, i) => {
      const marks = '○'.repeat(p.hit ? p.rounds - 1 : p.rounds) + (p.hit ? '●' : '');
      lines.push(`${i + 1}  ${String(p.range).padStart(4)} m  ${marks.padEnd(STRING_ROUNDS)}  ${p.hit ? `hit, round ${p.rounds}` : 'missed'}`);
    });
    lines.push(`${hit}/${STRING_PLATES} plates · ${rounds} rounds · ${first} first-round · ${mmss(secs)}`);
    lines.push('knoxy4.github.io/the-range/shoot.html');
    $('#fpResultText').textContent = lines.join('\n');
    $('#fpResult').hidden = false; copyBtn.textContent = 'Copy as text';
    say(`String done: ${hit} of ${STRING_PLATES} plates with ${rounds} rounds in ${mmss(secs)}.`);
    newPlate(true);
  }
  function stringShot(f) {
    const s = st.str, p = s.plates[s.i];
    p.rounds++; if (f.hit) p.hit = true;
    if (!f.hit && p.rounds < STRING_ROUNDS) return;
    if (!f.hit) say(`Plate ${s.i + 1} stands. Moving on.`, true);
    sendBtn.disabled = true;
    setTimeout(() => {
      if (st.str !== s) return;
      s.i++;
      if (s.i >= STRING_PLATES) endString(true); else newPlate(false, s.plates[s.i]);
    }, 1400);
  }

  function land(f) {
    st.marks.push({ x: f.ix, y: f.iy, hit: f.hit, t: performance.now() / 1000 });
    if (st.marks.length > 6) st.marks.shift();
    if (f.hit) {
      st.hits++; st.onPlate++; st.swing = 1;
      say(`Shot ${st.shots}: hit at ${st.range} m after ${f.tof.toFixed(2)} s. The ring gets back to you ${(st.range / S.SPEED_OF_SOUND).toFixed(1)} s later.`);
    } else if (Math.hypot(f.ix - f.ax, f.iy - f.ay) > VIEW * 1.6) {
      say(`Shot ${st.shots}: no splash seen. Nowhere near. Check the dial against the card.`, true);
    } else {
      const half = (PLATE / 2) / st.range * 1000;
      const v = Math.abs(f.iy) > half ? (f.iy > 0 ? 'high' : 'low') : '';
      const h = Math.abs(f.ix) > half ? (f.ix > 0 ? 'right' : 'left') : '';
      say(`Shot ${st.shots}: splash ${[v, h].filter(Boolean).join(' and ')}. Measure it on the reticle and correct.`, true);
    }
    st.flight = null; sendBtn.disabled = false; sendBtn.textContent = 'Send it';
    sndStrike(f.hit, st.range);
    if (st.str) stringShot(f);
    readouts();
  }

  // ---- drawing. Scope coordinates are mils from the reticle centre, x right, y up. ----
  function size() {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    W = cv.clientWidth; H = cv.clientHeight || W;
    cv.width = Math.round(W * dpr); cv.height = Math.round(H * dpr);
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ppm = (W / 2) / VIEW;
    streaks = [];
    for (let i = 0; i < 46; i++) streaks.push({ x: (Math.random() * 2 - 1) * VIEW, y: Math.random(), s: 0.6 + Math.random() * 0.8 });
  }
  const X = (m) => W / 2 + m * ppm, Y = (m) => H / 2 - m * ppm;

  function drawWorld(t, dt) {
    const ox = -st.hx, oy = -st.hy;                 // plate centre in scope mils
    const m = 1000 / st.range;                       // mils per metre at the plate
    const half = PLATE / 2 * m, ground = oy - (1.2 * m);
    const w = windNow(t);
    // ground line and a little hatch
    ctx.strokeStyle = HAIR; ctx.lineWidth = 1; ctx.beginPath();
    ctx.moveTo(0, Y(ground) + .5); ctx.lineTo(W, Y(ground) + .5); ctx.stroke();
    ctx.beginPath();
    for (let i = -14; i <= 14; i++) { const gx = X(ox + i * 1.1 + 0.3); ctx.moveTo(gx, Y(ground) + 4); ctx.lineTo(gx - 5, Y(ground) + 10); }
    ctx.stroke();
    // far ridge
    ctx.beginPath();
    for (let i = -20; i <= 20; i++) { const rx = ox + i * 0.8, ry = oy + 2.6 + 0.5 * Math.sin(i * 0.9) + 0.25 * Math.sin(i * 2.3); i === -20 ? ctx.moveTo(X(rx), Y(ry)) : ctx.lineTo(X(rx), Y(ry)); }
    ctx.stroke();
    // post and plate
    ctx.strokeStyle = INK; ctx.lineWidth = Math.max(1, 0.06 * m * ppm);
    ctx.beginPath(); ctx.moveTo(X(ox), Y(ground)); ctx.lineTo(X(ox), Y(oy + half + 0.15 * m)); ctx.stroke();
    const sw = st.swing * Math.sin(t * 18) * 0.12 * half;
    ctx.fillStyle = STEEL; ctx.lineWidth = 1.5;
    ctx.fillRect(X(ox - half) + sw * ppm, Y(oy + half), 2 * half * ppm, 2 * half * ppm);
    ctx.strokeRect(X(ox - half) + sw * ppm, Y(oy + half), 2 * half * ppm, 2 * half * ppm);
    st.swing = Math.max(0, st.swing - dt * 0.6);
    // flag: 3 m pole, 4 m left of the plate. Lifts ~9 degrees per m/s, streams downwind.
    const px = ox - 4 * m, top = ground + 3 * m, len = 1.3 * m;
    ctx.lineWidth = Math.max(1, 0.05 * m * ppm);
    ctx.beginPath(); ctx.moveTo(X(px), Y(ground)); ctx.lineTo(X(px), Y(top)); ctx.stroke();
    const lift = clamp(Math.abs(w) * 9, 0, 88) * Math.PI / 180, dir = w >= 0 ? 1 : -1;
    const flut = still ? 0 : 0.07 * Math.sin(t * (4 + Math.abs(w)));
    const a = lift + flut, ex = px + dir * Math.sin(a) * len, ey = top - Math.cos(a) * len;
    const fw = 0.45 * m;
    ctx.fillStyle = RED; ctx.beginPath();
    ctx.moveTo(X(px), Y(top)); ctx.lineTo(X(ex), Y(ey));
    ctx.lineTo(X(ex - dir * Math.cos(a) * fw), Y(ey - Math.sin(a) * fw)); ctx.lineTo(X(px), Y(top - fw));
    ctx.closePath(); ctx.fill();
    // mirage: short streaks that rise straight up in still air and lie over and run with the wind.
    const tilt = Math.atan2(w, 1.6), band = 3.2;
    ctx.strokeStyle = SOFT; ctx.lineWidth = 1; ctx.globalAlpha = 0.55; ctx.beginPath();
    for (const p of streaks) {
      if (!still) {
        p.x += Math.sin(tilt) * (0.5 + Math.abs(w) * 0.55) * p.s * dt;
        p.y += Math.cos(tilt) * 0.5 * p.s * dt / band;
        if (p.y > 1) { p.y -= 1; p.x = (Math.random() * 2 - 1) * VIEW; }
        if (p.x > VIEW) p.x -= 2 * VIEW; else if (p.x < -VIEW) p.x += 2 * VIEW;
      }
      const sx = X(p.x), sy = Y(ground + p.y * band), l = 9 * p.s, wob = still ? 0 : 1.5 * Math.sin(t * 7 + p.x * 3);
      ctx.moveTo(sx, sy); ctx.quadraticCurveTo(sx + Math.sin(tilt) * l * 0.5 + wob, sy - Math.cos(tilt) * l * 0.5, sx + Math.sin(tilt) * l, sy - Math.cos(tilt) * l);
    }
    ctx.stroke(); ctx.globalAlpha = 1;
    // earlier strikes
    for (const k of st.marks) {
      const kx = X(ox + k.x), ky = Y(oy + k.y), age = t - k.t;
      if (!still && age < 0.9) {
        // the strike itself: dust kicked up and carried downwind on a miss, a flash off the steel on a hit
        const u = age / 0.9;
        ctx.globalAlpha = 1 - u; ctx.strokeStyle = k.hit ? INK : SOFT; ctx.lineWidth = k.hit ? 2 : 1.5;
        ctx.beginPath();
        if (k.hit) ctx.arc(kx, ky, 3 + u * 16, 0, 6.3);
        else for (let j = -2; j <= 2; j++) { const a = j * 0.35 + Math.sign(w) * 0.25; ctx.moveTo(kx, ky); ctx.lineTo(kx + Math.sin(a) * (6 + 22 * u), ky - Math.cos(a) * (6 + 22 * u)); }
        ctx.stroke(); ctx.globalAlpha = 1;
      }
      if (k.hit) { ctx.fillStyle = INK; ctx.beginPath(); ctx.arc(kx, ky, Math.max(1.5, 0.03 * m * ppm), 0, 6.3); ctx.fill(); }
      else { ctx.strokeStyle = RED; ctx.lineWidth = 1.5; ctx.beginPath(); ctx.moveTo(kx - 4, ky - 4); ctx.lineTo(kx + 4, ky + 4); ctx.moveTo(kx + 4, ky - 4); ctx.lineTo(kx - 4, ky + 4); ctx.stroke(); }
    }
    // the round on its way: trace climbs over the line of sight and falls in
    const f = st.flight;
    if (f) {
      const u = clamp((t - f.t0) / f.tof, 0, 1);
      const bx = ox + f.ax + (f.ix - f.ax) * u * u, by = oy + f.ay + (f.iy - f.ay) * u + Math.sin(Math.PI * u) * f.arc;
      ctx.fillStyle = RED; ctx.beginPath(); ctx.arc(X(bx), Y(by), Math.max(1.2, 4 * (1 - u)), 0, 6.3); ctx.fill();
    }
  }

  function drawReticle() {
    ctx.strokeStyle = INK; ctx.fillStyle = SOFT; ctx.lineWidth = 1;
    ctx.beginPath();
    const gap = 0.12;
    ctx.moveTo(X(-VIEW), Y(0) + .5); ctx.lineTo(X(-gap), Y(0) + .5); ctx.moveTo(X(gap), Y(0) + .5); ctx.lineTo(X(VIEW), Y(0) + .5);
    ctx.moveTo(X(0) + .5, Y(VIEW)); ctx.lineTo(X(0) + .5, Y(gap)); ctx.moveTo(X(0) + .5, Y(-gap)); ctx.lineTo(X(0) + .5, Y(-VIEW));
    for (let i = -12; i <= 12; i++) {
      if (!i) continue;
      const v = i / 2, l = i % 2 ? 0.12 : (i % 10 ? 0.25 : 0.45);
      ctx.moveTo(Math.round(X(v)) + .5, Y(l)); ctx.lineTo(Math.round(X(v)) + .5, Y(-l));
      ctx.moveTo(X(-l), Math.round(Y(v)) + .5); ctx.lineTo(X(l), Math.round(Y(v)) + .5);
    }
    ctx.stroke();
    ctx.fillStyle = INK; ctx.fillRect(X(0) - 1, Y(0) - 1, 2, 2);
    ctx.fillStyle = SOFT; ctx.font = `${Math.max(9, Math.min(12, W / 40))}px "Plex Mono", monospace`; ctx.textAlign = 'center';
    for (const i of [-4, -2, 2, 4]) { ctx.fillText(Math.abs(i), X(i), Y(-0.75)); ctx.fillText(Math.abs(i), X(0.8), Y(i) + 4); }
  }

  function frame(now) {
    const t = now / 1000, dt = Math.min(0.05, t - last); last = t;
    ctx.fillStyle = PAPER; ctx.fillRect(0, 0, W, H);
    ctx.save(); ctx.beginPath(); ctx.arc(W / 2, H / 2, W / 2 - 1, 0, 6.3); ctx.clip();
    drawWorld(t, dt); drawReticle();
    ctx.restore();
    const f = st.flight;
    if (f) {
      const left = f.tof - (t - f.t0);
      if (left <= 0) land(f); else sendBtn.textContent = `${left.toFixed(1)} s`;
    }
    requestAnimationFrame(frame);
  }

  // ---- input ----
  function setHold(x, y) { st.hx = clamp(x, -HOLD_MAX, HOLD_MAX); st.hy = clamp(y, -HOLD_MAX, HOLD_MAX); readouts(); }
  function dial(d) { st.dial = clamp(Math.round((st.dial + d) * 10) / 10, 0, DIAL_MAX); readouts(); }

  let drag = null;
  cv.addEventListener('pointerdown', (e) => { drag = { x: e.clientX, y: e.clientY, hx: st.hx, hy: st.hy }; cv.setPointerCapture(e.pointerId); });
  cv.addEventListener('pointermove', (e) => {
    if (!drag) return;
    // Drag the picture: the plate follows the finger under a fixed reticle. Half speed for fine control.
    setHold(drag.hx - (e.clientX - drag.x) / ppm * 0.5, drag.hy + (e.clientY - drag.y) / ppm * 0.5);
  });
  const drop = () => { drag = null; };
  cv.addEventListener('pointerup', drop); cv.addEventListener('pointercancel', drop);

  document.querySelectorAll('[data-dial]').forEach((b) => b.addEventListener('click', () => dial(+b.dataset.dial)));
  document.querySelectorAll('[data-hold]').forEach((b) => b.addEventListener('click', () => { const [x, y] = b.dataset.hold.split(',').map(Number); setHold(r1(st.hx + x), r1(st.hy + y)); }));
  $('#holdZero').addEventListener('click', () => setHold(0, 0));
  laseBtn.addEventListener('click', () => {
    if (!st.ranged) { st.ranged = true; say(`Ranged: ${st.range} m, ${Math.abs(angleFor(st.range)).toFixed(1)}° down. Plate is ${(PLATE / st.range * 1000).toFixed(2)} mil wide.`); }
    readouts(); card();
  });
  sendBtn.addEventListener('click', send);
  nextBtn.addEventListener('click', () => { if (!st.str) newPlate(false); });
  strBtn.addEventListener('click', () => { if (st.str) endString(false); else startString(); });
  sndBtn.addEventListener('click', () => {
    soundOn = !soundOn;
    if (soundOn && !ac) { const AC = window.AudioContext || window.webkitAudioContext; if (AC) ac = new AC(); else soundOn = false; }
    if (soundOn && ac.state === 'suspended') ac.resume();
    sndBtn.textContent = soundOn ? 'Sound on' : 'Sound off'; sndBtn.setAttribute('aria-pressed', soundOn);
  });
  copyBtn.addEventListener('click', () => {
    const text = $('#fpResultText').textContent;
    const done = () => { copyBtn.textContent = 'Copied'; };
    const manual = () => { const r = document.createRange(); r.selectNodeContents($('#fpResultText')); const sel = getSelection(); sel.removeAllRanges(); sel.addRange(r); copyBtn.textContent = 'Selected, now copy'; };
    if (navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(text).then(done, manual); else manual();
  });
  loadSel.addEventListener('change', () => { card(); say(`Load: ${S.LOADS[loadSel.value].name}. New card.`); });
  window.addEventListener('keydown', (e) => {
    if (e.target && /^(SELECT|INPUT|BUTTON|A)$/.test(e.target.tagName) && (e.key === ' ' || e.key === 'Enter' || e.target.tagName === 'SELECT')) return;
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    const k = e.key;
    if (k === 'ArrowLeft') setHold(r1(st.hx - 0.1), st.hy);
    else if (k === 'ArrowRight') setHold(r1(st.hx + 0.1), st.hy);
    else if (k === 'ArrowUp') setHold(st.hx, r1(st.hy + 0.1));
    else if (k === 'ArrowDown') setHold(st.hx, r1(st.hy - 0.1));
    else if (k === 'w' || k === 'W') dial(0.1);
    else if (k === 's' || k === 'S') dial(-0.1);
    else if (k === ' ' || k === 'Enter') send();
    else if (k === 'r' || k === 'R') laseBtn.click();
    else return;
    e.preventDefault();
  });
  window.addEventListener('resize', size);

  // test hook: lets a headless check read the truth and compare it with what the page shows
  window.__range = { st, windNow, angleFor };

  size(); newPlate(true);
  say('Plate is up. Range it, dial, read the wind, hold, send.');
  requestAnimationFrame(frame);
})();
