// FCP NAVATA - sfondo vivo del display: la stanza del tipo scelto (in prospettiva) e, se scelta, la macchina.
// Tutto e' disegnato a tratto, originale (nessun logo, nessuna foto), e si muove con il riverbero:
//   - il livello del riverbero (meter WET) accende LED, display e il bagliore, e lancia onde nella stanza;
//   - DECAY allunga la vita delle onde e la luce; SIZE allontana il fondo della stanza (piu' profonda);
//   - PRE-DELAY sposta l'origine delle onde; WIDTH allarga le onde; CHORUS le fa ondeggiare; DIFFUSION ne aggiunge;
//   - le manopole, le leve e i cursori delle macchine seguono i parametri; il display mostra il DECAY;
//   - FREEZE ferma le onde (verde acqua); VINTAGE scalda i colori, LO-FI sgrana il disegno.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';

const ART = { t: 0, lvl: 0, lvlFast: 0, pulses: [], lastSpawn: 0, off: null, low: null };
const GOLD_RGB = '240,195,106', TEAL_RGB = '95,214,198', CREAM_RGB = '239,230,214';

// livello del riverbero (0..1) e onde: una nuova onda a ogni salita del livello, e una ogni 0,3 s finche' suona
function artTick(dt, wetDb, frozen) {
  ART.t += frozen ? 0 : dt;
  const l = Math.max(0, Math.min(1, (wetDb + 60) / 60));
  const rise = l - ART.lvlFast;
  ART.lvlFast += (l - ART.lvlFast) * Math.min(1, dt * 30);
  ART.lvl += (l - ART.lvl) * Math.min(1, dt * (l > ART.lvl ? 12 : 3));
  if (!frozen && ((rise > 0.08 && ART.t - ART.lastSpawn > 0.08) || (l > 0.25 && ART.t - ART.lastSpawn > 0.3))) {
    ART.pulses.push({ t0: ART.t, a: Math.max(0.15, l) });
    ART.lastSpawn = ART.t;
    if (ART.pulses.length > 24) ART.pulses.shift();
  }
}

