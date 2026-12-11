// FCP NAVATA - unita' NAVATA SCOPE: analisi dal vivo di tutti i canali della traccia (fino a 16).
//   FIELD    il campo sonoro: goniometro e correlazione (stereo), altoparlanti visti dall'alto con il vettore
//            d'energia (quad, surround, 7.1.4, ottofonia), mappa delle direzioni e diffusione (Ambisonics fino al
//            3o ordine), barre della schiera (WFS); accanto la matrice delle correlazioni fra i canali
//   WAVE     forma d'onda di ogni canale, 10 s
//   SPECTRO  spettrogramma di ogni canale, 60 s
//   SONO     sonogramma di ogni canale, 10 s
// Con piu' canali lo schermo si divide in riquadri; un clic su un riquadro lo ingrandisce, un altro clic torna a tutti.
// Sorgente: IN (cio' che entra in NAVATA) o OUT (cio' che esce). I canali sono sempre in ordine canonico (SMPTE,
// ACN, coppie), col numero del canale sul bus della DAW accanto al nome.
// Dati dal nucleo: evento {type:'scope', sr, n, rows, cols, gc, gm, w, s, c, g} (base64, vedi NavataCore::emitScope);
// nel browser una prova sintetica con lo stesso formato.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';

const SCP = {
  view: 'field', src: 'out', solo: -1, n: 2, rows: 160, sr: 48000,
  wave: [[], []],          // [src][ch] -> array di [min, max] per colonna (880 colonne = 10 s)
  sono: [], spectro: [],   // [ch] -> canvas fuori schermo
  sgT: 0, sgAcc: null,
  cov: [null, null],       // [src] -> matrice n x n smussata
  gon: null, gonPts: [[], []],
  corrHist: [], diffHist: [], last: {},
  map: null, mapImg: null, shOrder: -1, shW: null,
};
const WCOLS = 880, SONO_COLS = 300, SG_COLS = 600, SC_W = 934, SC_H = 212;
const GRID = 'rgba(217,164,65,.14)', TXT = 'rgba(239,230,214,.78)', DIM = 'rgba(239,230,214,.42)', GOLD = '#f0c36a', TEAL = '#5fd6c6';

// mappe di colore della pietra: notte, verde acqua, oro, crema
const ramp = stops => { const m = new Uint8ClampedArray(256 * 3); for (let i = 0; i < 256; i++) { const t = i / 255; let k = 0; while (k < stops.length - 2 && t > stops[k + 1][0]) k++; const [t0, a] = stops[k], [t1, b] = stops[k + 1], u = Math.min(1, Math.max(0, (t - t0) / (t1 - t0 || 1))); for (let j = 0; j < 3; j++) m[i * 3 + j] = a[j] + (b[j] - a[j]) * u; } return m; };
const CM_SG = ramp([[0, [6, 8, 10]], [0.35, [14, 52, 56]], [0.6, [47, 168, 155]], [0.8, [217, 164, 65]], [1, [255, 244, 222]]]);
const CM_SONO = ramp([[0, [6, 8, 10]], [0.3, [32, 24, 52]], [0.5, [40, 120, 128]], [0.7, [95, 214, 198]], [0.86, [240, 195, 106]], [1, [255, 255, 255]]]);
const CM_MAP = ramp([[0, [6, 8, 10]], [0.4, [16, 60, 64]], [0.7, [47, 168, 155]], [0.88, [240, 195, 106]], [1, [255, 250, 235]]]);

function mkCanvas(w, h) { const c = document.createElement('canvas'); c.width = w; c.height = h; const g = c.getContext('2d'); g.fillStyle = '#06080a'; g.fillRect(0, 0, w, h); return c; }
function scReset(n) {
  SCP.n = n; SCP.solo = SCP.solo < n ? SCP.solo : -1;
  SCP.wave = [0, 1].map(() => Array.from({ length: n }, () => []));
  SCP.sono = Array.from({ length: n }, () => mkCanvas(SONO_COLS, SCP.rows));
  SCP.spectro = Array.from({ length: n }, () => mkCanvas(SG_COLS, SCP.rows));
  SCP.sgAcc = null; SCP.cov = [null, null]; SCP.corrHist = []; SCP.diffHist = [];
  SCP.gon = mkCanvas(420, 420); SCP.shOrder = -1;
}

// ---------------------------------------------------------------- formato: nomi, numeri sul bus, posizioni
function scNames() { const n = SCP.n; const nm = (typeof IO !== 'undefined' && IO.names && IO.names.length === n) ? IO.names : Array.from({ length: n }, (_, i) => String(i + 1)); return nm; }
function scBus(c) {
  const m = typeof IO === 'undefined' ? null : SCP.src === 'in' ? IO.inMap : IO.outMap;
  return m && m.length > c ? m[c] + 1 : c + 1;
}
function scKind() {
  const k = typeof IO === 'undefined' ? 'stereo' : (IO.key || 'stereo');
  if (/^ambi/.test(k)) return 'ambi';
  if (k === 'mono' || SCP.n === 1) return 'mono';
  if (k === 'stereo' && SCP.n === 2) return 'stereo';
  if (k === 'discrete') return 'line';
  return 'speakers';
}
// azimut (positivo a sinistra) ed elevazione in gradi, null per l'LFE
const SPK = {
  stereo: [[30, 0], [-30, 0]], quad: [[45, 0], [-45, 0], [135, 0], [-135, 0]],
  '5.1': [[30, 0], [-30, 0], [0, 0], null, [110, 0], [-110, 0]],
  '7.1': [[30, 0], [-30, 0], [0, 0], null, [90, 0], [-90, 0], [150, 0], [-150, 0]],
  '7.1.4': [[30, 0], [-30, 0], [0, 0], null, [90, 0], [-90, 0], [150, 0], [-150, 0], [45, 45], [-45, 45], [135, 45], [-135, 45]],
  octo: [[22.5, 0], [-22.5, 0], [67.5, 0], [-67.5, 0], [112.5, 0], [-112.5, 0], [157.5, 0], [-157.5, 0]],
};

