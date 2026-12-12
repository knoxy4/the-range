(function () {
  'use strict';
  const $ = (s) => document.querySelector(s);
  const reduce = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  // Nav goes solid once you scroll off the hero.
  const nav = $('#nav');
  const onScroll = () => nav.classList.toggle('is-solid', window.scrollY > 40);
  window.addEventListener('scroll', onScroll, { passive: true }); onScroll();

  // Hero: a magnified scope picture that follows the pointer.
  const hero = $('.hero'), scope = $('#heroScope'), read = $('#scopeRead');
  const ticks = $('#heroTicks');
  if (ticks) {
    let t = '';
    for (let i = -9; i <= 9; i++) {
      if (!i) continue;
      const p = 100 + i * 10, l = i % 5 ? 3 : 6;
      t += `<path d="M${p} ${100 - l}v${l * 2}M${100 - l} ${p}h${l * 2}"/>`;
    }
    ticks.innerHTML = t;
  }
  if (hero && scope && window.matchMedia('(hover: hover)').matches) {
    const ZOOM = 2.6, IW = 1376, IH = 768, R = 130;
    let raf = 0, mx = 0, my = 0;
    const paint = () => {
      raf = 0;
      const w = hero.clientWidth, h = hero.clientHeight;
      const cover = Math.max(w / IW, h / IH);           // matches background-size: cover
      const bw = IW * cover, bh = IH * cover;
      const ox = (w - bw) * 0.6, oy = (h - bh) * 0.4;  // matches background-position: 60% 40%
      const ix = mx - ox, iy = my - oy;                 // pointer in the covered image
      scope.style.transform = `translate(${mx - R}px, ${my - R}px)`;
      scope.style.backgroundSize = `${bw * ZOOM}px ${bh * ZOOM}px`;
      scope.style.backgroundPosition = `${R - ix * ZOOM}px ${R - iy * ZOOM}px`;
      const rng = Math.round(300 + Math.max(0, 1 - my / (h * 0.75)) * 1500);
      read.textContent = `RNG ${String(rng).padStart(4, '0')} M`;
    };
    hero.addEventListener('pointermove', (e) => {
      const r = hero.getBoundingClientRect(); mx = e.clientX - r.left; my = e.clientY - r.top;
      if (!raf) raf = requestAnimationFrame(paint);
    });
  }

  // Radio net: the calls of one shot, typed out on a loop.
  const radio = $('#radioLine');
  const calls = [
    'SPOTTER: plate, 1213 m, minus 9 degrees.',
    'SPOTTER: wind left to right, three and a half.',
    'SNIPER: up 11.9. Holding 1.6 left.',
    'SNIPER: send it.',
    'SPOTTER: ...splash. Low left. Come up two-tenths.',
    'SNIPER: up 12.1. Same hold.',
    'SPOTTER: send it.',
    'SPOTTER: ...impact. Good hit. Steel is ringing.'
  ];
  if (radio && !reduce) {
    let ci = 0;
    const type = () => {
      const s = calls[ci]; let k = 0;
      radio.textContent = '';
      const iv = setInterval(() => {
        radio.textContent = s.slice(0, ++k);
        if (k >= s.length) { clearInterval(iv); ci = (ci + 1) % calls.length; setTimeout(type, 2400); }
      }, 28);
    };
    setTimeout(type, 1500);
  }

  // Scroll reveal.
  const io = 'IntersectionObserver' in window ? new IntersectionObserver((es) => es.forEach((e) => {
    if (e.isIntersecting) { e.target.classList.add('is-in'); io.unobserve(e.target); }
  }), { threshold: 0.15 }) : null;
  document.querySelectorAll('.reveal').forEach((el) => io ? io.observe(el) : el.classList.add('is-in'));

  // ---------- Solver ----------
  const S = window.RangeSolver;
  const inRange = $('#inRange'), inWind = $('#inWind'), inLoad = $('#inLoad'), inHide = $('#inHide');
  const cv = $('#trajCanvas'), ctx = cv.getContext('2d');
  const ret = $('#reticle'), log = $('#shotLog'), fire = $('#fireBtn');
  let sol = null, flight = null, lastImpact = null;

  const fmt = (n, d = 1) => (n >= 0 ? '+' : '') + n.toFixed(d);
  const side = (m) => Math.abs(m) < 0.05 ? '0.0' : `${Math.abs(m).toFixed(1)} ${m > 0 ? 'L' : 'R'}`;

  function compute() {
    const range = +inRange.value, wind = +inWind.value, load = S.LOADS[inLoad.value];
    const angle = inHide.checked ? -Math.atan2(200, range) * 180 / Math.PI : 0;
    sol = S.solve(load, range, angle, wind);
    sol.range = range; sol.wind = wind; sol.load = load; sol.angleDeg = angle;
    $('#outRange').textContent = `${range} m`;
    $('#outWind').textContent = Math.abs(wind) < 0.05 ? 'calm' : `${Math.abs(wind).toFixed(1)} m/s ${wind > 0 ? 'L→R' : 'R→L'}`;
    $('#rdElev').textContent = `E ${fmt(sol.elev)}`;
    $('#rdClicks').textContent = `${Math.round(Math.abs(sol.elev) * 10)} clicks ${sol.elev >= 0 ? 'up' : 'down'}${inHide.checked ? ` · ${angle.toFixed(1)}°` : ''}`;
    $('#rdWind').textContent = side(sol.windHold);
    $('#rdSpin').textContent = `incl. spin drift ${sol.spinMils.toFixed(2)}`;
    $('#rdTof').textContent = `${sol.tof.toFixed(2)} s`;
    $('#rdSound').textContent = `impact heard at ${(sol.tof + range / S.SPEED_OF_SOUND).toFixed(1)} s`;
    $('#rdVel').textContent = `${Math.round(sol.vImpact)} m/s`;
    $('#rdEnergy').textContent = `${Math.round(sol.energy)} J · ${sol.supersonic ? 'supersonic' : 'subsonic'}`;
    lastImpact = null;
    drawReticle();
    if (!flight) drawTraj();
  }

  function sizeCanvas() {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = cv.clientWidth, h = cv.clientHeight;
    cv.width = w * dpr; cv.height = h * dpr; ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }

  // Side view, in the line-of-sight frame: x along the sight line, y height above it (exaggerated).
  function drawTraj(progressT) {
    if (!sol) return;
    const w = cv.clientWidth, h = cv.clientHeight, padL = 46, padR = 46, padT = 26, padB = 34;
    ctx.clearRect(0, 0, w, h);
    const A = sol.angle, ca = Math.cos(A), sa = Math.sin(A);
    const pts = sol.path.map((p) => [p[0] * ca + p[2] * sa, -p[0] * sa + p[2] * ca, p[3] || 0]);
    let maxY = 0.05; pts.forEach((p) => { if (p[1] > maxY) maxY = p[1]; });
    const X = (x) => padL + (x / sol.range) * (w - padL - padR);
    const Y = (y) => h - padB - (y / (maxY * 1.25)) * (h - padT - padB);

    // grid
    ctx.font = '11px "Plex Mono", monospace'; ctx.textAlign = 'center';
    const stepM = sol.range > 900 ? 200 : 100;
    for (let m = 0; m <= sol.range; m += stepM) {
      ctx.strokeStyle = 'rgba(217,165,91,.07)'; ctx.beginPath(); ctx.moveTo(X(m), padT); ctx.lineTo(X(m), h - padB); ctx.stroke();
      ctx.fillStyle = '#6b624f'; ctx.fillText(m + '', X(m), h - 12);
    }
    // line of sight
    ctx.setLineDash([4, 6]); ctx.strokeStyle = 'rgba(236,228,212,.3)';
    ctx.beginPath(); ctx.moveTo(X(0), Y(0)); ctx.lineTo(X(sol.range), Y(0)); ctx.stroke(); ctx.setLineDash([]);
    ctx.textAlign = 'left'; ctx.fillStyle = '#7d735f'; ctx.fillText('LINE OF SIGHT', X(0) + 14, Y(0) - 8);
    ctx.textAlign = 'right'; ctx.fillText(`APEX ${maxY.toFixed(1)} m ABOVE`, w - padR, padT - 8);

    // transonic marker
    let tx = -1;
    for (let i = 1; i < sol.path.length; i++) {
      const a = sol.path[i - 1], b = sol.path[i];
      const v = Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) / Math.max((b[3] || 0) - (a[3] || 0), 1e-6);
      if (i > 1 && v < S.SPEED_OF_SOUND) { tx = pts[i][0]; break; }
    }
    if (tx > 0 && tx < sol.range) {
      ctx.strokeStyle = 'rgba(255,106,26,.35)'; ctx.beginPath(); ctx.moveTo(X(tx), padT); ctx.lineTo(X(tx), h - padB); ctx.stroke();
      ctx.fillStyle = '#ff6a1a'; ctx.textAlign = 'center'; ctx.fillText('TRANSONIC', X(tx), padT + 12);
    }

    // trajectory
    const g = ctx.createLinearGradient(X(0), 0, X(sol.range), 0);
    g.addColorStop(0, 'rgba(240,210,154,.9)'); g.addColorStop(1, 'rgba(255,106,26,.9)');
    ctx.strokeStyle = g; ctx.lineWidth = 2; ctx.beginPath();
    let head = null;
    for (const p of pts) {
      if (progressT !== undefined && p[2] > progressT) break;
      if (!head) ctx.moveTo(X(p[0]), Y(p[1])); else ctx.lineTo(X(p[0]), Y(p[1]));
      head = p;
    }
    ctx.stroke(); ctx.lineWidth = 1;
    if (progressT !== undefined && head) {
      ctx.fillStyle = '#fff'; ctx.shadowColor = '#ff6a1a'; ctx.shadowBlur = 14;
      ctx.beginPath(); ctx.arc(X(head[0]), Y(head[1]), 3.5, 0, 7); ctx.fill(); ctx.shadowBlur = 0;
    }
    // shooter + plate
    ctx.fillStyle = '#d9a55b'; ctx.fillRect(X(0) - 4, Y(0) - 4, 8, 8);
    ctx.fillStyle = '#ece4d4'; ctx.fillRect(X(sol.range) - 2, Y(0) - 10, 4, 20);
    ctx.fillStyle = '#9a8f7c'; ctx.textAlign = 'center'; ctx.fillText(`${sol.range} m`, X(sol.range), Y(0) + 26 > h - padB ? Y(0) - 16 : Y(0) + 26);
  }

  // Mil reticle, 1 mil = 1 unit. The orange ring is the wind hold (into the wind).
  function drawReticle() {
    let s = '<g stroke="#15120d" fill="none" stroke-width=".06">';
    s += '<path d="M-12 0H12M0 -12V12"/>';
    for (let i = -10; i <= 10; i++) {
      if (!i) continue;
      const l = i % 5 ? 0.25 : 0.5;
      s += `<path d="M${i} ${-l}V${l}M${-l} ${i}H${l}"/>`;
      if (i % 5 === 0) s += `<text x="${i}" y="1.4" font-size=".8" fill="#15120d" stroke="none" text-anchor="middle" font-family="monospace">${Math.abs(i)}</text>`;
    }
    for (let i = -9.5; i <= 9.5; i += 1) s += `<path d="M${i} -.12V.12"/>`;
    s += '</g>';
    const hx = Math.max(-11, Math.min(11, -sol.windHold));
    const plate = Math.min(4, 500 / sol.range);   // 0.5 m plate, in mils
    s += `<rect x="${-plate / 2}" y="${-plate / 2}" width="${plate}" height="${plate}" fill="rgba(60,55,45,.75)"/>`;
    s += `<circle cx="${hx}" cy="0" r=".55" fill="none" stroke="#ff6a1a" stroke-width=".14"/>`;
    s += `<circle cx="${hx}" cy="0" r=".1" fill="#ff6a1a"/>`;
    if (lastImpact) s += `<g stroke="#ff2200" stroke-width=".14"><path d="M${lastImpact.x - .35} ${lastImpact.y - .35}l.7 .7M${lastImpact.x + .35} ${lastImpact.y - .35}l-.7 .7"/></g>`;
    s += `<text x="0" y="-10" font-size=".9" fill="#6d6350" text-anchor="middle" font-family="monospace">HOLD ${side(sol.windHold)}</text>`;
    ret.innerHTML = s;
  }

  const gauss = () => { let u = 0, v = 0; while (!u) u = Math.random(); while (!v) v = Math.random(); return Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * v); };
  const say = (who, text, cls) => {
    const p = document.createElement('p');
    p.innerHTML = `<span class="who">${who}</span> <span class="${cls || ''}">${text}</span>`;
    if (log.querySelector('.muted')) log.innerHTML = '';
    log.appendChild(p); log.scrollTop = log.scrollHeight;
  };

  fire.addEventListener('click', () => {
    if (flight || !sol) return;
    const shot = sol;
    // The sniper holds for the called wind; the real wind gusts. Plus a little sway and shooter error.
    const gust = 1 + gauss() * 0.15;
    const dx = shot.windHold * (gust - 1) + gauss() * 0.12;   // + = right, mils
    const dy = gauss() * 0.12;                                 // + = high
    const half = 250 / shot.range;
    const hit = Math.abs(dx) <= half && Math.abs(dy) <= half;
    say('SNIPER:', `E ${fmt(shot.elev)}, holding ${side(shot.windHold)}. Send it.`);
    fire.disabled = true; fire.textContent = 'ROUND DOWNRANGE';
    const t0 = performance.now();
    flight = true;
    const step = (now) => {
      const t = (now - t0) / 1000;
      drawTraj(Math.min(t, shot.tof));
      if (t < shot.tof && !reduce) { requestAnimationFrame(step); return; }
      lastImpact = { x: dx, y: -dy }; drawReticle();
      if (hit) say('SPOTTER:', `Impact. Good hit at ${shot.range} m.`, 'hot');
      else {
        const v = Math.abs(dy) > half ? (dy > 0 ? 'high' : 'low') : '';
        const hz = Math.abs(dx) > half ? (dx > 0 ? 'right' : 'left') : '';
        const fixV = v ? ` Come ${dy > 0 ? 'down' : 'up'} ${Math.abs(dy).toFixed(1)}.` : '';
        const fixH = hz ? ` Hold ${Math.abs(dx).toFixed(1)} more ${dx > 0 ? 'left' : 'right'}.` : '';
        say('SPOTTER:', `Splash, ${[v, hz].filter(Boolean).join(' ')}.${fixV}${fixH}`);
      }
      const back = shot.range / S.SPEED_OF_SOUND;
      setTimeout(() => {
        if (hit) say('', `...ting. The steel, ${back.toFixed(1)} s after impact.`, 'muted');
        flight = null; fire.disabled = false; fire.textContent = 'SEND IT';
      }, reduce ? 0 : Math.min(back * 1000, 6000));
    };
    requestAnimationFrame(step);
  });

  [inRange, inWind, inLoad, inHide].forEach((el) => el.addEventListener('input', compute));
  window.addEventListener('resize', () => { sizeCanvas(); drawTraj(); });
  sizeCanvas(); compute();

  // Gallery lightbox.
  const lb = $('#lightbox'), lbImg = $('#lbImg'), lbCap = $('#lbCap');
  let lastFocus = null;
  const close = () => { lb.hidden = true; document.body.style.overflow = ''; if (lastFocus) lastFocus.focus(); };
  document.querySelectorAll('.shot').forEach((b) => b.addEventListener('click', () => {
    lastFocus = b; lbImg.src = b.dataset.full; lbImg.alt = b.querySelector('img').alt; lbCap.textContent = b.dataset.cap;
    lb.hidden = false; document.body.style.overflow = 'hidden'; $('#lbClose').focus();
  }));
  $('#lbClose').addEventListener('click', close);
  lb.addEventListener('click', (e) => { if (e.target === lb) close(); });
  document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && !lb.hidden) close(); });

  // Copy the commands.
  const copyBtn = $('#copyBtn');
  copyBtn.addEventListener('click', () => {
    navigator.clipboard.writeText($('#termText').innerText).then(() => {
      copyBtn.textContent = 'copied'; setTimeout(() => (copyBtn.textContent = 'copy'), 1500);
    });
  });
})();