// ---------------------------------------------------------------- stanza in prospettiva
// box: area del grafico; la stanza si apre verso un punto di fuga a destra del centro
function roomGeom(box, V, type) {
  const size = V.size / 100, ir = Math.round(V.engine) === 1;
  const deep = 0.62 - 0.4 * (ir ? 0.7 : size);           // piu' grande = fondo piu' piccolo = stanza piu' profonda
  const shape = [[1, 1], [0.7, 0.55], [1, 0.8], [0.7, 0.9], [0.62, 1], [1.1, 0.5], [1, 1], [1, 1], [1, 1]][type] || [1, 1];
  const vx = box.x + box.w * 0.6, vy = box.y + box.h * 0.48;
  const fw = box.w * 0.98 * shape[0], fh = box.h * 1.18 * shape[1];
  const front = { x: vx - fw / 2, y: vy - fh * 0.55, w: fw, h: fh };
  const back = { x: vx - fw * deep / 2, y: vy - fh * 0.55 * deep, w: fw * deep, h: fh * deep };
  const at = z => ({ x: front.x + (back.x - front.x) * z, y: front.y + (back.y - front.y) * z, w: front.w + (back.w - front.w) * z, h: front.h + (back.h - front.h) * z });
  return { front, back, at, vx, vy, deep };
}
function strokeRect(g, r) { g.strokeRect(r.x, r.y, r.w, r.h); }
function archPath(g, r, pointed) {
  const x0 = r.x + r.w * 0.08, x1 = r.x + r.w * 0.92, yb = r.y + r.h, ys = r.y + r.h * 0.45, cx = (x0 + x1) / 2;
  g.moveTo(x0, yb); g.lineTo(x0, ys);
  if (pointed) { g.quadraticCurveTo(x0, r.y + r.h * 0.04, cx, r.y + r.h * 0.02); g.quadraticCurveTo(x1, r.y + r.h * 0.04, x1, ys); }
  else g.arc(cx, ys, (x1 - x0) / 2, Math.PI, 0);
  g.lineTo(x1, yb);
}
function drawRoom(g, box, V, type, ir, col) {
  const G = roomGeom(box, V, type), f = G.front, b = G.back;
  const a = 0.16 + 0.22 * ART.lvl;
  g.lineWidth = 1;
  g.strokeStyle = `rgba(${col},${a * 0.7})`;
  // spigoli verso il fondo
  for (const [px, py, qx, qy] of [[f.x, f.y, b.x, b.y], [f.x + f.w, f.y, b.x + b.w, b.y], [f.x, f.y + f.h, b.x, b.y + b.h], [f.x + f.w, f.y + f.h, b.x + b.w, b.y + b.h]]) {
    g.beginPath(); g.moveTo(px, py); g.lineTo(qx, qy); g.stroke();
  }
  const church = ir || type === 4, hall = type === 0, chamber = type === 3, amb = type === 5;
  const ribs = church ? 3 + Math.round(V.size / 100 * 6) : hall ? 5 : chamber ? 3 : 2;
  // costole (archi per la chiesa, palchi per la hall, piastrelle per la camera)
  for (let k = 0; k <= ribs; k++) {
    const z = k / ribs, r = G.at(z);
    g.strokeStyle = `rgba(${col},${a * (0.35 + 0.65 * (1 - z * 0.6))})`;
    g.beginPath();
    if (church) archPath(g, r, true);
    else if (amb) { g.moveTo(r.x, r.y + r.h); g.lineTo(r.x + r.w, r.y + r.h); }
    else g.rect(r.x, r.y, r.w, r.h);
    g.stroke();
    if (hall && k > 0 && k < ribs) {  // balconate
      g.beginPath(); g.moveTo(r.x, r.y + r.h * 0.45); g.lineTo(r.x + r.w * 0.06, r.y + r.h * 0.45); g.moveTo(r.x + r.w, r.y + r.h * 0.45); g.lineTo(r.x + r.w * 0.94, r.y + r.h * 0.45); g.stroke();
    }
  }
  // fondo: rosone (chiesa), palco (hall), parete con finestra (stanza), griglia (camera)
  g.strokeStyle = `rgba(${col},${a})`;
  if (church) {
    const cx = b.x + b.w / 2, cy = b.y + b.h * 0.3, rr = Math.max(4, b.w * 0.16);
    const glow = g.createRadialGradient(cx, cy, 0, cx, cy, rr * (2.5 + 3 * ART.lvl));
    glow.addColorStop(0, `rgba(${col},${0.08 + 0.35 * ART.lvl})`); glow.addColorStop(1, `rgba(${col},0)`);
    g.fillStyle = glow; g.beginPath(); g.arc(cx, cy, rr * (2.5 + 3 * ART.lvl), 0, Math.PI * 2); g.fill();
    g.beginPath(); g.arc(cx, cy, rr, 0, Math.PI * 2); g.stroke();
    for (let k = 0; k < 8; k++) { const an = k * Math.PI / 4 + ART.t * 0.05; g.beginPath(); g.moveTo(cx, cy); g.lineTo(cx + rr * Math.cos(an), cy + rr * Math.sin(an)); g.stroke(); }
  } else if (hall) {
    g.beginPath(); g.moveTo(b.x, b.y + b.h * 0.8); g.lineTo(b.x + b.w, b.y + b.h * 0.8); g.stroke();
    for (let k = 0; k < 7; k++) { const x = b.x + b.w * (0.15 + k * 0.12); g.beginPath(); g.moveTo(x, b.y + b.h * 0.1); g.lineTo(x, b.y + b.h * 0.5); g.stroke(); }  // canne d'organo
  } else if (chamber) {
    for (let k = 1; k < 6; k++) { g.beginPath(); g.moveTo(b.x + b.w * k / 6, b.y); g.lineTo(b.x + b.w * k / 6, b.y + b.h); g.moveTo(b.x, b.y + b.h * k / 6); g.lineTo(b.x + b.w, b.y + b.h * k / 6); g.stroke(); }
  } else if (type === 2) {
    g.strokeRect(b.x + b.w * 0.6, b.y + b.h * 0.2, b.w * 0.25, b.h * 0.3);
  } else if (!amb) strokeRect(g, b);
  if (!amb) {  // pavimento a righe verso il fondo
    g.strokeStyle = `rgba(${col},${a * 0.45})`;
    for (let k = 1; k < 6; k++) { const u = k / 6; g.beginPath(); g.moveTo(f.x + f.w * u, f.y + f.h); g.lineTo(b.x + b.w * u, b.y + b.h); g.stroke(); }
  } else {
    g.strokeStyle = `rgba(${col},${a * 0.45})`;
    for (let k = 0; k < 7; k++) { const u = k / 6; g.beginPath(); g.moveTo(f.x + f.w * u, f.y + f.h); g.lineTo(b.x + b.w * u, b.y + b.h); g.stroke(); }
  }
  return G;
}
// onde che viaggiano verso il fondo della stanza (le costole si accendono al passaggio)
function drawRoomWaves(g, G, V, col, rt, church) {
  const speed = 1 / Math.max(0.25, 0.25 + V.size / 100 * 1.2), pre = V.preDelay / 1000;
  for (const p of ART.pulses) {
    const age = ART.t - p.t0 - pre;
    if (age < 0) continue;
    const z = age * speed;
    if (z > 1) continue;
    const al = p.a * Math.exp(-6.9 * age / Math.max(0.2, rt)) * 0.55;
    if (al < 0.01) continue;
    const r = G.at(z), wob = V.chorus / 100 * 3 * Math.sin(ART.t * 6 + p.t0 * 9);
    g.strokeStyle = `rgba(${col},${al})`; g.lineWidth = 1.6 + 2 * (1 - z);
    g.shadowColor = `rgba(${col},${al})`; g.shadowBlur = 10;
    g.beginPath();
    const rr = { x: r.x - wob, y: r.y - wob, w: r.w + 2 * wob, h: r.h + 2 * wob };
    if (church) archPath(g, rr, true); else g.rect(rr.x, rr.y, rr.w, rr.h);
    g.stroke(); g.shadowBlur = 0;
  }
  g.lineWidth = 1;
}