// ---------------------------------------------------------------- ingresso dei dati
function b64bytes(s) { const t = atob(s), b = new Uint8Array(t.length); for (let i = 0; i < t.length; i++) b[i] = t.charCodeAt(i); return b; }
function scopeEvent(ev) {
  const f32 = s => { const b = b64bytes(s || ''); return new Float32Array(b.buffer, 0, b.length >> 2); };
  scIngest({ sr: ev.sr, n: ev.n, rows: ev.rows, cols: ev.cols, gc: ev.gc, gm: ev.gm, w: f32(ev.w), s: b64bytes(ev.s || ''), c: f32(ev.c), g: f32(ev.g) });
}
function scIngest(d) {
  if (d.n !== SCP.n || d.rows !== SCP.rows || !SCP.sono.length) { SCP.rows = d.rows; scReset(d.n); }
  SCP.sr = d.sr || SCP.sr;
  const n = d.n, dt = 0.033;
  // forma d'onda: [colonna][sorgente][canale][min, max]
  for (let k = 0; k < d.cols; k++)
    for (let s = 0; s < 2; s++)
      for (let c = 0; c < n; c++) {
        const o = ((k * 2 + s) * n + c) * 2, a = SCP.wave[s][c];
        a.push(d.w[o], d.w[o + 1]); if (a.length > WCOLS * 2) a.splice(0, a.length - WCOLS * 2);
      }
  // spettri della sorgente scelta: sonogramma a ogni evento, spettrogramma col massimo di 0,1 s
  const si = SCP.src === 'in' ? 0 : 1, rows = d.rows;
  if (d.s.length >= 2 * n * rows) {
    if (!SCP.sgAcc) SCP.sgAcc = new Uint8Array(n * rows);
    for (let c = 0; c < n; c++) {
      const col = d.s.subarray((si * n + c) * rows, (si * n + c + 1) * rows);
      pushColumn(SCP.sono[c], col, CM_SONO);
      for (let r = 0; r < rows; r++) SCP.sgAcc[c * rows + r] = Math.max(SCP.sgAcc[c * rows + r], col[r]);
    }
    SCP.sgT += dt;
    if (SCP.sgT >= 60 / SG_COLS) { SCP.sgT -= 60 / SG_COLS; for (let c = 0; c < n; c++) pushColumn(SCP.spectro[c], SCP.sgAcc.subarray(c * rows, (c + 1) * rows), CM_SG); SCP.sgAcc.fill(0); }
  }
  // covarianza smussata (circa 150 ms)
  for (let s = 0; s < 2; s++) {
    const m = d.c.subarray(s * n * n, (s + 1) * n * n);
    if (!SCP.cov[s]) SCP.cov[s] = Float32Array.from(m);
    else for (let i = 0; i < n * n; i++) SCP.cov[s][i] += (m[i] - SCP.cov[s][i]) * 0.2;
  }
  // goniometro (primi due canali)
  if (d.gc === 2 && d.gm > 0) {
    for (let s = 0; s < 2; s++) { const o = s * 2 * d.gm; SCP.gonPts[s] = [d.g.subarray(o, o + d.gm), d.g.subarray(o + d.gm, o + 2 * d.gm)]; }
  }
  // storie (10 s): correlazione media e diffusione
  const C = SCP.cov[si], nn = n;
  if (C) {
    let acc = 0, cnt = 0;
    const lfe = scKind() === 'speakers' && /^(5|7)/.test(IO.key || '') ? 3 : -1;
    for (let a = 0; a < nn; a++) for (let b = a + 1; b < nn; b++) {
      if (a === lfe || b === lfe) continue;
      const den = Math.sqrt(C[a * nn + a] * C[b * nn + b]);
      if (den > 1e-12) { acc += C[a * nn + b] / den; cnt++; }
    }
    const corr = cnt ? acc / cnt : 1;
    SCP.corrHist.push(corr); if (SCP.corrHist.length > 300) SCP.corrHist.shift();
    SCP.last.corr = corr;
    if (scKind() === 'ambi' && nn >= 4) {
      const ix = C[3], iy = C[1], iz = C[2], E = (C[0] + C[nn + 1] + C[2 * nn + 2] + C[3 * nn + 3]) / 2, I = Math.hypot(ix, iy, iz);
      const psi = E > 1e-12 ? Math.min(1, Math.max(0, 1 - I / E)) : 1;
      SCP.last.diff = psi; SCP.last.az = Math.atan2(iy, ix) * 180 / Math.PI; SCP.last.el = Math.atan2(iz, Math.hypot(ix, iy)) * 180 / Math.PI;
      SCP.last.energy = E;
      SCP.diffHist.push(psi); if (SCP.diffHist.length > 300) SCP.diffHist.shift();
    }
  }
}
function pushColumn(cv, col, cm) {
  const g = cv.getContext('2d'), rows = cv.height;
  g.drawImage(cv, -1, 0);
  const img = g.createImageData(1, rows);
  for (let r = 0; r < rows; r++) {
    const v = col[r] * 3, o = (rows - 1 - r) * 4;
    img.data[o] = cm[v]; img.data[o + 1] = cm[v + 1]; img.data[o + 2] = cm[v + 2]; img.data[o + 3] = 255;
  }
  g.putImageData(img, cv.width - 1, 0);
}