// ---------------------------------------------------------------- oggetti speciali dei tipi
function drawPlate(g, box, V, col) {
  const w = box.w * 0.5, h = box.h * 0.62, x = box.x + box.w * 0.42, y = box.y + box.h * 0.14, a = 0.22 + 0.3 * ART.lvl;
  g.strokeStyle = `rgba(${col},${a})`; g.lineWidth = 1.2;
  g.strokeRect(x - 10, y - 10, w + 20, h + 20);                        // telaio
  for (const [cx, cy, dx, dy] of [[x, y, -10, -10], [x + w, y, 10, -10], [x, y + h, -10, 10], [x + w, y + h, 10, 10]]) {
    g.beginPath(); for (let k = 0; k <= 8; k++) { const u = k / 8; g.lineTo(cx + dx * u + (k % 2 ? 2 : -2), cy + dy * u); } g.stroke();  // molle agli angoli
  }
  g.fillStyle = `rgba(${col},${0.03 + 0.08 * ART.lvl})`; g.fillRect(x, y, w, h); g.strokeRect(x, y, w, h);
  // vibrazioni della lastra: cerchi dal trasduttore
  for (const p of ART.pulses) {
    const age = ART.t - p.t0, rr = age * 90, al = p.a * Math.exp(-6.9 * age / Math.max(0.2, V.decay)) * 0.5;
    if (al < 0.01 || rr > w) continue;
    g.save(); g.beginPath(); g.rect(x, y, w, h); g.clip();
    g.strokeStyle = `rgba(${col},${al})`; g.beginPath(); g.arc(x + w * 0.3, y + h * 0.5, rr, 0, Math.PI * 2); g.stroke();
    g.beginPath(); g.arc(x + w * 0.3, y + h * 0.5, rr * 0.6, 0, Math.PI * 2); g.stroke(); g.restore();
  }
}
function drawSprings(g, box, V, col) {
  const x0 = box.x + box.w * 0.35, x1 = box.x + box.w * 0.95, a = 0.2 + 0.35 * ART.lvl;
  g.strokeStyle = `rgba(${col},${a})`; g.lineWidth = 1.2;
  g.strokeRect(x0 - 12, box.y + box.h * 0.12, x1 - x0 + 24, box.h * 0.7);
  for (let s = 0; s < 3; s++) {
    const y = box.y + box.h * (0.3 + s * 0.2);
    g.beginPath();
    for (let i = 0; i <= 160; i++) {
      const u = i / 160, x = x0 + (x1 - x0) * u;
      let amp = 5;
      for (const p of ART.pulses) { const age = ART.t - p.t0, pos = (age * 1.4 + s * 0.1) % 2, d = Math.abs(u - (pos > 1 ? 2 - pos : pos)); amp += p.a * 6 * Math.exp(-d * d * 60) * Math.exp(-3 * age / Math.max(0.2, V.decay)); }
      g.lineTo(x, y + Math.sin(u * 90 + s) * amp);
    }
    g.stroke();
  }
}