// ---------------------------------------------------------------- riquadri (uno per canale)
function scTiles(x0, y0, W, Hh) {
  const n = SCP.n;
  if (SCP.solo >= 0 && SCP.solo < n) return [{ c: SCP.solo, x: x0, y: y0, w: W, h: Hh }];
  const cols = n <= 2 ? 1 : n <= 4 ? 2 : n === 6 || n === 9 ? 3 : n <= 8 ? 4 : n <= 12 ? 4 : 4, rows = Math.ceil(n / cols), gap = 4;
  const tw = (W - gap * (cols - 1)) / cols, th = (Hh - gap * (rows - 1)) / rows;
  return Array.from({ length: n }, (_, c) => ({ c, x: x0 + (c % cols) * (tw + gap), y: y0 + Math.floor(c / cols) * (th + gap), w: tw, h: th }));
}
function tileLabel(g, t) {
  const nm = scNames()[t.c];
  g.font = '700 10px "SF Mono", Menlo, monospace'; g.textAlign = 'left';
  const s = `${nm} · ${scBus(t.c)}`, w = g.measureText(s).width + 10;
  g.fillStyle = 'rgba(6,8,10,.72)'; g.fillRect(t.x + 2, t.y + 2, w, 15);
  g.fillStyle = GOLD; g.fillText(s, t.x + 7, t.y + 13);
}

// ---------------------------------------------------------------- disegno
let SC_CTX = null;
function scDraw() {
  const cv = document.getElementById('scope'); if (!cv || cv.offsetParent === null) return;
  const g = SC_CTX || (SC_CTX = cv.getContext('2d')), k = cv.width / SC_W;
  g.setTransform(k, 0, 0, k, 0, 0);
  g.fillStyle = '#06080a'; g.fillRect(0, 0, SC_W, SC_H);
  if (SCP.view === 'field') drawField(g);
  else if (SCP.view === 'wave') drawWave(g);
  else drawTF(g, SCP.view === 'sono');
  // vetro
  const gl = g.createLinearGradient(0, 0, 0, SC_H); gl.addColorStop(0, 'rgba(255,255,255,.05)'); gl.addColorStop(0.3, 'rgba(255,255,255,0)');
  g.fillStyle = gl; g.fillRect(0, 0, SC_W, SC_H);
}
function timeAxis(g, x0, W, secs) {
  g.fillStyle = DIM; g.font = '600 9.5px "SF Mono", Menlo, monospace'; g.textAlign = 'center';
  const step = secs > 30 ? 10 : 2;
  for (let s = 0; s <= secs; s += step) {
    const x = x0 + W - s / secs * W;
    g.fillText(s === 0 ? 'NOW' : '-' + s + ' s', Math.min(x0 + W - 14, Math.max(x0 + 16, x)), SC_H - 4);
  }
}
const FT = [[100, '100'], [1000, '1k'], [10000, '10k']], FT2 = [[50, '50'], [100, '100'], [200, '200'], [500, '500'], [1000, '1k'], [2000, '2k'], [5000, '5k'], [10000, '10k']];
function drawTF(g, sono) {
  const L = 40, T = 4, W = SC_W - L - 6, Hh = SC_H - T - 16;
  g.imageSmoothingEnabled = true;
  for (const t of scTiles(L, T, W, Hh)) {
    g.drawImage((sono ? SCP.sono : SCP.spectro)[t.c], t.x, t.y, t.w, t.h);
    g.strokeStyle = 'rgba(217,164,65,.22)'; g.lineWidth = 1; g.strokeRect(t.x + 0.5, t.y + 0.5, t.w - 1, t.h - 1);
    const ticks = t.h >= 120 ? FT2 : t.h >= 44 ? FT : [];
    g.font = '600 9px "SF Mono", Menlo, monospace'; g.textAlign = 'right';
    for (const [f, s] of ticks) {
      const y = t.y + t.h - Math.log(f / 20) / Math.log(1000) * t.h;
      g.strokeStyle = GRID; g.beginPath(); g.moveTo(t.x, y); g.lineTo(t.x + t.w, y); g.stroke();
      if (t.x - L < 2) { g.fillStyle = DIM; g.fillText(s, L - 5, y + 3); }
    }
    tileLabel(g, t);
  }
  timeAxis(g, L, W, sono ? 10 : 60);
  scCorner(g, (sono ? 'SONOGRAM' : 'SPECTROGRAM') + ' · ' + SCP.src.toUpperCase());
}
function drawWave(g) {
  const L = 40, T = 4, W = SC_W - L - 6, Hh = SC_H - T - 16;
  const si = SCP.src === 'in' ? 0 : 1;
  for (const t of scTiles(L, T, W, Hh)) {
    g.fillStyle = '#080a0c'; g.fillRect(t.x, t.y, t.w, t.h);
    g.strokeStyle = 'rgba(217,164,65,.22)'; g.lineWidth = 1; g.strokeRect(t.x + 0.5, t.y + 0.5, t.w - 1, t.h - 1);
    const y0 = t.y + t.h / 2, a = t.h / 2 - 3;
    g.strokeStyle = GRID; g.beginPath(); g.moveTo(t.x, y0); g.lineTo(t.x + t.w, y0); g.stroke();
    const bars = (arr, col) => {
      const n = arr.length / 2; if (!n) return;
      const sx = t.w / WCOLS, x0 = t.x + t.w - n * sx;
      g.fillStyle = col;
      for (let i = 0; i < n; i++) { const mn = Math.max(-1, arr[i * 2]), mx = Math.min(1, arr[i * 2 + 1]); g.fillRect(x0 + i * sx, y0 - mx * a, Math.max(1, sx), Math.max(1, (mx - mn) * a)); }
    };
    if (si === 1) bars(SCP.wave[0][t.c] || [], 'rgba(239,230,214,.16)');  // ingresso dietro, in grigio
    bars(SCP.wave[si][t.c] || [], si === 1 ? 'rgba(240,195,106,.85)' : 'rgba(239,230,214,.7)');
    if (t.x - L < 2 && t.h >= 40) { g.fillStyle = DIM; g.font = '600 9px "SF Mono", Menlo, monospace'; g.textAlign = 'right'; g.fillText('0', L - 5, y0 + 3); }
    tileLabel(g, t);
  }
  timeAxis(g, L, W, 10);
  scCorner(g, 'WAVEFORM · ' + (si === 1 ? 'OUT (IN BEHIND)' : 'IN'));
}
function scCorner(g, s) {
  if (SCP.n > 2 && SCP.solo < 0) return;  // con i riquadri la vista la dice il tasto acceso
  g.font = '700 9.5px Arial'; g.textAlign = 'right';
  const w = g.measureText(s).width + 12;
  g.fillStyle = 'rgba(6,8,10,.72)'; g.fillRect(SC_W - 8 - w, 6, w, 15);
  g.fillStyle = 'rgba(239,230,214,.6)'; g.fillText(s, SC_W - 14, 17);
}

// ---------------------------------------------------------------- FIELD
function drawField(g) {
  const kind = scKind(), si = SCP.src === 'in' ? 0 : 1;
  if (kind === 'stereo') drawGonio(g, si);
  else if (kind === 'ambi') drawAmbi(g, si);
  else if (kind === 'mono') drawMono(g, si);
  else if (kind === 'line') drawLine(g, si);
  else drawSpeakers(g, si);
  if (SCP.n > 1) drawMatrix(g, si, SC_W - 196, 8, 150);
}
function chanDb(C, c) { const n = SCP.n; return C ? 10 * Math.log10(Math.max(1e-12, C[c * n + c])) : -120; }
function drawMono(g, si) {
  const C = SCP.cov[si], db = chanDb(C, 0);
  const X = 60, Y = 30, W = SC_W - 120, Hh = SC_H - 70;
  g.strokeStyle = GRID; g.strokeRect(X, Y, W, Hh);
  g.fillStyle = GOLD; g.fillRect(X, Y + Hh / 2 - 8, W * Math.max(0, (db + 60) / 60), 16);
  g.fillStyle = TXT; g.font = '700 22px "SF Mono", Menlo, monospace'; g.textAlign = 'left'; g.fillText((db < -99 ? '-inf' : db.toFixed(1)) + ' dB RMS', X, Y + Hh + 30);
}
function drawGonio(g, si) {
  const gc = SCP.gon, gg = gc.getContext('2d'), S = gc.width, c = S / 2;
  gg.fillStyle = 'rgba(6,8,10,.26)'; gg.fillRect(0, 0, S, S);
  const [l, r] = SCP.gonPts[si] || [];
  if (l && l.length) {
    let pk = 1e-6; for (let i = 0; i < l.length; i++) pk = Math.max(pk, Math.abs(l[i]), Math.abs(r[i]));
    const sc = c * 0.9 / Math.max(0.25, pk);
    gg.fillStyle = 'rgba(240,195,106,.6)';
    for (let i = 0; i < l.length; i++) { const m = (l[i] + r[i]) * 0.7071, s = (l[i] - r[i]) * 0.7071; gg.fillRect(c - s * sc, c - m * sc, 1.8, 1.8); }
  }
  const box = SC_H - 16, gx = 30, gy = 8;
  g.drawImage(gc, gx, gy, box, box);
  g.strokeStyle = GRID; g.lineWidth = 1;
  g.beginPath(); g.arc(gx + box / 2, gy + box / 2, box / 2 - 2, 0, Math.PI * 2); g.stroke();
  g.beginPath(); g.moveTo(gx + box / 2, gy); g.lineTo(gx + box / 2, gy + box); g.moveTo(gx, gy + box / 2); g.lineTo(gx + box, gy + box / 2); g.stroke();
  g.fillStyle = DIM; g.font = '700 9.5px Arial'; g.textAlign = 'center';
  g.fillText('M', gx + box / 2, gy + 12); g.fillText('L', gx + 30, gy + 30); g.fillText('R', gx + box - 30, gy + 30);
  // storia della correlazione
  const X = gx + box + 46, Y = 24, W = SC_W - X - 360, Hh = SC_H - 54;
  histGraph(g, X, Y, W, Hh, SCP.corrHist, -1, 1, T_('CORRELATION · 10 s', 'CORRELAZIONE · 10 s'), [1, 0.5, 0, -0.5, -1], GOLD);
  const C = SCP.cov[si], dl = chanDb(C, 0), dr = chanDb(C, 1);
  readouts(g, SC_W - 336, [[T_('CORR', 'CORR'), sgn(SCP.last.corr), SCP.last.corr < 0], ['BALANCE', bal(dl, dr), false]]);
}
const T_ = (en, it) => (typeof IT !== 'undefined' && IT) ? it : en;
const sgn = v => v == null ? '--' : (v >= 0 ? '+' : '') + v.toFixed(2);
const bal = (dl, dr) => { const b = dr - dl; return (Math.abs(b) < 0.05 || dl < -100 ? '0.0' : (b > 0 ? 'R ' : 'L ') + Math.abs(b).toFixed(1)) + ' dB'; };
function histGraph(g, X, Y, W, Hh, arr, lo, hi, title, ticks, col) {
  g.strokeStyle = GRID; g.lineWidth = 1; g.font = '600 9px "SF Mono", Menlo, monospace';
  for (const v of ticks) { const y = Y + (hi - v) / (hi - lo) * Hh; g.beginPath(); g.moveTo(X, y); g.lineTo(X + W, y); g.stroke(); g.fillStyle = DIM; g.textAlign = 'right'; g.fillText((v > 0 && lo < 0 ? '+' : '') + v, X - 5, y + 3); }
  g.strokeStyle = col; g.lineWidth = 1.8; g.beginPath();
  arr.forEach((v, i) => { const x = X + W - (arr.length - 1 - i) / 299 * W, y = Y + (hi - Math.max(lo, Math.min(hi, v))) / (hi - lo) * Hh; i ? g.lineTo(x, y) : g.moveTo(x, y); });
  g.stroke(); g.lineWidth = 1;
  g.fillStyle = TXT; g.textAlign = 'left'; g.font = '700 9.5px Arial'; g.fillText(title, X, Y - 9);
}
function readouts(g, X, list) {
  list.forEach(([lab, val, bad], i) => {
    const y = 26 + i * 62;
    g.fillStyle = DIM; g.font = '700 9.5px Arial'; g.textAlign = 'left'; g.fillText(lab, X, y);
    g.fillStyle = bad ? '#e0503a' : GOLD; g.font = '700 21px "SF Mono", Menlo, monospace'; g.fillText(val, X, y + 25);
  });
}
function drawSpeakers(g, si) {
  const C = SCP.cov[si], n = SCP.n, names = scNames();
  const cx = 120, cy = SC_H / 2 + 2, R = SC_H / 2 - 22;
  g.strokeStyle = GRID; g.lineWidth = 1;
  g.beginPath(); g.arc(cx, cy, R, 0, Math.PI * 2); g.stroke();
  g.setLineDash([3, 4]); g.beginPath(); g.arc(cx, cy, R * 0.55, 0, Math.PI * 2); g.stroke(); g.setLineDash([]);
  g.fillStyle = DIM; g.font = '700 8.5px Arial'; g.textAlign = 'left'; g.fillText(T_('▲ FRONT', '▲ FRONTE'), 12, 16);
  // testa dell'ascoltatore
  g.fillStyle = 'rgba(239,230,214,.25)'; g.beginPath(); g.arc(cx, cy, 6, 0, Math.PI * 2); g.fill(); g.beginPath(); g.moveTo(cx - 3, cy - 5); g.lineTo(cx, cy - 10); g.lineTo(cx + 3, cy - 5); g.fill();
  const pos = SPK[IO.key] || Array.from({ length: n }, (_, i) => [90 - 360 * i / n, 0]);
  let ex = 0, ey = 0, et = 0, mx = -120;
  for (let c = 0; c < n; c++) mx = Math.max(mx, chanDb(C, c));
  for (let c = 0; c < n; c++) {
    const p = pos[c], db = chanDb(C, c), lv = Math.max(0, Math.min(1, (db - mx + 36) / 36)) * (mx > -90 ? 1 : 0);
    if (!p) {  // LFE: barra in basso a destra del cerchio
      g.fillStyle = 'rgba(239,230,214,.15)'; g.fillRect(cx + R + 10, cy + R - 40, 8, 40);
      g.fillStyle = GOLD; g.fillRect(cx + R + 10, cy + R - 40 * lv, 8, 40 * lv);
      g.fillStyle = DIM; g.font = '700 8px Arial'; g.fillText('LFE', cx + R + 14, cy + R + 10);
      continue;
    }
    const rr = p[1] > 20 ? R * 0.55 : R, a = (p[0] + 90) * Math.PI / 180, x = cx + rr * Math.cos(a), y = cy - rr * Math.sin(a);
    const e = Math.pow(10, db / 10); ex += e * Math.cos(a); ey += e * -Math.sin(a); et += e;
    const glow = g.createRadialGradient(x, y, 0, x, y, 8 + 18 * lv);
    glow.addColorStop(0, `rgba(240,195,106,${0.25 + 0.7 * lv})`); glow.addColorStop(1, 'rgba(240,195,106,0)');
    g.fillStyle = glow; g.beginPath(); g.arc(x, y, 8 + 18 * lv, 0, Math.PI * 2); g.fill();
    g.fillStyle = lv > 0.02 ? GOLD : '#3a3326'; g.beginPath(); g.arc(x, y, 4.5, 0, Math.PI * 2); g.fill();
    g.fillStyle = TXT; g.font = '700 8.5px Arial'; g.textAlign = 'center';
    g.fillText(names[c], x, y + (y < cy ? -9 : 15));
  }
  // vettore d'energia
  if (et > 1e-12) {
    const vx = ex / et, vy = ey / et;
    g.strokeStyle = TEAL; g.lineWidth = 2.4; g.beginPath(); g.moveTo(cx, cy); g.lineTo(cx + vx * R, cy + vy * R); g.stroke(); g.lineWidth = 1;
    SCP.last.spread = 1 - Math.hypot(vx, vy);
    SCP.last.dir = Math.atan2(-vx, -vy) * 180 / Math.PI;
  }
  histGraph(g, 290, 24, SC_W - 290 - 380, SC_H - 54, SCP.corrHist, -1, 1, T_('MEAN CORRELATION · 10 s', 'CORRELAZIONE MEDIA · 10 s'), [1, 0, -1], GOLD);
  readouts(g, SC_W - 336, [[T_('CORR', 'CORR'), sgn(SCP.last.corr), false], [T_('SPREAD', 'AVVOLGIMENTO'), SCP.last.spread == null ? '--' : Math.round(SCP.last.spread * 100) + ' %', false]]);
}
function drawLine(g, si) {
  // schiera WFS o canali discreti: barre in fila, dal primo all'ultimo
  const C = SCP.cov[si], n = SCP.n, X = 30, Y = 22, W = 220, Hh = SC_H - 58, bw = W / n;
  let mx = -120; for (let c = 0; c < n; c++) mx = Math.max(mx, chanDb(C, c));
  for (let c = 0; c < n; c++) {
    const lv = Math.max(0, Math.min(1, (chanDb(C, c) - mx + 36) / 36)) * (mx > -90 ? 1 : 0);
    g.fillStyle = 'rgba(239,230,214,.08)'; g.fillRect(X + c * bw + 1, Y, bw - 2, Hh);
    g.fillStyle = GOLD; g.fillRect(X + c * bw + 1, Y + Hh * (1 - lv), bw - 2, Hh * lv);
    if (bw >= 12 || c % 2 === 0) { g.fillStyle = DIM; g.font = '600 8px "SF Mono", Menlo, monospace'; g.textAlign = 'center'; g.fillText(String(c + 1), X + c * bw + bw / 2, Y + Hh + 12); }
  }
  g.fillStyle = TXT; g.font = '700 9.5px Arial'; g.textAlign = 'left'; g.fillText(T_('ARRAY · LEVEL PER CHANNEL', 'SCHIERA · LIVELLO PER CANALE'), X, Y - 8);
  histGraph(g, 290, 24, SC_W - 290 - 380, SC_H - 54, SCP.corrHist, -1, 1, T_('MEAN CORRELATION · 10 s', 'CORRELAZIONE MEDIA · 10 s'), [1, 0, -1], GOLD);
  readouts(g, SC_W - 336, [[T_('CORR', 'CORR'), sgn(SCP.last.corr), false]]);
}
// Ambisonics: potenza per direzione (fascio max-rE), mappa equirettangolare con il fronte al centro
function shBasis(az, el, order) {
  const x = Math.cos(el) * Math.cos(az), y = Math.cos(el) * Math.sin(az), z = Math.sin(el), r3 = Math.sqrt(3), r15 = Math.sqrt(15);
  const v = [1, y, z, x];
  if (order >= 2) v.push(r3 * x * y, r3 * y * z, (3 * z * z - 1) / 2, r3 * x * z, r3 / 2 * (x * x - y * y));
  if (order >= 3) v.push(Math.sqrt(5 / 8) * y * (3 * x * x - y * y), r15 * x * y * z, Math.sqrt(3 / 8) * y * (5 * z * z - 1), z * (5 * z * z - 3) / 2,
    Math.sqrt(3 / 8) * x * (5 * z * z - 1), r15 / 2 * z * (x * x - y * y), Math.sqrt(5 / 8) * x * (x * x - 3 * y * y));
  return v;
}
const MAP_W = 72, MAP_H = 36;
function drawAmbi(g, si) {
  const n = SCP.n, order = n >= 16 ? 3 : n >= 9 ? 2 : 1, ns = (order + 1) * (order + 1), C = SCP.cov[si];
  if (SCP.shOrder !== order) {
    const gl = [[1, 0.577], [1, 0.775, 0.4], [1, 0.861, 0.612, 0.305]][order - 1];
    SCP.shW = [];
    for (let j = 0; j < MAP_H; j++) for (let i = 0; i < MAP_W; i++) {
      const az = Math.PI - 2 * Math.PI * (i + 0.5) / MAP_W, el = Math.PI / 2 - Math.PI * (j + 0.5) / MAP_H;  // sinistra a sinistra, fronte al centro
      const y = shBasis(az, el, order);
      SCP.shW.push(Float32Array.from(y.slice(0, ns).map((v, k) => v * gl[Math.floor(Math.sqrt(k + 1e-9))] * (2 * Math.floor(Math.sqrt(k + 1e-9)) + 1))));
    }
    SCP.map = mkCanvas(MAP_W, MAP_H); SCP.mapImg = SCP.map.getContext('2d').createImageData(MAP_W, MAP_H); SCP.shOrder = order;
  }
  const X = 30, Y = 22, W = 300, Hh = 150;
  if (C) {
    const P = new Float32Array(MAP_W * MAP_H); let mx = 1e-14;
    for (let d = 0; d < P.length; d++) {
      const w = SCP.shW[d]; let p = 0;
      for (let a = 0; a < ns; a++) { let s = 0; const ra = a * n; for (let b = 0; b < ns; b++) s += C[ra + b] * w[b]; p += w[a] * s; }
      P[d] = Math.max(0, p); if (P[d] > mx) mx = P[d];
    }
    const img = SCP.mapImg.data;
    for (let d = 0; d < P.length; d++) {
      const v = Math.round(Math.max(0, Math.min(1, (10 * Math.log10(P[d] / mx + 1e-12) + 18) / 18)) * 255) * 3;
      img[d * 4] = CM_MAP[v]; img[d * 4 + 1] = CM_MAP[v + 1]; img[d * 4 + 2] = CM_MAP[v + 2]; img[d * 4 + 3] = 255;
    }
    SCP.map.getContext('2d').putImageData(SCP.mapImg, 0, 0);
  }
  g.imageSmoothingEnabled = true; g.drawImage(SCP.map, X, Y, W, Hh);
  g.strokeStyle = GRID; g.lineWidth = 1; g.strokeRect(X + 0.5, Y + 0.5, W - 1, Hh - 1);
  g.font = '700 8.5px Arial'; g.textAlign = 'center'; g.fillStyle = DIM;
  for (const [az, s] of [[180, 'BACK'], [90, 'LEFT'], [0, 'FRONT'], [-90, 'RIGHT'], [-180, 'BACK']]) {
    const x = X + (180 - az) / 360 * W;
    g.strokeStyle = GRID; g.beginPath(); g.moveTo(x, Y); g.lineTo(x, Y + Hh); g.stroke();
    g.fillText(T_(s, { BACK: 'DIETRO', LEFT: 'SINISTRA', FRONT: 'FRONTE', RIGHT: 'DESTRA' }[s]), Math.min(X + W - 16, Math.max(X + 16, x)), Y + Hh + 12);
  }
  g.beginPath(); g.moveTo(X, Y + Hh / 2); g.lineTo(X + W, Y + Hh / 2); g.stroke();
  g.textAlign = 'right'; g.fillText(T_('UP', 'SU'), X - 4, Y + 8); g.fillText(T_('DOWN', 'GIÙ'), X - 4, Y + Hh);
  g.fillStyle = TXT; g.textAlign = 'left'; g.font = '700 9.5px Arial';
  g.fillText(T_('AMBISONICS ORDER ', 'AMBISONICS ORDINE ') + order + T_(' · ENERGY BY DIRECTION', ' · ENERGIA PER DIREZIONE'), X, Y - 8);
  // direzione dell'intensita'
  if (SCP.last.az != null && SCP.last.diff < 0.98) {
    const x = X + (180 - SCP.last.az) / 360 * W, y = Y + (90 - SCP.last.el) / 180 * Hh;
    g.strokeStyle = TEAL; g.lineWidth = 2; g.beginPath(); g.arc(x, y, 7, 0, Math.PI * 2); g.stroke(); g.lineWidth = 1;
  }
  histGraph(g, X + W + 44, 24, SC_W - (X + W + 44) - 380, SC_H - 54, SCP.diffHist, 0, 1, T_('DIFFUSENESS · 10 s', 'DIFFUSIONE · 10 s'), [1, 0.5, 0], TEAL);
  readouts(g, SC_W - 336, [[T_('DIFFUSE', 'DIFFUSIONE'), SCP.last.diff == null ? '--' : Math.round(SCP.last.diff * 100) + ' %', false],
    [T_('DIRECTION', 'DIREZIONE'), SCP.last.az == null ? '--' : Math.round(SCP.last.az) + '° ' + Math.round(SCP.last.el) + '°', false]]);
}
// matrice delle correlazioni fra i canali (oro +1, notte 0, verde acqua -1)
function drawMatrix(g, si, X, Y, S) {
  const C = SCP.cov[si], n = SCP.n, names = scNames(), cs = S / n;
  g.fillStyle = TXT; g.textAlign = 'left'; g.font = '700 9.5px Arial'; g.fillText(T_('CORRELATION MATRIX', 'MATRICE DI CORRELAZIONE'), X - 10, Y + 6);
  const y0 = Y + 16, x0 = X + 30;
  for (let a = 0; a < n; a++) for (let b = 0; b < n; b++) {
    let r = 0;
    if (C) { const den = Math.sqrt(C[a * n + a] * C[b * n + b]); r = den > 1e-12 ? C[a * n + b] / den : 0; }
    g.fillStyle = r >= 0 ? `rgba(240,195,106,${0.08 + 0.92 * r})` : `rgba(95,214,198,${0.08 + 0.92 * -r})`;
    g.fillRect(x0 + b * cs + 0.5, y0 + a * cs + 0.5, cs - 1, cs - 1);
  }
  if (cs >= 9) {
    g.font = `600 ${Math.min(9, cs - 1)}px "SF Mono", Menlo, monospace`; g.fillStyle = DIM; g.textAlign = 'right';
    for (let a = 0; a < n; a++) g.fillText(names[a], x0 - 3, y0 + a * cs + cs / 2 + 3);
  }
}