// ---------------------------------------------------------------- macchine (originali, a tratto; spazio 200 x 100)
function drawMachine(g, i, box, V, col, rt) {
  const s = Math.min(box.w / 200, box.h / 100), ox = box.x + (box.w - 200 * s), oy = box.y + (box.h - 100 * s) / 2;
  g.save(); g.translate(ox, oy); g.scale(s, s);
  const lv = ART.lvl, A = 0.3 + 0.45 * lv;
  const ink = (al = 1) => { g.strokeStyle = `rgba(${col},${A * al})`; };
  const lw = 1.2 / s + 0.4; g.lineWidth = Math.max(0.9, lw * 0.8);
  const R = (x, y, w, h, r = 2) => { g.beginPath(); g.roundRect ? g.roundRect(x, y, w, h, r) : g.rect(x, y, w, h); g.stroke(); };
  const C = (x, y, r) => { g.beginPath(); g.arc(x, y, r, 0, Math.PI * 2); g.stroke(); };
  const Ln = (x1, y1, x2, y2) => { g.beginPath(); g.moveTo(x1, y1); g.lineTo(x2, y2); g.stroke(); };
  const rack = (y, h) => { ink(); R(4, y, 192, h, 3); for (const [x, yy] of [[10, y + 6], [190, y + 6], [10, y + h - 6], [190, y + h - 6]]) C(x, yy, 1.6); };
  const seg = (x, y, w, h, text) => {   // display a segmenti: mostra il DECAY
    g.fillStyle = `rgba(${TEAL_RGB},${0.05 + 0.12 * lv})`; g.fillRect(x, y, w, h); ink(); R(x, y, w, h, 1);
    g.fillStyle = `rgba(${TEAL_RGB},${0.45 + 0.5 * lv})`; g.font = `700 ${h * 0.7}px "SF Mono", Menlo, monospace`; g.textAlign = 'center';
    g.shadowColor = `rgba(${TEAL_RGB},.8)`; g.shadowBlur = 6 * lv; g.fillText(text, x + w / 2, y + h * 0.78); g.shadowBlur = 0;
  };
  const leds = (x, y, n, dx, r = 1.6) => {
    for (let k = 0; k < n; k++) {
      const on = lv * n > k + 0.2;
      g.fillStyle = on ? (k > n * 0.85 ? 'rgba(255,90,60,.9)' : `rgba(${GOLD_RGB},.95)`) : `rgba(${col},.18)`;
      if (on) { g.shadowColor = `rgba(${GOLD_RGB},.9)`; g.shadowBlur = 5; }
      g.beginPath(); g.arc(x + k * dx, y, r, 0, Math.PI * 2); g.fill(); g.shadowBlur = 0;
    }
  };
  const knob = (x, y, r, v) => { ink(); C(x, y, r); const an = (-135 + 270 * v - 90) * Math.PI / 180; Ln(x, y, x + r * 0.85 * Math.cos(an), y + r * 0.85 * Math.sin(an)); ink(0.4); C(x, y, r + 3); };
  const keys = (x, y, cols, rows, sz, gap, lit) => {
    for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) {
      const k = r * cols + c, xx = x + c * (sz + gap), yy = y + r * (sz + gap);
      if (k === lit) { g.fillStyle = `rgba(${GOLD_RGB},${0.35 + 0.5 * lv})`; g.fillRect(xx, yy, sz, sz); }
      ink(0.8); R(xx, yy, sz, sz, 1);
    }
  };
  const fader = (x, y, h, v) => { ink(0.7); Ln(x, y, x, y + h); const cy = y + h * (1 - v); g.fillStyle = `rgba(${col},${A})`; g.fillRect(x - 4, cy - 2.5, 8, 5); };
  const dec = V.decay < 10 ? V.decay.toFixed(2) : V.decay.toFixed(1);
  const nDec = toNorm('decay', V.decay), nSize = V.size / 100, nPre = V.preDelay / 500, nMix = V.mix / 100, nDif = V.diffusion / 100, nCho = V.chorus / 100;
  const type = Math.round(V.type);
  switch (i) {
    case 1: { // LAHR 76: console a colonna con quattro leve
      ink(); g.beginPath(); g.moveTo(70, 98); g.lineTo(82, 36); g.lineTo(150, 36); g.lineTo(162, 98); g.closePath(); g.stroke();
      R(78, 24, 76, 12, 2);
      [nDec, nPre, nSize, nMix].forEach((v, k) => { const x = 90 + k * 17, an = (-60 + 120 * v) * Math.PI / 180; ink(); Ln(x, 30, x + 22 * Math.sin(an), 30 - 22 * Math.cos(an)); C(x + 22 * Math.sin(an), 30 - 22 * Math.cos(an), 3.2); });
      seg(96, 50, 40, 14, dec); leds(92, 74, 12, 4.2); break;
    }
    case 2: { // WALTHAM 78: telaio grande e telecomando a cursori
      ink(); R(10, 10, 80, 86, 3); for (let k = 0; k < 7; k++) R(16, 18 + k * 10, 68, 6, 1);
      leds(20, 90, 12, 5.4, 1.4);
      ink(); g.beginPath(); g.moveTo(104, 96); g.lineTo(112, 38); g.lineTo(186, 38); g.lineTo(194, 96); g.closePath(); g.stroke();
      seg(122, 44, 54, 12, dec);
      [nDec, nPre, nSize, nMix, nDif, nCho].forEach((v, k) => fader(124 + k * 10, 64, 26, v)); break;
    }
    case 3: // TOKYO 81: rack con display e due file di tasti
      rack(28, 48); seg(18, 38, 42, 16, dec); keys(70, 38, 9, 2, 9, 3.5, type); leds(22, 64, 10, 3.8); break;
    case 4: // BURNLEY 82: display grande e tastiera
      rack(20, 62); seg(20, 32, 70, 18, dec);
      g.fillStyle = `rgba(${TEAL_RGB},${0.4 + 0.4 * lv})`; g.font = '700 8px "SF Mono", Menlo, monospace'; g.textAlign = 'left'; g.fillText(TYPES[type][0], 24, 62);
      keys(110, 30, 5, 4, 10, 3, type); leds(24, 72, 14, 4.6); break;
    case 5: // FERRY 82: display, due file di tasti, manopola
      rack(28, 48); seg(16, 38, 34, 14, dec); keys(58, 38, 8, 2, 9, 3, type); knob(172, 52, 14, nDec); leds(20, 64, 8, 4); break;
    case 6: // MUNICH 82: tre grandi manopole e display
      rack(20, 62); seg(18, 34, 44, 18, dec); [nDec, nSize, nMix].forEach((v, k) => knob(96 + k * 36, 50, 13, v)); leds(22, 66, 10, 4); break;
    case 7: { // WALTHAM 86: telecomando lungo, display, cursori
      ink(); g.beginPath(); g.moveTo(20, 96); g.lineTo(32, 8); g.lineTo(168, 8); g.lineTo(180, 96); g.closePath(); g.stroke();
      seg(46, 16, 108, 14, (['HALL', 'PLATE', 'ROOM', 'CHMBR', 'CHRCH', 'AMB', 'SPRNG', 'GATE', 'REV'][type] || '') + ' ' + dec);
      [nDec, nPre, nSize, nMix, nDif, nCho].forEach((v, k) => fader(56 + k * 18, 40, 38, v)); leds(52, 88, 16, 6); break;
    }
    case 8: // FERRY 86: display, tastiera, grande ruota
      rack(28, 48); seg(16, 38, 46, 14, dec); keys(72, 34, 6, 3, 8, 2.6, type); knob(170, 52, 16, (ART.t * 0.05 + nDec) % 1); C(170, 52, 4); leds(20, 64, 9, 4.4); break;
    case 9: { // AARHUS 00: controller con schermo che disegna la coda
      ink(); R(30, 4, 140, 92, 6);
      g.fillStyle = `rgba(${TEAL_RGB},${0.04 + 0.08 * lv})`; g.fillRect(40, 12, 120, 42); ink(); R(40, 12, 120, 42, 2);
      g.strokeStyle = `rgba(${TEAL_RGB},${0.5 + 0.45 * lv})`; g.beginPath();
      for (let k = 0; k <= 60; k++) { const u = k / 60, y = 18 + 32 * (1 - Math.exp(-u * 4 / Math.max(0.3, rt / 2))) * (0.6 + 0.4 * Math.sin(u * 40 + ART.t * 4) * nCho * 0.1); g.lineTo(42 + u * 116, Math.min(52, y)); }
      g.stroke();
      [nDec, nPre, nSize, nMix, nDif, nCho, V.width / 200].forEach((v, k) => fader(52 + k * 16, 62, 26, v)); break;
    }
    case 10: // ASHLAND 07: rack sottile, display piccolo, una manopola
      rack(36, 30); seg(16, 42, 30, 12, dec); keys(56, 44, 3, 1, 8, 4, -1); knob(160, 51, 10, nDec); leds(92, 48, 10, 4.2); break;
  }
  g.restore();
}
// onde che escono dalla macchina verso sinistra, sopra la stanza
function drawMachineWaves(g, box, V, col, rt) {
  const ox = box.x + box.w * 0.78, oy = box.y + box.h * 0.5, maxR = box.w * 0.85;
  const spacing = 1 + V.size / 100 * 2, aspect = 0.35 + 0.45 * Math.min(2, V.width / 100), pre = V.preDelay / 1000;
  const extra = V.diffusion > 60 ? 2 : 1;
  for (const p of ART.pulses) {
    const age = ART.t - p.t0 - pre;
    if (age < 0) continue;
    for (let e = 0; e < extra; e++) {
      const r = (age * 260 / spacing) + e * 12;
      if (r > maxR) continue;
      const al = p.a * Math.exp(-6.9 * age / Math.max(0.2, rt)) * 0.45 * (1 - r / maxR) * (e ? 0.5 : 1);
      if (al < 0.01) continue;
      const wob = V.chorus / 100 * 4 * Math.sin(ART.t * 5 + p.t0 * 7 + e);
      g.strokeStyle = `rgba(${col},${al})`; g.lineWidth = 1.4;
      const rr = Math.max(0.5, r + wob);   // CHORUS puo' portare il raggio sotto zero all'inizio
      g.beginPath(); g.ellipse(ox, oy, rr, rr * aspect, 0, Math.PI * 0.55, Math.PI * 1.45); g.stroke();
    }
  }
}