// ---------------------------------------------------------------- prova nel browser: colpi ogni 1,2 s e code decorrelate
const DEMO_SC = { t: 0, seed: 3, st: [] };
function demoScope(dt, V) {
  const n = (typeof IO !== 'undefined' && IO.channels) || SCP.n || 2, sr = 48000, N = Math.round(sr * dt), rows = SCP.rows || 160;
  const rnd = () => { DEMO_SC.seed = (DEMO_SC.seed * 16807) % 2147483647; return DEMO_SC.seed / 1073741823.5 - 1; };
  if (DEMO_SC.st.length !== n) DEMO_SC.st = Array.from({ length: n }, () => [0, 0]);
  const ambi = scKind() === 'ambi', rt = Math.max(0.2, (Math.round(V.engine) === 1 ? 2.2 * V.irDecay : V.decay));
  const ins = Array.from({ length: n }, () => new Float32Array(N)), outs = Array.from({ length: n }, () => new Float32Array(N));
  const dir = ambi ? shBasis(0.6, 0.15, 3) : null, mix = V.mix / 100;
  for (let i = 0; i < N; i++) {
    const t = DEMO_SC.t; DEMO_SC.t += 1 / sr;
    const ph = t % 1.2, hit = ph < 0.03 ? Math.sin(2 * Math.PI * 220 * t) * 0.4 * (1 - ph / 0.03) : 0;
    const tail = ph > V.preDelay / 1000 ? Math.exp(-6.9 * (ph - V.preDelay / 1000) / rt) * 0.25 : 0;
    for (let c = 0; c < n; c++) {
      const st = DEMO_SC.st[c], w = rnd(); st[0] = st[0] * 0.6 + w * 0.4;  // rumore un po' scuro, diverso per canale
      const dry = ambi ? hit * dir[c] : (c === 0 || c === 2 ? hit : hit * 0.3);
      const wet = st[0] * tail * (ambi ? (c === 0 ? 1 : 0.58) : 1);
      ins[c][i] = dry; outs[c][i] = V.active > 0.5 ? dry * (1 - mix) + wet * mix * 2 : dry;
    }
  }
  // stesso formato del nucleo
  const spc = sr * 10 / WCOLS; DEMO_SC.acc = DEMO_SC.acc || { k: 0, mn: [], mx: [] };
  const A = DEMO_SC.acc; if (A.mn.length !== 2 * n) { A.mn = new Array(2 * n).fill(1e9); A.mx = new Array(2 * n).fill(-1e9); }
  const w = []; let cols = 0;
  for (let i = 0; i < N; i++) {
    for (let s = 0; s < 2; s++) for (let c = 0; c < n; c++) { const x = (s ? outs : ins)[c][i], j = s * n + c; if (x < A.mn[j]) A.mn[j] = x; if (x > A.mx[j]) A.mx[j] = x; }
    if (++A.k >= spc) { A.k -= spc; for (let j = 0; j < 2 * n; j++) { w.push(A.mn[j], A.mx[j]); A.mn[j] = 1e9; A.mx[j] = -1e9; } cols++; }
  }
  const c2 = new Float32Array(2 * n * n);
  for (let s = 0; s < 2; s++) { const X = s ? outs : ins; for (let a = 0; a < n; a++) for (let b = a; b < n; b++) { let acc = 0; for (let i = 0; i < N; i++) acc += X[a][i] * X[b][i]; c2[s * n * n + a * n + b] = c2[s * n * n + b * n + a] = acc / N; } }
  // spettri: dal livello del canale, una forma tipica (l'analisi vera la fa il nucleo)
  const sp = new Uint8Array(2 * n * rows);
  for (let s = 0; s < 2; s++) for (let c = 0; c < n; c++) {
    const e = c2[s * n * n + c * n + c], db = 10 * Math.log10(e + 1e-12);
    for (let r = 0; r < rows; r++) { const f = 20 * Math.pow(1000, r / rows), shape = -12 * Math.log10(f / 300) ** 2 * (f < 300 ? 0.4 : 1) - 0.004 * f / 10; sp[(s * n + c) * rows + r] = Math.max(0, Math.min(255, (db + shape + 100 + rnd() * 4) / 110 * 255)); }
  }
  const gm = Math.min(512, N), gg = new Float32Array(2 * 2 * gm), step = Math.max(1, Math.floor(N / gm));
  if (n >= 2) for (let s = 0; s < 2; s++) for (let c = 0; c < 2; c++) for (let i = 0; i < gm; i++) gg[(s * 2 + c) * gm + i] = (s ? outs : ins)[c][Math.min(N - 1, i * step)];
  scIngest({ sr, n, rows, cols, gc: n >= 2 ? 2 : 1, gm: n >= 2 ? gm : 0, w: Float32Array.from(w), s: sp, c: c2, g: gg });
}

// ---------------------------------------------------------------- comandi dell'unita'
function scBuild() {
  scReset(2);
  const sel = document.getElementById('scopeSel');
  sel.innerHTML = '<div class="klabel">DISPLAY</div><div class="vgrid"></div>';
  const grid = sel.querySelector('.vgrid');
  const views = [['field', 'FIELD'], ['wave', 'WAVE'], ['spectro', 'SPECTRO'], ['sono', 'SONO']];
  views.forEach(([k, t]) => {
    const b = document.createElement('button'); b.className = 'vbtn'; b.dataset.v = k; b.innerHTML = `<i></i>${t}`;
    b.onclick = () => { setView(k); if (typeof saveUi === 'function') saveUi(); };
    grid.append(b);
  });
  const setView = v => {
    SCP.view = v;
    grid.querySelectorAll('.vbtn').forEach(b => b.classList.toggle('on', b.dataset.v === v));
    if (typeof UI !== 'undefined') UI.scopeView = v;
  };
  const srcBox = document.getElementById('scopeSrc');
  const setSrc = k => { SCP.src = k; srcBox.querySelectorAll('button').forEach(x => x.classList.toggle('on', x.dataset.s === k)); if (typeof UI !== 'undefined') UI.scopeSrc = k; };
  [['in', 'IN'], ['out', 'OUT']].forEach(([k, t]) => {
    const b = document.createElement('button'); b.textContent = t; b.dataset.s = k;
    b.onclick = () => { setSrc(k); if (typeof saveUi === 'function') saveUi(); };
    srcBox.append(b);
  });
  // un clic su un riquadro lo ingrandisce, un altro clic torna a tutti i canali
  const cv = document.getElementById('scope');
  cv.addEventListener('click', e => {
    if (SCP.view === 'field' || SCP.n < 2) return;
    if (SCP.solo >= 0) { SCP.solo = -1; return; }
    const r = cv.getBoundingClientRect(), x = (e.clientX - r.left) / r.width * SC_W, y = (e.clientY - r.top) / r.height * SC_H;
    for (const t of scTiles(40, 4, SC_W - 46, SC_H - 20)) if (x >= t.x && x <= t.x + t.w && y >= t.y && y <= t.y + t.h) { SCP.solo = t.c; break; }
  });
  setView(SCP.view); setSrc(SCP.src);
  return { setView, setSrc };
}