// ---------------------------------------------------------------- disegno completo (chiamato a ogni fotogramma)
function drawArt(cv, plot, V, METERS, dt) {
  const frozen = V.freeze > 0.5;
  artTick(dt, METERS.wetPeakDb, frozen);
  const W = cv.width, Hh = cv.height, k = W / cv.clientWidth || 2;
  if (!ART.off || ART.off.width !== W || ART.off.height !== Hh) { ART.off = document.createElement('canvas'); ART.off.width = W; ART.off.height = Hh; }
  const g = ART.off.getContext('2d');
  g.setTransform(1, 0, 0, 1, 0, 0); g.clearRect(0, 0, W, Hh); g.setTransform(k, 0, 0, k, 0, 0);
  const era = Math.round(V.era), ir = Math.round(V.engine) === 1, type = Math.round(V.type), mach = ir ? 0 : Math.round(V.machine);
  const col = frozen ? TEAL_RGB : era === 1 ? '232,170,96' : GOLD_RGB;
  const rt = ir ? 2.2 * V.irDecay : V.decay;
  // bagliore che cresce col livello e col DECAY
  const gx = plot.x + plot.w * (mach ? 0.78 : 0.6), gy = plot.y + plot.h * 0.45, gr = plot.h * (0.6 + 0.25 * Math.min(1, rt / 6)) * (0.7 + 0.6 * ART.lvl);
  const glow = g.createRadialGradient(gx, gy, 0, gx, gy, gr);
  glow.addColorStop(0, `rgba(${col},${0.05 + 0.14 * ART.lvl})`); glow.addColorStop(1, `rgba(${col},0)`);
  g.fillStyle = glow; g.fillRect(plot.x, plot.y, plot.w, plot.h);
  g.save(); g.beginPath(); g.rect(plot.x, plot.y, plot.w, plot.h); g.clip();
  // la stanza del tipo (o della risposta misurata) sempre, piu' tenue se c'e' una macchina davanti
  g.globalAlpha = mach ? 0.75 : 1;
  if (!ir && type === 1) drawPlate(g, plot, V, col);
  else if (!ir && type === 6) drawSprings(g, plot, V, col);
  else {
    const G = drawRoom(g, plot, V, ir ? 4 : type, ir, col);
    if (!mach) drawRoomWaves(g, G, V, col, rt, ir || type === 4);
  }
  g.globalAlpha = 1;
  if (mach) {
    drawMachineWaves(g, plot, V, col, rt);
    const mh = (plot.h - 60) * (0.84 + 0.16 * (1 - V.size / 100));   // stanza piu' grande: macchina un po' piu' lontana
    drawMachine(g, mach, { x: plot.x + plot.w * 0.5, y: plot.y + 40 + (plot.h - 60 - mh) / 2, w: plot.w * 0.47, h: mh }, V, col, rt);
  }
  // NON-LIN: barre del gate che si chiudono; REVERSE: frecce che tornano verso la sorgente
  if (!ir && type === 7) {
    const cl = Math.max(0, 1 - ART.lvl * 1.5);
    g.strokeStyle = `rgba(${col},${0.25 + 0.3 * cl})`; g.lineWidth = 2;
    for (let k2 = 0; k2 < 6; k2++) { const x = plot.x + plot.w * (0.12 + k2 * 0.035); g.beginPath(); g.moveTo(x, plot.y + plot.h * 0.1); g.lineTo(x, plot.y + plot.h * (0.1 + 0.8 * cl)); g.stroke(); }
    g.lineWidth = 1;
  }
  if (!ir && type === 8) {
    g.strokeStyle = `rgba(${col},${0.18 + 0.3 * ART.lvl})`;
    for (let k2 = 0; k2 < 3; k2++) { const x = plot.x + plot.w * (0.2 + ((ART.t * 0.15 + k2 / 3) % 1) * 0.3), y = plot.y + plot.h * 0.5; g.beginPath(); g.moveTo(x + 10, y - 8); g.lineTo(x, y); g.lineTo(x + 10, y + 8); g.stroke(); }
  }
  g.restore();
  // epoca: VINTAGE righe calde, LO-FI sgranato
  const out = cv.getContext('2d');
  out.setTransform(1, 0, 0, 1, 0, 0); out.clearRect(0, 0, W, Hh);
  if (era === 2) {
    if (!ART.low || ART.low.width !== Math.ceil(W / 5)) { ART.low = document.createElement('canvas'); ART.low.width = Math.ceil(W / 5); ART.low.height = Math.ceil(Hh / 5); }
    const lg = ART.low.getContext('2d'); lg.clearRect(0, 0, ART.low.width, ART.low.height); lg.imageSmoothingEnabled = true; lg.drawImage(ART.off, 0, 0, ART.low.width, ART.low.height);
    out.imageSmoothingEnabled = false; out.drawImage(ART.low, 0, 0, W, Hh); out.imageSmoothingEnabled = true;
  } else out.drawImage(ART.off, 0, 0);
  if (era === 1) { out.fillStyle = 'rgba(232,170,96,.035)'; for (let y = 0; y < Hh; y += 6) out.fillRect(0, y, W, 2); }
}
