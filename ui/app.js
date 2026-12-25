// FCP NAVATA - pannello del riverbero. Parla con il plugin (o con l'app) attraverso window.navata:
//   pannello -> nucleo: send({type:'set', id, value}) / {type:'begin'|'end', id} (gesti per l'automazione della DAW)
//                       {type:'ui', data} (memorie A-D e preset) / {type:'format', key} / {type:'order', in, out}
//                       {type:'loadIr', path} / {type:'clearIr'} / {type:'listIrs'} / {type:'curve'}
//   nucleo -> pannello: {type:'params', values} / {type:'meters', m} / {type:'ui', data} / {type:'layout', ...}
//                       {type:'ir', loaded, name, rt, rtBand, sources, mics, seconds, fs, error} / {type:'irs', items}
//                       {type:'curve', dt, low, mid, high, seconds} (energia per bande, in dB, blocchi di 20 ms)
// Aperto da solo in un browser (senza window.navata) mostra una prova con curve e misure calcolate qui.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';

// ---------------------------------------------------------------- parametri (stessi id e intervalli di Reverb.cpp)
const P = {
  active: { min: 0, max: 1, def: 1, steps: 2 },
  engine: { min: 0, max: 2, def: 0, steps: 3 },
  type: { min: 0, max: 8, def: 0, steps: 9 },
  era: { min: 0, max: 2, def: 0, steps: 3 },
  decay: { min: 0.1, max: 30, def: 2.2, unit: 's', log: true },
  preDelay: { min: 0, max: 500, def: 12, unit: 'ms' },
  size: { min: 0, max: 100, def: 50, unit: '%' },
  attack: { min: 0, max: 100, def: 0, unit: '%' },
  diffusion: { min: 0, max: 100, def: 80, unit: '%' },
  bass: { min: 0.25, max: 4, def: 1, unit: 'x', log: true },
  treble: { min: 0.1, max: 2, def: 1, unit: 'x', log: true },
  chorus: { min: 0, max: 100, def: 20, unit: '%' },
  early: { min: -60, max: 6, def: 0, unit: 'dB', centre: 0, cpos: 0.8 },
  late: { min: -60, max: 6, def: 0, unit: 'dB', centre: 0, cpos: 0.8 },
  width: { min: 0, max: 200, def: 100, unit: '%' },
  lowCut: { min: 20, max: 1000, def: 20, unit: 'Hz', log: true },
  highCut: { min: 1000, max: 20000, def: 20000, unit: 'Hz', log: true },
  duck: { min: 0, max: 24, def: 0, unit: 'dB' },
  freeze: { min: 0, max: 1, def: 0, steps: 2 },
  irDecay: { min: 0.25, max: 2, def: 1, unit: 'x', log: true },
  irLength: { min: 5, max: 100, def: 100, unit: '%' },
  mix: { min: 0, max: 100, def: 30, unit: '%' },
  output: { min: -24, max: 12, def: 0, unit: 'dB', centre: 0, cpos: 2 / 3 },
  machine: { min: 0, max: 10, def: 0, steps: 11 },
  // IR e HYBRID
  route: { min: 0, max: 1, def: 0, steps: 2 },
  blend: { min: 0, max: 100, def: 50, unit: '%' },
  irSize: { min: 50, max: 200, def: 100, unit: '%', log: true },
  irReverse: { min: 0, max: 1, def: 0, steps: 2 },
  irLevel: { min: 0, max: 2, def: 0, steps: 3 },
  irParts: { min: 0, max: 1, def: 0, steps: 2 },
  irDirect: { min: -60, max: 6, def: 0, unit: 'dB', centre: 0, cpos: 0.8 },
  irSplit: { min: -100, max: 100, def: 0, unit: 'ms', centre: 0 },
  irEarlyDelay: { min: 0, max: 200, def: 0, unit: 'ms' },
  irTailDelay: { min: 0, max: 200, def: 0, unit: 'ms' },
  erDir: { min: 0, max: 1, def: 0, steps: 2 },
  // INPUT EQ
  eqLowFreq: { min: 20, max: 1000, def: 150, unit: 'Hz', log: true },
  eqLowGain: { min: -18, max: 18, def: 0, unit: 'dB' },
  eqMidFreq: { min: 100, max: 10000, def: 1000, unit: 'Hz', log: true },
  eqMidGain: { min: -18, max: 18, def: 0, unit: 'dB' },
  eqMidQ: { min: 0.3, max: 6, def: 1, unit: 'Q', log: true },
  eqHighFreq: { min: 1000, max: 18000, def: 6000, unit: 'Hz', log: true },
  eqHighGain: { min: -18, max: 18, def: 0, unit: 'dB' },
  // ECHO
  echoOn: { min: 0, max: 1, def: 0, steps: 2 },
  echoRoute: { min: 0, max: 2, def: 0, steps: 3 },
  echoMode: { min: 0, max: 2, def: 0, steps: 3 },
  echoTime: { min: 10, max: 2000, def: 375, unit: 'ms', log: true },
  echoSync: { min: 0, max: 1, def: 0, steps: 2 },
  echoNote: { min: 0, max: 14, def: 5, steps: 15 },
  echoFeedback: { min: 0, max: 110, def: 35, unit: '%' },
  echoLowCut: { min: 20, max: 2000, def: 100, unit: 'Hz', log: true },
  echoHighCut: { min: 500, max: 20000, def: 7000, unit: 'Hz', log: true },
  echoMod: { min: 0, max: 100, def: 10, unit: '%' },
  echoDrive: { min: 0, max: 100, def: 15, unit: '%' },
  echoDuck: { min: 0, max: 24, def: 0, unit: 'dB' },
  echoLevel: { min: -60, max: 6, def: -6, unit: 'dB', centre: 0, cpos: 0.8 },
  // SPECTRAL
  specOn: { min: 0, max: 1, def: 0, steps: 2 },
  specPos: { min: 0, max: 1, def: 1, steps: 2 },
  specFreeze: { min: 0, max: 1, def: 0, steps: 2 },
  specTime: { min: 0, max: 1500, def: 250, unit: 'ms' },
  specTilt: { min: -100, max: 100, def: 0, unit: '%' },
  specSpray: { min: 0, max: 100, def: 0, unit: '%' },
  specFeedback: { min: 0, max: 95, def: 30, unit: '%' },
  specBlur: { min: 0, max: 100, def: 0, unit: '%' },
  specShift: { min: -24, max: 24, def: 0, unit: 'st' },
  specLevel: { min: -60, max: 6, def: -6, unit: 'dB', centre: 0, cpos: 0.8 },
};
const NOTES = ['1/32', '1/16T', '1/16', '1/8T', '1/16D', '1/8', '1/4T', '1/8D', '1/4', '1/2T', '1/4D', '1/2', '1/2D', '1/1', '2/1'];
const NOTE_BEATS = [0.125, 1 / 6, 0.25, 1 / 3, 0.375, 0.5, 2 / 3, 0.75, 1, 4 / 3, 1.5, 2, 3, 4, 8];
// non cambiano con i preset e le memorie: confronto A/B e i due freeze (si suonano dal vivo)
const LIVE = ['active', 'freeze', 'specFreeze'];
const TYPES = [
  ['HALL', 'Concert hall', 'Sala da concerto'], ['PLATE', 'Steel plate', 'Lastra d\'acciaio'], ['ROOM', 'Studio room', 'Stanza di studio'],
  ['CHAMBER', 'Echo chamber', 'Camera d\'eco'], ['CHURCH', 'Stone nave', 'Navata di pietra'], ['AMBIENCE', 'Early field', 'Prime riflessioni'],
  ['SPRING', 'Spring tank', 'Molle'], ['NON-LIN', 'Gated burst', 'Coda tagliata'], ['REVERSE', 'Rising tail', 'Coda al contrario'],
];
const ERAS = ['CLEAN', 'VINTAGE', 'LO-FI'];
// Macchine: sigla (citta' + anno), carattere EN/IT, disegno stilizzato. Cosa le ispira e' scritto solo nel manuale.
const MACHINES = [
  ['NAVATA', 'Modern and clean, the NAVATA voicing', 'Moderno e pulito, la voce di NAVATA'],
  ['LAHR 76', 'The first digital sound: bright, dense, 12 kHz', 'Il primo suono digitale: brillante, denso, 12 kHz'],
  ['WALTHAM 78', 'Dark, grainy, chorused tails', 'Code scure, granulose, con chorus'],
  ['TOKYO 81', 'Warm long lows, built-in delay', 'Bassi lunghi e caldi, ritardo incorporato'],
  ['BURNLEY 82', 'Punchy, strong early energy, dark tails', 'Diretto, prime riflessioni forti, code scure'],
  ['FERRY 82', 'Even and dense, short lows', 'Uniforme e denso, bassi corti'],
  ['MUNICH 82', 'Transparent spaces, narrow band', 'Spazi trasparenti, banda stretta'],
  ['WALTHAM 86', 'Slow bloom, lush moving halls', 'Crescita lenta, hall ricche e mosse'],
  ['FERRY 86', 'Long built-in delay, swept modulation', 'Lungo ritardo incorporato, modulazione a spazzata'],
  ['AARHUS 00', 'Spacious, polished, airy', 'Spazioso, rifinito, arioso'],
  ['ASHLAND 07', 'Natural, open highs, very dense', 'Naturale, alti aperti, densissimo'],
];
// disegni a tratto (viewBox 96 x 44), originali: solo la forma della macchina, nessun logo
function machineArt(i) {
  const R = (x, y, w, h, r = 1.5) => `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}"/>`;
  const C = (x, y, r) => `<circle cx="${x}" cy="${y}" r="${r}"/>`;
  const L = (x1, y1, x2, y2) => `<line x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}"/>`;
  const rack = (y, h) => R(2, y, 92, h, 2) + C(6, y + 4, 1) + C(90, y + 4, 1) + C(6, y + h - 4, 1) + C(90, y + h - 4, 1);
  const disp = (x, y, w, h) => `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="1" class="lit"/>`;
  const keys = (x, y, cols, rows, sz = 3.2, gap = 1.6) => { let o = ''; for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) o += R(x + c * (sz + gap), y + r * (sz + gap), sz, sz, .6); return o; };
  const faders = (x, y, n, h, step) => { let o = ''; for (let k = 0; k < n; k++) { const fx = x + k * step; o += L(fx, y, fx, y + h) + R(fx - 2, y + h * (0.25 + 0.5 * ((k * 7) % 5) / 4), 4, 3, .6); } return o; };
  let b = '';
  switch (i) {
    case 0: // NAVATA: arco di una navata con rosone
      b = `<path d="M30 42 V20 Q48 -2 66 20 V42"/><path d="M38 42 V24 Q48 10 58 24 V42"/>` + C(48, 18, 4) + L(20, 42, 76, 42); break;
    case 1: // LAHR 76: console a colonna con quattro leve
      b = `<path d="M28 42 L34 16 H62 L68 42 Z"/>` + L(34, 16, 30, 10) + L(62, 16, 66, 10) + L(30, 10, 66, 10) +
        [38, 44, 50, 56].map((x, k) => L(x, 13, x + 2, 3 + k % 2 * 2) + C(x + 2, 3 + k % 2 * 2, 1.6)).join('') + disp(40, 22, 16, 5); break;
    case 2: // WALTHAM 78: telaio grande e telecomando a cursori
      b = R(4, 6, 40, 34, 2) + L(8, 14, 40, 14) + L(8, 20, 40, 20) + L(8, 26, 40, 26) + L(8, 32, 40, 32) +
        `<path d="M52 40 L56 12 H90 L94 40 Z"/>` + disp(60, 15, 26, 4) + faders(62, 23, 6, 12, 4.4); break;
    case 3: // TOKYO 81: rack con display e fila di tasti
      b = rack(10, 26) + disp(12, 16, 18, 8) + keys(36, 17, 9, 1, 4, 1.8) + keys(36, 26, 9, 1, 4, 1.8); break;
    case 4: // BURNLEY 82: display grande e tastiera
      b = rack(8, 30) + disp(14, 15, 30, 12) + L(20, 21, 26, 21) + L(30, 21, 38, 21) + keys(54, 13, 5, 4, 3.6, 1.6); break;
    case 5: // FERRY 82: display, due file di tasti quadrati, manopola
      b = rack(10, 26) + disp(11, 15, 14, 6) + keys(30, 15, 8, 2, 4, 1.6) + C(82, 23, 5) + L(82, 23, 84, 19); break;
    case 6: // MUNICH 82: tre grandi manopole e display
      b = rack(8, 30) + disp(12, 18, 16, 8) + [42, 60, 78].map(x => C(x, 23, 6.5) + L(x, 23, x + 3, 18)).join(''); break;
    case 7: // WALTHAM 86: telecomando lungo con display e cursori
      b = `<path d="M10 40 L16 6 H80 L86 40 Z"/>` + disp(22, 10, 52, 6) + faders(26, 20, 6, 15, 8.8); break;
    case 8: // FERRY 86: display, tastiera, grande ruota
      b = rack(10, 26) + disp(11, 15, 22, 7) + keys(38, 14, 6, 3, 3.4, 1.4) + C(80, 23, 8) + C(80, 23, 2) + C(85, 19, .9); break;
    case 9: // AARHUS 00: controller moderno con schermo e cursori
      b = R(14, 2, 68, 40, 3) + `<rect x="19" y="6" width="58" height="18" rx="1" class="lit"/>` + `<path d="M21 19 Q30 9 38 16 T56 13 T75 17"/>` + faders(24, 28, 7, 10, 8); break;
    case 10: // ASHLAND 07: rack sottile, minimale, una manopola
      b = rack(15, 16) + disp(14, 20, 14, 5) + keys(34, 21, 3, 1, 3, 2) + C(72, 23, 5.5) + L(72, 23, 74, 19.5); break;
  }
  return `<svg viewBox="0 0 96 44" fill="none" stroke="currentColor" stroke-width="1.3" stroke-linecap="round" stroke-linejoin="round">${b}</svg>`;
}
const V = {};
for (const k in P) V[k] = P[k].def;

// manopola (0..1) <-> valore. centre/cpos: il valore centre cade alla posizione cpos della corsa.
function toNorm(id, v) {
  const p = P[id];
  let n;
  if (p.log) n = Math.log(v / p.min) / Math.log(p.max / p.min);
  else if (p.centre !== undefined) { const c = p.cpos ?? 0.5; n = v <= p.centre ? c * (v - p.min) / (p.centre - p.min) : c + (1 - c) * (v - p.centre) / (p.max - p.centre); }
  else n = (v - p.min) / (p.max - p.min);
  return Math.min(1, Math.max(0, n));
}
function fromNorm(id, n) {
  const p = P[id];
  n = Math.min(1, Math.max(0, n));
  if (p.log) return p.min * Math.pow(p.max / p.min, n);
  if (p.centre !== undefined) { const c = p.cpos ?? 0.5; return n <= c ? p.min + (p.centre - p.min) * n / c : p.centre + (p.max - p.centre) * (n - c) / (1 - c); }
  return p.min + (p.max - p.min) * n;
}
function fmt(id, v) {
  const p = P[id];
  if (id === 'lowCut' && v < 20.5) return 'OFF';
  if (id === 'highCut' && v > 19900) return 'OFF';
  if ((id === 'early' || id === 'late' || id === 'irDirect') && v <= -59.9) return 'OFF';
  if ((id === 'duck' || id === 'echoDuck') && v < 0.05) return 'OFF';
  if (id === 'echoLowCut' && v < 20.5) return 'OFF';
  if (id === 'echoHighCut' && v > 19900) return 'OFF';
  if ((id === 'echoLevel' || id === 'specLevel') && v <= -59.9) return 'OFF';
  if (id === 'echoNote') return NOTES[Math.round(v)] || '1/8';
  if (p.unit === 'st') return (v > 0.05 ? '+' : '') + v.toFixed(1) + ' st';
  if (p.unit === 'Q') return 'Q ' + v.toFixed(2);
  if (id === 'irSplit') return (v > 0.5 ? '+' : '') + Math.round(v) + ' ms';
  if (id === 'echoTime' && v >= 1000) return (v / 1000).toFixed(2) + ' s';
  if (id === 'specTilt') return (v > 0.5 ? '+' : '') + Math.round(v) + ' %';
  if (p.unit === 'Hz') return v >= 1000 ? (v / 1000).toFixed(v >= 10000 ? 1 : 2) + ' kHz' : Math.round(v) + ' Hz';
  if (p.unit === 's') return v < 1 ? Math.round(v * 1000) + ' ms' : v.toFixed(v < 10 ? 2 : 1) + ' s';
  if (p.unit === 'ms') return Math.round(v) + ' ms';
  if (p.unit === 'x') return '×' + v.toFixed(2);
  if (p.unit === 'dB') return (v > 0.05 ? '+' : '') + v.toFixed(1) + ' dB';
  if (p.unit === '%') return Math.round(v) + ' %';
  return v.toFixed(1);
}

// ---------------------------------------------------------------- lingua: inglese di default, italiano a scelta (tasto EN/IT nel piede)
let IT = false;
const T = (en, it) => IT ? it : en;
const HELP = {
  active: ['On/off. Off, NAVATA lets the dry signal through untouched.', 'Acceso/spento. Spento, NAVATA lascia passare il segnale asciutto senza toccarlo.'],
  engine: ['ALGORITHMS: nine reverb types built from delay networks, with the character of ten machines. ROOMS · IR: real spaces from impulse responses (convolution): the NAVATA library, your measurements, any WAV. HYBRID: a room and an algorithm together.',
    'ALGORITMI: nove tipi di riverbero fatti di reti di ritardi, col carattere di dieci macchine. STANZE · IR: spazi veri dalle risposte all\'impulso (convoluzione): la libreria NAVATA, le tue misure, qualsiasi WAV. HYBRID: una stanza e un algoritmo insieme.'],
  route: ['PARALLEL: the room and the algorithm hear the same sound and play side by side. SERIAL: the room comes first and the algorithm continues it, for a real space with an endless tail.',
    'PARALLELO: stanza e algoritmo sentono lo stesso suono e suonano uno accanto all\'altro. SERIE: prima la stanza, poi l\'algoritmo che la prolunga, per uno spazio vero con una coda infinita.'],
  blend: ['Balance between the room (left) and the algorithm (right) in HYBRID, at constant loudness.', 'Equilibrio fra la stanza (sinistra) e l\'algoritmo (destra) in HYBRID, a volume costante.'],
  irSize: ['Stretches or shrinks the impulse, like playing a tape slower or faster: 200 % twice as long and an octave lower, 50 % half as long and an octave higher.',
    'Allunga o accorcia l\'impulso, come un nastro più lento o più veloce: 200 % lungo il doppio e un\'ottava sotto, 50 % lungo la metà e un\'ottava sopra.'],
  irReverse: ['REVERSE plays the impulse backwards: the tail swells and ends on the attack.', 'REVERSE suona l\'impulso al contrario: la coda cresce e finisce sull\'attacco.'],
  irLevel: ['AUTO: every impulse at the same loudness, starting at the direct sound. PLACE: one level and one start for all the positions of the same place (folder), so near and far stay different. AS MEASURED: the file exactly as it is, level and time.',
    'AUTO: ogni impulso allo stesso volume, con l\'inizio sul suono diretto. PLACE: un livello e un inizio soli per tutte le posizioni dello stesso luogo (cartella): vicino e lontano restano diversi. AS MEASURED: il file esattamente com\'è, livello e tempo.'],
  irParts: ['CLASSIC: EARLY and LATE cross at 70-90 ms. SPLIT: direct sound, early reflections and tail become three parts, and the point between reflections and tail is found in the impulse itself. The display shows it.',
    'CLASSIC: EARLY e LATE si incrociano a 70-90 ms. SPLIT: suono diretto, prime riflessioni e coda diventano tre parti, e il punto fra riflessioni e coda si trova dentro l\'impulso. Il display lo mostra.'],
  irDirect: ['Level of the direct sound inside the impulse (SPLIT). Fully left it is removed: use it when the dry signal is already in the mix.', 'Livello del suono diretto dentro l\'impulso (SPLIT). Tutto a sinistra lo toglie: serve quando il segnale asciutto è già nel mix.'],
  irSplit: ['Moves the point between early reflections and tail, up to 100 ms before or after the one found in the impulse (SPLIT).', 'Sposta il punto fra prime riflessioni e coda, fino a 100 ms prima o dopo quello trovato nell\'impulso (SPLIT).'],
  irEarlyDelay: ['Extra delay of the early reflections alone (SPLIT). Their level is EARLY, in the SPACE page.', 'Ritardo in più per le sole prime riflessioni (SPLIT). Il loro livello è EARLY, nella pagina SPACE.'],
  irTailDelay: ['Extra delay of the tail alone (SPLIT). Its level is LATE, in the SPACE page.', 'Ritardo in più per la sola coda (SPLIT). Il suo livello è LATE, nella pagina SPACE.'],
  irMake: ['Make your own impulses. MEASURE A SPACE opens the NAVATA app: it plays a sweep in a real space, records it and computes the impulse. LOAD AUDIO uses any WAV as a space (a clap, a snare, a texture). IR FOLDER opens Documents/FCP NAVATA/IR. You can also drop an audio file on the panel.',
    'Fai i tuoi impulsi. MISURA UNO SPAZIO apre l\'app NAVATA: suona uno sweep in uno spazio vero, lo registra e calcola l\'impulso. APRI AUDIO usa qualsiasi WAV come spazio (un battito di mani, un rullante, una texture). CARTELLA IR apre Documenti/FCP NAVATA/IR. Puoi anche trascinare un file audio sul pannello.'],
  hybView: ['In HYBRID choose the room (ROOM) and the algorithm with its machine (ALGO) here: both play together.', 'In HYBRID qui scegli la stanza (STANZA) e l\'algoritmo con la sua macchina (ALGO): suonano insieme.'],
  rsearch: ['Search the rooms by name or category.', 'Cerca le stanze per nome o categoria.'],
  type: ['Reverb machine. Each one has its own density, colour and early reflections.', 'Macchina di riverbero. Ognuna ha la sua densità, il suo colore e le sue prime riflessioni.'],
  era: ['CLEAN modern full band. VINTAGE darker converters and soft clipping, like early digital units. LO-FI 12 bit at a low sample rate. Only on the reverb, never on the dry.',
    'CLEAN moderno a banda piena. VINTAGE convertitori più scuri e saturazione dolce, come le prime unità digitali. LO-FI 12 bit a campionamento basso. Solo sul riverbero, mai sull\'asciutto.'],
  decay: ['Reverb time (RT60) of the middle band: how long the tail takes to fall by 60 dB.', 'Tempo di riverbero (RT60) della banda centrale: quanto la coda impiega a scendere di 60 dB.'],
  irDecay: ['Changes the decay of the measured room: ×0.5 half as long, ×2 twice as long. Each band keeps its own shape.',
    'Cambia il decadimento della stanza misurata: ×0,5 lungo la metà, ×2 lungo il doppio. Ogni banda mantiene la sua forma.'],
  preDelay: ['Time between the dry sound and the start of the reverb. 20-80 ms keeps a voice in front.', 'Tempo fra il suono asciutto e l\'inizio del riverbero. 20-80 ms tengono una voce davanti.'],
  size: ['Size of the space: spacing of the reflections and of the delay lines.', 'Dimensione dello spazio: distanza fra le riflessioni e fra le linee di ritardo.'],
  irLength: ['Keeps only the first part of the room (with a smooth end).', 'Tiene solo la prima parte della stanza (con una fine dolce).'],
  attack: ['How slowly the reverb builds up. 0 % immediate, 100 % a slow swell.', 'Quanto lentamente cresce il riverbero. 0 % subito, 100 % un rigonfiamento lento.'],
  diffusion: ['Density of the reflections: low values let single echoes through, high values make a smooth wash.',
    'Densità delle riflessioni: valori bassi lasciano sentire i singoli echi, valori alti fanno una coda liscia.'],
  bass: ['Decay of the low band relative to the middle: ×2 the lows last twice as long.', 'Decadimento della banda bassa rispetto al centro: ×2 i bassi durano il doppio.'],
  treble: ['Decay of the high band relative to the middle: below ×1 the tail gets darker as it fades, like air and curtains.',
    'Decadimento della banda alta rispetto al centro: sotto ×1 la coda si scurisce mentre si spegne, come l\'aria e le tende.'],
  chorus: ['Slow movement of the delay lines: avoids metallic ringing and widens the tail.', 'Movimento lento delle linee di ritardo: evita le risonanze metalliche e allarga la coda.'],
  early: ['Level of the early reflections (first 80 ms): they tell the ear how big and close the space is.', 'Livello delle prime riflessioni (primi 80 ms): dicono all\'orecchio quanto è grande e vicino lo spazio.'],
  late: ['Level of the reverb tail.', 'Livello della coda del riverbero.'],
  width: ['Stereo width of the reverb: 0 % mono, 100 % natural, 200 % extra wide. With Ambisonics it scales the higher orders.',
    'Larghezza stereo del riverbero: 0 % mono, 100 % naturale, 200 % extra largo. Con l\'Ambisonics scala gli ordini alti.'],
  lowCut: ['High-pass on the reverb only (OFF at 20 Hz). 150-300 Hz keeps the low end of the mix clean.', 'Passa-alto solo sul riverbero (OFF a 20 Hz). 150-300 Hz tengono pulito il basso del mix.'],
  highCut: ['Low-pass on the reverb only (OFF at 20 kHz).', 'Passa-basso solo sul riverbero (OFF a 20 kHz).'],
  duck: ['Turns the reverb down while the dry signal plays and lets it bloom in the gaps. dB of reduction on loud passages.',
    'Abbassa il riverbero mentre suona il segnale asciutto e lo lascia aprire nelle pause. dB di riduzione sui passaggi forti.'],
  freeze: ['FREEZE holds the tail forever and stops new sound from entering. Click again to release it.', 'FREEZE tiene la coda per sempre e non lascia entrare nuovo suono. Clicca di nuovo per rilasciarla.'],
  mix: ['Balance between dry and reverb. 50 % both at full level; use 100 % on an aux send.', 'Equilibrio fra asciutto e riverbero. 50 % entrambi a pieno livello; usa 100 % su una mandata aux.'],
  output: ['Output level.', 'Livello d\'uscita.'],
  curve: ['Decay of the reverb in three bands: LOW gold, MID cream, HIGH teal. The numbers are the RT60 of each band.',
    'Decadimento del riverbero in tre bande: LOW oro, MID crema, HIGH verde acqua. I numeri sono l\'RT60 di ogni banda.'],
  rooms: ['Rooms: your NAVATA measurements (Documents/FCP NAVATA/Misure), your impulse responses (Documents/FCP NAVATA/IR) and the NAVATA library by category (click a category to open it). LOAD FILE opens any WAV.',
    'Stanze: le tue misure NAVATA (Documenti/FCP NAVATA/Misure), le tue risposte all\'impulso (Documenti/FCP NAVATA/IR) e la libreria NAVATA per categoria (clic su una categoria per aprirla). LOAD FILE apre qualsiasi WAV.'],
  levels: ['IN input, WET only the reverb, OUT output (peak, dBFS).', 'IN ingresso, WET solo il riverbero, OUT uscita (picco, dBFS).'],
  machine: ['MACHINE gives the algorithms the character of a classic digital reverb: how highs and lows die away, how fast the space builds up, its built-in delay, bandwidth, grain and movement. Choose the machine, then the type below. Click to see them all, arrows to step through.',
    'MACHINE dà agli algoritmi il carattere di un riverbero digitale storico: come si spengono alti e bassi, quanto in fretta cresce lo spazio, il ritardo incorporato, la banda, la grana e il movimento. Scegli la macchina, poi il tipo qui sotto. Clic per vederle tutte, frecce per scorrerle.'],
  scopeView: ['FIELD: the sound field (stereo goniometer, speakers seen from above, Ambisonics directions and diffuseness, WFS array) with the correlation between channels. WAVE, SPECTRO, SONO: every channel in its own box.',
    'FIELD: il campo sonoro (goniometro stereo, altoparlanti visti dall\'alto, direzioni e diffusione Ambisonics, schiera WFS) con la correlazione fra i canali. WAVE, SPECTRO, SONO: ogni canale nel suo riquadro.'],
  scopeSrc: ['IN shows what enters NAVATA, OUT what comes out. The channels are in standard order (SMPTE, ACN, pairs), with the DAW channel number after the name.',
    'IN mostra cio\' che entra in NAVATA, OUT cio\' che esce. I canali sono in ordine standard (SMPTE, ACN, coppie), col numero del canale nella DAW dopo il nome.'],
  scopeScreen: ['Click a channel to enlarge it, click again to see all of them.', 'Clic su un canale per ingrandirlo, un altro clic per vederli tutti.'],
  scopeInfo: ['Channels and format of the track, with the channel order on the bus. Change them with the format button at the bottom right.',
    'Canali e formato della traccia, con l\'ordine dei canali sul bus. Si cambiano col tasto del formato in basso a destra.'],
  pages: ['SPACE the reverb, IR the impulse (size, reverse, hybrid) and how to make your own, EQ the sound that enters the space, ECHO a tape echo, SPECTRAL freeze, delays and shifts in the frequency domain. A lit LED means the section is working.',
    'SPACE il riverbero, IR l\'impulso (dimensione, al contrario, ibrido) e come farne di tuoi, EQ il suono che entra nello spazio, ECHO un\'eco a nastro, SPECTRAL freeze, ritardi e spostamenti nel dominio delle frequenze. Il LED acceso vuol dire che la sezione lavora.'],
  eqLowFreq: ['Corner of the low shelf on the sound entering the reverb (and the echo). The dry signal is never touched.', 'Frequenza dello scaffale basso sul suono che entra nel riverbero (e nell\'eco). L\'asciutto non si tocca mai.'],
  eqLowGain: ['Low shelf gain: cut to keep the reverb from muddying the mix, boost for a darker, warmer space.', 'Guadagno dello scaffale basso: taglia per non impastare il mix, alza per uno spazio più scuro e caldo.'],
  eqMidFreq: ['Centre of the middle bell.', 'Centro della campana centrale.'],
  eqMidGain: ['Middle bell gain: a cut around 300-500 Hz cleans the boxiness, a boost around 2-3 kHz brings the space forward.', 'Guadagno della campana: un taglio intorno a 300-500 Hz toglie il suono di scatola, un aumento a 2-3 kHz porta lo spazio in avanti.'],
  eqMidQ: ['Width of the middle bell: low Q wide and gentle, high Q narrow.', 'Larghezza della campana: Q basso largo e dolce, Q alto stretto.'],
  eqHighFreq: ['Corner of the high shelf.', 'Frequenza dello scaffale alto.'],
  eqHighGain: ['High shelf gain: cut to keep sibilance out of the reverb, boost for an airy space.', 'Guadagno dello scaffale alto: taglia per tenere le esse fuori dal riverbero, alza per uno spazio arioso.'],
  echoOn: ['Echo on/off.', 'Eco acceso/spento.'],
  echoRoute: ['PARALLEL the echo plays beside the space. INTO SPACE the repeats are reverberated (they grow into the room). AFTER SPACE the reverb itself is echoed.',
    'PARALLEL l\'eco suona accanto allo spazio. INTO SPACE le ripetizioni vengono riverberate (crescono nella stanza). AFTER SPACE si ripete il riverbero stesso.'],
  echoMode: ['NORMAL each channel repeats itself. PING-PONG the repeats bounce left and right. WIDE the right side is a little later: a wide, natural double.',
    'NORMAL ogni canale ripete se stesso. PING-PONG le ripetizioni rimbalzano fra sinistra e destra. WIDE la destra arriva un po\' dopo: un raddoppio largo e naturale.'],
  echoSync: ['FREE time in milliseconds, SYNC note values on the tempo of your session.', 'FREE tempo in millisecondi, SYNC valori di nota sul tempo della sessione.'],
  echoTime: ['Time between the repeats. Changing it while it plays bends the pitch, like a tape machine.', 'Tempo fra le ripetizioni. Cambiarlo mentre suona piega l\'intonazione, come un registratore a nastro.'],
  echoNote: ['Time between the repeats as a note value of the session tempo (T triplet, D dotted).', 'Tempo fra le ripetizioni come valore di nota sul tempo della sessione (T terzina, D puntata).'],
  echoFeedback: ['How much of each repeat comes back. Above 100 % it builds up on its own, held by the tape saturation.', 'Quanto di ogni ripetizione ritorna. Sopra il 100 % cresce da solo, tenuto dalla saturazione del nastro.'],
  echoLowCut: ['High-pass inside the loop: each repeat gets thinner (OFF at 20 Hz).', 'Passa-alto dentro il giro: ogni ripetizione diventa più sottile (OFF a 20 Hz).'],
  echoHighCut: ['Low-pass inside the loop: each repeat gets darker, like an old tape echo (OFF at 20 kHz).', 'Passa-basso dentro il giro: ogni ripetizione diventa più scura, come una vecchia eco a nastro (OFF a 20 kHz).'],
  echoMod: ['Wow and flutter of the tape: a slow pitch movement on the repeats.', 'Wow e flutter del nastro: un movimento lento dell\'intonazione sulle ripetizioni.'],
  echoDrive: ['Tape saturation inside the loop: the repeats get warmer and rounder.', 'Saturazione del nastro dentro il giro: le ripetizioni diventano più calde e rotonde.'],
  echoDuck: ['Turns the echo down while the dry signal plays: the repeats come out in the gaps.', 'Abbassa l\'eco mentre suona l\'asciutto: le ripetizioni escono nelle pause.'],
  echoLevel: ['Level of the repeats (inside the reverb branch, so MIX also applies).', 'Livello delle ripetizioni (dentro il ramo del riverbero, quindi vale anche MIX).'],
  specOn: ['Spectral section on/off. It works on 2048-point spectra: about 43 ms of extra delay on this branch only.', 'Sezione spectral accesa/spenta. Lavora su spettri di 2048 punti: circa 43 ms di ritardo in più solo su questo ramo.'],
  specPos: ['BEFORE SPACE the spectral sound enters the reverb. AFTER SPACE it works on the reverb tail.', 'BEFORE SPACE il suono spettrale entra nel riverbero. AFTER SPACE lavora sulla coda del riverbero.'],
  specFreeze: ['FREEZE captures the spectrum and holds it forever: a pad from any sound. Click again to let it go.', 'FREEZE cattura lo spettro e lo tiene per sempre: un tappeto da qualsiasi suono. Clicca di nuovo per lasciarlo andare.'],
  specTime: ['Delay of the spectral repeats.', 'Ritardo delle ripetizioni spettrali.'],
  specTilt: ['Different delays per frequency: + the highs arrive later than the lows, - the lows arrive later. The repeats become sweeps.', 'Ritardi diversi per frequenza: + gli alti arrivano dopo i bassi, - i bassi arrivano dopo. Le ripetizioni diventano spazzate.'],
  specSpray: ['Scatters the delay of each frequency band: the repeats dissolve into a cloud.', 'Sparpaglia il ritardo di ogni banda: le ripetizioni si sciolgono in una nuvola.'],
  specFeedback: ['How much of each spectral repeat comes back. With SHIFT the repeats climb or fall in pitch (shimmer).', 'Quanto di ogni ripetizione spettrale ritorna. Con SHIFT le ripetizioni salgono o scendono di intonazione (shimmer).'],
  specBlur: ['Smears the spectrum in time: sounds turn into a soft wash, a spectral reverb.', 'Allunga lo spettro nel tempo: i suoni diventano un velo morbido, un riverbero spettrale.'],
  specShift: ['Pitch shift of the spectral repeats in semitones. +12 with feedback: the classic shimmer.', 'Spostamento d\'intonazione delle ripetizioni spettrali in semitoni. +12 con feedback: lo shimmer classico.'],
  specLevel: ['Level of the spectral sound.', 'Livello del suono spettrale.'],
};
const help = id => (HELP[id] ? HELP[id][IT ? 1 : 0] : '');

// ---------------------------------------------------------------- preset
// Di fabbrica: FC_PRESETS (presets-data.js). Dell'utente: lista [{name, values, ir}] nel file condiviso "presets".
let USER_PRESETS = [];
function allPresets() {
  const a = [{ name: 'Init', p: {} }];
  for (const g of FC_PRESETS) for (const it of g.items) a.push(it);
  for (const u of USER_PRESETS) a.push({ name: u.name, values: u.values, ir: u.ir, irCh: u.irCh, user: true });
  return a;
}

// ---------------------------------------------------------------- ponte con il plugin (o prova nel browser)
const H = window.navata || (() => {
  const ls = [];
  return { plugin: false, send: () => {}, onEvent: f => ls.push(f), _emit: e => ls.forEach(f => f(e)) };
})();
const UI = { slot: 0, slots: [null, null, null, null], preset: 'Init', page: 'space', scope: true, scopeView: 'field', scopeSrc: 'out' };
const send = m => { try { H.send(m); } catch (e) {} };
const saveUi = () => send({ type: 'ui', data: UI });
const store = async k => { try { return H.store ? await H.store(k) : localStorage.getItem('navata.' + k); } catch (e) { return null; } };
const storeSet = (k, v) => { try { if (H.storeSet) H.storeSet(k, v); else localStorage.setItem('navata.' + k, v); } catch (e) {} };
async function loadUserPresets() {
  try { const j = JSON.parse(await store('presets') || '[]'); USER_PRESETS = Array.isArray(j) ? j.filter(x => x && x.name && x.values) : []; } catch (e) { USER_PRESETS = []; }
}
const saveUserPresets = () => storeSet('presets', JSON.stringify(USER_PRESETS));

// ---------------------------------------------------------------- disegno
const el = (t, c, html) => { const e = document.createElement(t); if (c) e.className = c; if (html != null) e.innerHTML = html; return e; };
const esc = t => String(t).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const A0 = -135, A1 = 135;
const widgets = {};
const KNOB_N = {};

function knobSvg(size, labels, gid) {
  const R = size / 2, pad = 20, W = size + pad * 2, c = W / 2;
  let s = `<svg width="${W}" height="${W}" viewBox="0 0 ${W} ${W}"><defs>
    <radialGradient id="nk${gid}" cx="45%" cy="30%" r="75%"><stop offset="0" stop-color="#5a554f"/><stop offset=".6" stop-color="#2a2725"/><stop offset="1" stop-color="#0f0e0d"/></radialGradient>
    <radialGradient id="nc${gid}" cx="38%" cy="28%" r="80%"><stop offset="0" stop-color="#fbe2a6"/><stop offset=".5" stop-color="#c89a45"/><stop offset="1" stop-color="#6a4a1c"/></radialGradient></defs>`;
  const nt = labels.ticks || 11;
  for (let i = 0; i < nt; i++) {
    const a = (A0 + (A1 - A0) * i / (nt - 1) - 90) * Math.PI / 180, major = !labels.minor || i % labels.minor === 0;
    const r1 = R + 5, r2 = R + (major ? 10 : 7);
    s += `<line x1="${c + r1 * Math.cos(a)}" y1="${c + r1 * Math.sin(a)}" x2="${c + r2 * Math.cos(a)}" y2="${c + r2 * Math.sin(a)}" stroke="#b8913f" stroke-width="${major ? 1.5 : 1}" stroke-linecap="round"/>`;
  }
  for (const [pos, txt] of labels.text || []) {
    const a = (A0 + (A1 - A0) * pos - 90) * Math.PI / 180, r = R + 17;
    s += `<text x="${c + r * Math.cos(a)}" y="${c + r * Math.sin(a) + 3}" text-anchor="middle" font-size="${size > 70 ? 8.5 : 7.5}" font-weight="700" font-family="Helvetica Neue, Arial" fill="#a89b80">${txt}</text>`;
  }
  // arco del valore (oro), gonna zigrinata, cappello in bronzo, indice
  s += `<path class="arc" fill="none" stroke="#f0c36a" stroke-width="2.2" stroke-linecap="round" opacity=".9"/>`;
  s += `<circle cx="${c}" cy="${c + 2}" r="${R}" fill="rgba(0,0,0,.5)" filter="blur(2px)"/>`;
  s += `<g class="rot"><circle cx="${c}" cy="${c}" r="${R}" fill="url(#nk${gid})"/>`;
  for (let i = 0; i < 48; i++) {
    const a = i * 7.5 * Math.PI / 180;
    s += `<line x1="${c + (R - 1) * Math.cos(a)}" y1="${c + (R - 1) * Math.sin(a)}" x2="${c + (R - 4) * Math.cos(a)}" y2="${c + (R - 4) * Math.sin(a)}" stroke="rgba(255,255,255,.08)" stroke-width="1.2"/>`;
  }
  s += `<circle cx="${c}" cy="${c}" r="${R * 0.66}" fill="url(#nc${gid})" stroke="rgba(0,0,0,.4)" stroke-width="1"/>`;
  s += `<line x1="${c}" y1="${c - R * 0.15}" x2="${c}" y2="${c - R + 3}" stroke="#1a1208" stroke-width="${size > 70 ? 3.4 : 2.6}" stroke-linecap="round"/></g></svg>`;
  return s;
}
function arcPath(c, r, a0, a1) {
  const p = a => [c + r * Math.cos((a - 90) * Math.PI / 180), c + r * Math.sin((a - 90) * Math.PI / 180)];
  const [x0, y0] = p(a0), [x1, y1] = p(a1);
  return `M${x0} ${y0} A${r} ${r} 0 ${Math.abs(a1 - a0) > 180 ? 1 : 0} ${a1 > a0 ? 1 : 0} ${x1} ${y1}`;
}

function knob(id, name, size, labels) {
  const w = el('div', 'kw' + (size > 70 ? ' big' : ''));
  w.dataset.k = id;
  KNOB_N[id] = (KNOB_N[id] || 0) + 1;   // id dei gradienti diversi anche per la stessa manopola su due pagine
  w.innerHTML = knobSvg(size, labels, id + (KNOB_N[id] > 1 ? '_' + KNOB_N[id] : '')) + `<div class="klabel">${name}</div><div class="kval"></div>`;
  const rot = w.querySelector('.rot'), val = w.querySelector('.kval'), svg = w.querySelector('svg'), arc = w.querySelector('.arc');
  const c = (size + 40) / 2, R = size / 2 + 2.5;
  const p = P[id], from = p.centre !== undefined ? A0 + (A1 - A0) * toNorm(id, p.centre) : A0;
  const draw = () => {
    const a = A0 + (A1 - A0) * toNorm(id, V[id]);
    rot.setAttribute('transform', `rotate(${a} ${c} ${c})`);
    arc.setAttribute('d', Math.abs(a - from) < 0.5 ? '' : arcPath(c, R, Math.min(from, a), Math.max(from, a)));
    if (!val.querySelector('input')) val.textContent = fmt(id, V[id]);
  };
  let drag = null;
  svg.addEventListener('pointerdown', e => {
    svg.setPointerCapture(e.pointerId);
    drag = { y: e.clientY, n: toNorm(id, V[id]) };
    send({ type: 'begin', id }); tip(e, id);
  });
  svg.addEventListener('pointermove', e => {
    if (!drag) return;
    const sens = e.shiftKey || e.metaKey ? 0.0008 : 0.004;
    drag.n = Math.min(1, Math.max(0, drag.n + (drag.y - e.clientY) * sens));
    drag.y = e.clientY;
    setParam(id, fromNorm(id, drag.n), true); tip(e, id);
  });
  const up = () => { if (drag) { drag = null; send({ type: 'end', id }); tip(null); } };
  svg.addEventListener('pointerup', up); svg.addEventListener('pointercancel', up);
  svg.addEventListener('dblclick', () => { send({ type: 'begin', id }); setParam(id, P[id].def, true); send({ type: 'end', id }); });
  svg.addEventListener('wheel', e => {
    e.preventDefault();
    const n = toNorm(id, V[id]) - Math.sign(e.deltaY) * (e.shiftKey || e.metaKey ? 0.002 : 0.012);
    send({ type: 'begin', id }); setParam(id, fromNorm(id, n), true); send({ type: 'end', id });
  }, { passive: false });
  w.addEventListener('mouseenter', () => showHelp(id)); w.addEventListener('mouseleave', () => showHelp(null));
  val.title = T('Click to type a value', 'Clic per scrivere il valore');
  val.addEventListener('click', () => editValue(id, val));
  const prev = widgets[id];   // la stessa manopola puo' stare su due pagine
  widgets[id] = prev ? () => { prev(); draw(); } : draw;
  draw();
  return w;
}

// testo scritto -> valore: "2.4", "2.4 s", "800 ms", "8k", "-6", "off", "x1.5"
function parseValue(id, text) {
  const t = String(text).trim().toLowerCase().replace(',', '.').replace('×', '').replace(/^x/, '');
  const p = P[id];
  if (t === 'off') return { lowCut: 20, highCut: 20000, early: -60, late: -60, duck: 0 }[id] ?? null;
  const m = t.match(/^\s*([-+]?\d*\.?\d+)\s*(k|ms|s)?/);
  if (!m) return null;
  let v = parseFloat(m[1]);
  if (m[2] === 'k') v *= 1000;
  if (p.unit === 's' && m[2] === 'ms') v /= 1000;
  if (p.unit === 'Hz' && p.min >= 1000 && v > 0 && v < 30) v *= 1000;  // "8" per High Cut = 8 kHz
  return isFinite(v) ? v : null;
}
function editValue(id, val) {
  if (val.querySelector('input')) return;
  const inp = document.createElement('input');
  inp.className = 'kedit'; inp.spellcheck = false;
  const v = V[id], p = P[id];
  inp.value = p.unit === 'Hz' && v >= 1000 ? (v / 1000).toFixed(2).replace(/\.?0+$/, '') + 'k' : String(Math.round(v * 100) / 100);
  val.textContent = ''; val.append(inp); inp.focus(); inp.select();
  let done = false;
  const finish = ok => {
    if (done) return; done = true;
    const x = ok ? parseValue(id, inp.value) : null;
    inp.remove();
    if (x !== null) { send({ type: 'begin', id }); setParam(id, x, true); send({ type: 'end', id }); }
    if (widgets[id]) widgets[id]();
  };
  inp.addEventListener('keydown', e => { e.stopPropagation(); if (e.key === 'Enter') finish(true); else if (e.key === 'Escape') finish(false); });
  inp.addEventListener('blur', () => finish(true));
}

// scelta a pulsanti (engine, era, tipo): un parametro a passi
function choice(id, box, labels, cls, sub) {
  const bs = labels.map((l, i) => {
    const b = el('button', cls, sub ? `<b>${l}</b><small></small>` : l);
    b.onclick = () => { if (Math.round(V[id]) === i) return; send({ type: 'begin', id }); setParam(id, i, true); send({ type: 'end', id }); };
    b.addEventListener('mouseenter', () => showHelp(id)); b.addEventListener('mouseleave', () => showHelp(null));
    box.append(b); return b;
  });
  widgets[id] = () => { bs.forEach((b, i) => b.classList.toggle('on', Math.round(V[id]) === i)); if (id === 'engine' || id === 'type' || id === 'irParts') modeUi(); if (id === 'irLevel') showRoomInfo(); };
  widgets[id]();
  return bs;
}

const sect = (title, cols, ...kids) => {
  const s = el('div', 'sect'); s.append(el('div', 'stitle', title));
  const g = el('div', 'kgrid'); g.style.gridTemplateColumns = cols; g.append(...kids); s.append(g); return s;
};
const col = (...kids) => { const d = el('div', 'kcol'); d.append(...kids); return d; };
const pos = (id, v) => toNorm(id, v);

function setMachine(i) {
  const v = (Math.round(i) + MACHINES.length) % MACHINES.length;
  send({ type: 'begin', id: 'machine' }); setParam('machine', v, true); send({ type: 'end', id: 'machine' });
}
function buildMachine() {
  const box = document.getElementById('mplate');
  const prev = el('button', 'arr', '&#9664;'), next = el('button', 'arr', '&#9654;');
  const art = el('div', 'art'), mn = el('div', 'mn');
  prev.onclick = e => { e.stopPropagation(); setMachine(V.machine - 1); };
  next.onclick = e => { e.stopPropagation(); setMachine(V.machine + 1); };
  box.append(art, mn, prev, next);
  box.onclick = () => machineMenu();
  box.addEventListener('mouseenter', () => showHelp('machine')); box.addEventListener('mouseleave', () => showHelp(null));
  box.addEventListener('wheel', e => { e.preventDefault(); setMachine(V.machine + (e.deltaY > 0 ? 1 : -1)); }, { passive: false });
  widgets.machine = () => {
    hybLabels();
    const m = MACHINES[Math.round(V.machine)] || MACHINES[0];
    art.innerHTML = machineArt(Math.round(V.machine));
    mn.innerHTML = `<b>${m[0]}</b><small>${esc(m[IT ? 2 : 1])}</small>`;
    showReadout();
  };
  widgets.machine();
}
function machineMenu() {
  if (document.querySelector('.menu.mach')) { closeMenus(); return; }
  closeMenus();
  const m = el('div', 'menu mach');
  m.append(el('div', 'mh', T('MACHINE', 'MACCHINA')));
  MACHINES.forEach((x, i) => {
    const d = el('div', 'mi' + (i === Math.round(V.machine) ? ' cur' : ''), machineArt(i) + `<span><b>${x[0]}</b><small>${esc(x[IT ? 2 : 1])}</small></span>`);
    d.onclick = e => { e.stopPropagation(); closeMenus(); setMachine(i); };
    m.append(d);
    if (i === 0) m.append(el('div', 'msep'));
  });
  const r = document.getElementById('mplate').getBoundingClientRect();
  placeAt(m, r.left, r.bottom + 4);
}

function build() {
  // tipi di riverbero e scelta del motore
  choice('engine', document.getElementById('engSel'), ['ALGORITHMS', 'ROOMS · IR', 'HYBRID'], 'seg3');
  document.getElementById('engSel').children[1].classList.add('teal');
  document.getElementById('engSel').children[2].classList.add('teal');
  document.querySelectorAll('#hybSel .hv').forEach(b => {
    b.onclick = () => { UI.hybView = b.dataset.v; saveUi(); modeUi(); };
    b.addEventListener('mouseenter', () => showHelp('hybView')); b.addEventListener('mouseleave', () => showHelp(null));
  });
  buildMachine();
  choice('type', document.getElementById('types'), TYPES.map(t => t[0]), 'ty', true);
  choice('era', document.getElementById('eraSel'), ERAS, 'seg3');
  // freeze
  const fz = el('button', 'fz', 'FREEZE');
  fz.onclick = () => { send({ type: 'begin', id: 'freeze' }); setParam('freeze', V.freeze > 0.5 ? 0 : 1, true); send({ type: 'end', id: 'freeze' }); };
  fz.addEventListener('mouseenter', () => showHelp('freeze')); fz.addEventListener('mouseleave', () => showHelp(null));
  document.getElementById('freezeBox').append(fz);
  widgets.freeze = () => fz.classList.toggle('on', V.freeze > 0.5);
  // accensione
  const pw = el('div', 'pwr', '<div class="cap"><i></i></div><span>ACTIVE</span>');
  pw.onclick = () => { send({ type: 'begin', id: 'active' }); setParam('active', V.active > 0.5 ? 0 : 1, true); send({ type: 'end', id: 'active' }); };
  pw.addEventListener('mouseenter', () => showHelp('active')); pw.addEventListener('mouseleave', () => showHelp(null));
  document.getElementById('sw-active').append(pw);
  widgets.active = () => pw.classList.toggle('on', V.active > 0.5);

  // manopole: TIME, SHAPE, REFLECTIONS, TONE, MIX
  const S = 52, B = 80;
  const decayK = knob('decay', 'DECAY', B, { ticks: 13, minor: 2, text: [[0, '.1'], [pos('decay', 1), '1'], [pos('decay', 3), '3'], [pos('decay', 10), '10'], [1, '30']] });
  const irDecayK = knob('irDecay', 'DECAY', B, { ticks: 13, minor: 2, text: [[0, '×.25'], [pos('irDecay', 0.5), '×.5'], [pos('irDecay', 1), '×1'], [1, '×2']] });
  const sizeK = knob('size', 'SIZE', S, { ticks: 11, text: [[0, '0'], [0.5, '50'], [1, '100']] });
  const lenK = knob('irLength', 'LENGTH', S, { ticks: 11, text: [[0, '5'], [pos('irLength', 50), '50'], [1, '100']] });
  const main = document.getElementById('controls');
  main.append(
    sect('TIME', 'auto auto', col(decayK, irDecayK), col(knob('preDelay', 'PRE-DELAY', S, { ticks: 11, text: [[0, '0'], [0.5, '250'], [1, '500']] }), sizeK, lenK)),
    sect('SHAPE', 'auto auto', knob('attack', 'ATTACK', S, { ticks: 11, text: [[0, '0'], [0.5, '50'], [1, '100']] }),
      knob('diffusion', 'DIFFUSION', S, { ticks: 11, text: [[0, '0'], [0.5, '50'], [1, '100']] }),
      knob('chorus', 'CHORUS', S, { ticks: 11, text: [[0, '0'], [0.5, '50'], [1, '100']] }),
      knob('width', 'WIDTH', S, { ticks: 9, text: [[0, '0'], [0.5, '100'], [1, '200']] })),
    sect('REFLECTIONS', 'auto', knob('early', 'EARLY', S, { ticks: 11, text: [[0, 'OFF'], [0.8, '0'], [1, '+6']] }),
      knob('late', 'LATE', S, { ticks: 11, text: [[0, 'OFF'], [0.8, '0'], [1, '+6']] })),
    sect('TONE', 'auto auto', knob('bass', 'BASS', S, { ticks: 9, text: [[0, '×¼'], [0.5, '×1'], [1, '×4']] }),
      knob('treble', 'TREBLE', S, { ticks: 9, text: [[0, '×.1'], [pos('treble', 1), '×1'], [1, '×2']] }),
      knob('lowCut', 'LOW CUT', S, { ticks: 9, text: [[0, 'OFF'], [pos('lowCut', 100), '100'], [1, '1k']] }),
      knob('highCut', 'HIGH CUT', S, { ticks: 9, text: [[0, '1k'], [pos('highCut', 5000), '5k'], [1, 'OFF']] })),
    sect('OUTPUT', 'auto auto', knob('mix', 'MIX', B, { ticks: 11, text: [[0, 'DRY'], [0.5, '50'], [1, 'WET']] }),
      col(knob('output', 'OUTPUT', S, { ticks: 13, text: [[0, '-24'], [2 / 3, '0'], [1, '+12']] }),
        knob('duck', 'DUCK', S, { ticks: 9, text: [[0, 'OFF'], [0.5, '12'], [1, '24']] }))),
  );
  // memorie A-D
  const mem = document.getElementById('mem');
  ['A', 'B', 'C', 'D'].forEach((n, i) => { const b = el('button', 'mbtn', `${n}<i></i>`); b.onclick = () => selectSlot(i); mem.append(b); });
  document.querySelectorAll('.arrow').forEach(a => a.onclick = () => stepPreset(+a.dataset.step));
  document.getElementById('presetName').onclick = presetMenu;
  // meter IN / WET / OUT: 32 LED da -48 a +3 dBFS
  const lv = document.getElementById('levels');
  lv.addEventListener('mouseenter', () => showHelp('levels')); lv.addEventListener('mouseleave', () => showHelp(null));
  for (const n of ['IN', 'WET', 'OUT']) {
    const r = el('div', 'lrow2' + (n === 'WET' ? ' wet' : '')); r.append(el('b', '', n));
    const sg = el('div', 'seg');
    for (let i = 0; i < 32; i++) { const db = LV_DB(i); sg.append(el('i', db >= 0 ? 'r' : db >= -9 ? 'y' : '')); }
    r.append(sg, el('em', '', '-inf')); lv.append(r);
  }
  // stanze
  const rooms = document.getElementById('rooms');
  rooms.addEventListener('mouseenter', () => showHelp('rooms')); rooms.addEventListener('mouseleave', () => showHelp(null));
  document.getElementById('refresh').onclick = () => send({ type: 'listIrs' });
  const rs = document.getElementById('rsearch');
  rs.oninput = () => { IRS.q = rs.value; drawRooms(); };
  rs.addEventListener('keydown', ev => ev.stopPropagation());
  rs.addEventListener('mouseenter', () => showHelp('rsearch')); rs.addEventListener('mouseleave', () => showHelp(null));
  document.getElementById('loadFile').onclick = pickFile;
  const cv = document.getElementById('curve');
  cv.addEventListener('mouseenter', () => showHelp('curve')); cv.addEventListener('mouseleave', () => showHelp(null));
  refreshSlots();
}

// ---------------------------------------------------------------- pagine: SPACE, EQ, ECHO, SPECTRAL
const PAGES = [['space', 'SPACE'], ['ir', 'IR'], ['eq', 'EQ'], ['echo', 'ECHO'], ['spec', 'SPECTRAL']];
function bigOn(id, label, cls) {
  const b = el('button', 'bigon' + (cls ? ' ' + cls : ''), `<i></i>${label}`);
  b.onclick = () => { send({ type: 'begin', id }); setParam(id, V[id] > 0.5 ? 0 : 1, true); send({ type: 'end', id }); };
  b.addEventListener('mouseenter', () => showHelp(id)); b.addEventListener('mouseleave', () => showHelp(null));
  widgets[id] = () => { b.classList.toggle('on', V[id] > 0.5); fxUi(); };
  widgets[id]();
  return b;
}
function swCol(title, ...kids) { const c = el('div', 'swc'); c.append(el('div', 'stitle', title), ...kids); return c; }
const lbl = t => el('div', 'lbl', t);
const rowOf = (id, labels) => { const r = el('div', 'row'); choice(id, r, labels, 'seg3'); return r; };
function buildPages() {
  const nav = document.getElementById('pages');
  nav.addEventListener('mouseenter', () => showHelp('pages')); nav.addEventListener('mouseleave', () => showHelp(null));
  for (const [k, name] of PAGES) {
    const b = el('button', 'pg' + (k === 'spec' || k === 'ir' ? ' teal' : ''), `<i></i>${name}`);
    b.dataset.p = k;
    b.onclick = () => { UI.page = k; showPage(); saveUi(); };
    nav.append(b);
  }
  const S = 52, B = 80, M = 64;
  const ten = { ticks: 11, text: [[0, '0'], [0.5, '50'], [1, '100']] };
  const gain = { ticks: 13, minor: 2, text: [[0, '-18'], [0.5, '0'], [1, '+18']] };
  // EQ
  const eqp = el('div', 'eqplot'); eqp.innerHTML = '<canvas id="eqc"></canvas>';
  const flat = el('button', 'tiny', 'FLAT');
  flat.style.cssText = 'position:absolute;right:8px;top:6px';
  flat.onclick = () => { for (const id of ['eqLowGain', 'eqMidGain', 'eqHighGain']) { send({ type: 'begin', id }); setParam(id, 0, true); send({ type: 'end', id }); } };
  eqp.append(flat);
  document.getElementById('pgEq').append(
    sect('LOW SHELF', 'auto', knob('eqLowGain', 'GAIN', M, gain), knob('eqLowFreq', 'FREQ', S, { ticks: 9, text: [[0, '20'], [pos('eqLowFreq', 100), '100'], [1, '1k']] })),
    sect('MID BELL', 'auto auto', col(knob('eqMidGain', 'GAIN', M, gain)), col(knob('eqMidFreq', 'FREQ', S, { ticks: 9, text: [[0, '100'], [0.5, '1k'], [1, '10k']] }),
      knob('eqMidQ', 'Q', S, { ticks: 9, text: [[0, '.3'], [pos('eqMidQ', 1), '1'], [1, '6']] }))),
    sect('HIGH SHELF', 'auto', knob('eqHighGain', 'GAIN', M, gain), knob('eqHighFreq', 'FREQ', S, { ticks: 9, text: [[0, '1k'], [pos('eqHighFreq', 5000), '5k'], [1, '18k']] })),
    eqp);
  // ECHO
  const timeK = knob('echoTime', 'TIME', B, { ticks: 13, minor: 2, text: [[0, '10'], [pos('echoTime', 100), '100'], [pos('echoTime', 1000), '1k'], [1, '2k']] });
  const noteK = knob('echoNote', 'NOTE', B, { ticks: 15, minor: 7, text: [[0, '1/32'], [5 / 14, '1/8'], [8 / 14, '1/4'], [11 / 14, '1/2'], [1, '2/1']] });
  document.getElementById('pgEcho').append(
    swCol('ECHO', bigOn('echoOn', 'ECHO'), lbl('ROUTE'), rowOf('echoRoute', ['PARALLEL', 'INTO SPACE', 'AFTER']),
      lbl('MODE'), rowOf('echoMode', ['NORMAL', 'PING-PONG', 'WIDE']), lbl('TIME'), rowOf('echoSync', ['FREE · MS', 'SYNC · NOTE'])),
    sect('TIME', 'auto auto', col(timeK, noteK), knob('echoFeedback', 'FEEDBACK', B, { ticks: 12, text: [[0, '0'], [pos('echoFeedback', 50), '50'], [pos('echoFeedback', 100), '100'], [1, '110']] })),
    sect('TAPE', 'auto auto', knob('echoLowCut', 'LOW CUT', S, { ticks: 9, text: [[0, 'OFF'], [0.5, '200'], [1, '2k']] }),
      knob('echoHighCut', 'HIGH CUT', S, { ticks: 9, text: [[0, '500'], [pos('echoHighCut', 5000), '5k'], [1, 'OFF']] }),
      knob('echoDrive', 'DRIVE', S, ten), knob('echoMod', 'WOW', S, ten)),
    sect('OUTPUT', 'auto auto', knob('echoLevel', 'LEVEL', B, { ticks: 11, text: [[0, 'OFF'], [0.8, '0'], [1, '+6']] }),
      col(knob('echoDuck', 'DUCK', S, { ticks: 9, text: [[0, 'OFF'], [0.5, '12'], [1, '24']] }))));
  // IR: forma dell'impulso, ibrido, come farne di tuoi
  const mk = el('div', 'mkir');
  mk.addEventListener('mouseenter', () => showHelp('irMake')); mk.addEventListener('mouseleave', () => showHelp(null));
  mk.innerHTML = '<div class="stitle" id="mkTitle"></div><p id="mkText"></p><div class="mkb"></div>';
  const mb = mk.querySelector('.mkb');
  const mkBtn = (key, fn) => { const b = el('button', 'tiny mk', ''); b.dataset.mk = key; b.onclick = fn; mb.append(b); return b; };
  // diretto, prime riflessioni, coda (IR Parts su SPLIT)
  const parts = sect('PARTS', 'auto auto', col(knob('irDirect', 'DIRECT', S, { ticks: 11, text: [[0, 'OFF'], [0.8, '0'], [1, '+6']] }), knob('irEarlyDelay', 'EARLY DLY', S, { ticks: 9, text: [[0, '0'], [0.5, '100'], [1, '200']] })),
    col(knob('irSplit', 'SPLIT', S, { ticks: 9, text: [[0, '-100'], [0.5, '0'], [1, '+100']] }), knob('irTailDelay', 'TAIL DLY', S, { ticks: 9, text: [[0, '0'], [0.5, '100'], [1, '200']] })));
  parts.id = 'irPartsBox';
  mkBtn('measure', () => openNavata('app'));
  mkBtn('load', pickFile);
  mkBtn('folder', () => openNavata('irFolder'));
  document.getElementById('pgIr').append(
    sect('IMPULSE', 'auto auto', knob('irDecay', 'DECAY', B, { ticks: 13, minor: 2, text: [[0, '×.25'], [pos('irDecay', 0.5), '×.5'], [pos('irDecay', 1), '×1'], [1, '×2']] }),
      col(knob('irSize', 'SIZE', S, { ticks: 9, text: [[0, '50'], [pos('irSize', 100), '100'], [1, '200']] }),
        knob('irLength', 'LENGTH', S, { ticks: 11, text: [[0, '5'], [pos('irLength', 50), '50'], [1, '100']] }))),
    swCol('PLAY', lbl('LEVEL AND START'), rowOf('irLevel', ['AUTO', 'PLACE', 'AS MEASURED']), lbl('PARTS'), rowOf('irParts', ['CLASSIC', 'SPLIT']),
      lbl('DIRECTION'), rowOf('irReverse', ['FORWARD', 'REVERSE']), lbl('HYBRID ROUTE'), rowOf('route', ['PARALLEL', 'SERIAL'])),
    parts,
    sect('HYBRID', 'auto', knob('blend', 'BLEND', B, { ticks: 11, text: [[0, 'ROOM'], [0.5, '50'], [1, 'ALGO']] })),
    mk);
  // SPECTRAL
  document.getElementById('pgSpec').append(
    swCol('SPECTRAL', bigOn('specOn', 'SPECTRAL'), lbl('POSITION'), rowOf('specPos', ['BEFORE SPACE', 'AFTER SPACE']), bigOn('specFreeze', 'FREEZE', 'fzb')),
    sect('TIME', 'auto auto', knob('specTime', 'TIME', B, { ticks: 13, minor: 2, text: [[0, '0'], [1 / 3, '500'], [2 / 3, '1s'], [1, '1.5']] }),
      col(knob('specTilt', 'TILT', S, { ticks: 9, text: [[0, 'LOW'], [0.5, '0'], [1, 'HIGH']] }), knob('specSpray', 'SPRAY', S, ten))),
    sect('TAIL', 'auto', knob('specFeedback', 'FEEDBACK', S, { ticks: 11, text: [[0, '0'], [pos('specFeedback', 50), '50'], [1, '95']] }), knob('specBlur', 'BLUR', S, ten)),
    sect('PITCH', 'auto', knob('specShift', 'SHIFT', B, { ticks: 9, text: [[0, '-24'], [0.25, '-12'], [0.5, '0'], [0.75, '+12'], [1, '+24']] })),
    sect('OUTPUT', 'auto', knob('specLevel', 'LEVEL', B, { ticks: 11, text: [[0, 'OFF'], [0.8, '0'], [1, '+6']] })));
  showPage();
}
function showPage() {
  const k = UI.page || 'space';
  document.querySelectorAll('.page').forEach(p => p.classList.toggle('on', p.dataset.page === k));
  document.querySelectorAll('.pg').forEach(b => b.classList.toggle('on', b.dataset.p === k));
  if (k === 'eq') drawEq();
}
// LED delle pagine, TIME o NOTE dell'eco, sezioni spente un po' piu' scure
function fxUi() {
  const leds = { space: V.active > 0.5, ir: V.engine > 0.5, eq: [V.eqLowGain, V.eqMidGain, V.eqHighGain].some(g => Math.abs(g) > 0.05), echo: V.echoOn > 0.5, spec: V.specOn > 0.5 };
  document.querySelectorAll('.pg').forEach(b => b.querySelector('i').classList.toggle('on', !!leds[b.dataset.p]));
  const sync = V.echoSync > 0.5;
  const t = document.querySelector('[data-k="echoTime"]'), n = document.querySelector('[data-k="echoNote"]');
  if (t) t.classList.toggle('hide', sync);
  if (n) n.classList.toggle('hide', !sync);
  const pe = document.getElementById('pgEcho'), ps = document.getElementById('pgSpec');
  if (pe) pe.classList.toggle('off', V.echoOn < 0.5);
  if (ps) ps.classList.toggle('off', V.specOn < 0.5);
}
// risposta dell'EQ (stesse formule del motore, a 48 kHz)
function eqDb(f) {
  const fs = 48000, w = 2 * Math.PI * f / fs;
  let db = 0;
  const bands = [[0, V.eqLowFreq, V.eqLowGain, 0.707], [1, V.eqMidFreq, V.eqMidGain, V.eqMidQ], [2, V.eqHighFreq, V.eqHighGain, 0.707]];
  for (const [b, f0, g, q] of bands) {
    if (Math.abs(g) < 0.01) continue;
    const A = Math.pow(10, g / 40), w0 = 2 * Math.PI * Math.min(f0, 0.45 * fs) / fs, cs = Math.cos(w0), sn = Math.sin(w0);
    let b0, b1, b2, a0, a1, a2;
    if (b === 1) { const al = sn / (2 * q); b0 = 1 + al * A; b1 = -2 * cs; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cs; a2 = 1 - al / A; }
    else {
      const sa = 2 * Math.sqrt(A) * sn / 2 * Math.SQRT2;
      if (b === 0) { b0 = A * ((A + 1) - (A - 1) * cs + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cs); b2 = A * ((A + 1) - (A - 1) * cs - sa); a0 = (A + 1) + (A - 1) * cs + sa; a1 = -2 * ((A - 1) + (A + 1) * cs); a2 = (A + 1) + (A - 1) * cs - sa; }
      else { b0 = A * ((A + 1) + (A - 1) * cs + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cs); b2 = A * ((A + 1) + (A - 1) * cs - sa); a0 = (A + 1) - (A - 1) * cs + sa; a1 = 2 * ((A - 1) - (A + 1) * cs); a2 = (A + 1) - (A - 1) * cs - sa; }
    }
    const c1 = Math.cos(w), s1 = Math.sin(w), c2 = Math.cos(2 * w), s2 = Math.sin(2 * w);
    const nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2), dr = a0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
    db += 10 * Math.log10((nr * nr + ni * ni) / (dr * dr + di * di));
  }
  return db;
}
function drawEq() {
  const cv = document.getElementById('eqc');
  if (!cv || !cv.offsetParent) return;
  const k = sizeCanvas(cv); if (!k) return;
  const g = cv.getContext('2d'), W = cv.width / k, Hh = cv.height / k, L = 36, R = 12, Tp = 30, Bm = 22;
  g.setTransform(k, 0, 0, k, 0, 0); g.clearRect(0, 0, W, Hh);
  const x = f => L + (W - L - R) * Math.log(f / 20) / Math.log(1000), y = db => Tp + (Hh - Tp - Bm) * (0.5 - db / 40);
  g.font = '600 9px Menlo, monospace'; g.textAlign = 'right'; g.lineWidth = 1;
  for (const db of [-18, -12, -6, 0, 6, 12, 18]) {
    g.strokeStyle = db === 0 ? 'rgba(217,164,65,.3)' : 'rgba(255,255,255,.06)';
    g.beginPath(); g.moveTo(L, y(db) + 0.5); g.lineTo(W - R, y(db) + 0.5); g.stroke();
    g.fillStyle = '#6a645a'; g.fillText((db > 0 ? '+' : '') + db, L - 6, y(db) + 3);
  }
  g.textAlign = 'center';
  for (const [f, t] of [[50, '50'], [100, '100'], [200, '200'], [500, '500'], [1000, '1k'], [2000, '2k'], [5000, '5k'], [10000, '10k']]) {
    g.strokeStyle = 'rgba(255,255,255,.05)'; g.beginPath(); g.moveTo(x(f) + 0.5, Tp); g.lineTo(x(f) + 0.5, Hh - Bm); g.stroke();
    g.fillStyle = '#6a645a'; g.fillText(t, x(f), Hh - 7);
  }
  g.beginPath();
  for (let i = 0; i <= 300; i++) { const f = 20 * Math.pow(1000, i / 300), px = x(f), py = y(Math.max(-20, Math.min(20, eqDb(f)))); if (i) g.lineTo(px, py); else g.moveTo(px, py); }
  g.strokeStyle = '#5fd6c6'; g.lineWidth = 2; g.shadowColor = '#5fd6c6'; g.shadowBlur = 6; g.stroke(); g.shadowBlur = 0; g.lineWidth = 1;
  g.lineTo(x(20000), y(0)); g.lineTo(x(20), y(0)); g.closePath(); g.fillStyle = 'rgba(95,214,198,.1)'; g.fill();
  // punti delle tre bande, sulla curva
  for (const [f, c] of [[V.eqLowFreq, '#e8a935'], [V.eqMidFreq, '#efe6d6'], [V.eqHighFreq, '#5fd6c6']]) {
    g.fillStyle = c; g.beginPath(); g.arc(x(f), y(Math.max(-20, Math.min(20, eqDb(f)))), 4, 0, 7); g.fill();
  }
  g.fillStyle = '#8a8378'; g.textAlign = 'left'; g.font = '700 9px Arial';
  g.fillText(T('INPUT EQ · ONLY WHAT ENTERS THE SPACE AND THE ECHO', 'EQ D\'INGRESSO · SOLO CIÒ CHE ENTRA NELLO SPAZIO E NELL\'ECO'), L, 17);
}

// linguette di HYBRID: mostrano la stanza e l'algoritmo scelti
function hybLabels() {
  const hv = UI.hybView === 'algo' ? 'algo' : 'room';
  document.querySelectorAll('#hybSel .hv').forEach(b => {
    b.classList.toggle('on', b.dataset.v === hv);
    const room = IRS.cur && (IRS.cur.loaded || IRS.cur.loading) ? curRoomName() : T('choose', 'scegli');
    const algo = (V.machine > 0.5 ? MACHINES[Math.round(V.machine)][0] + ' · ' : '') + TYPES[Math.round(V.type)][0];
    b.innerHTML = b.dataset.v === 'room' ? `<b>${T('ROOM', 'STANZA')}</b>${esc(room)}` : `<b>ALGO</b>${esc(algo)}`;
  });
}
// Algoritmi, stanze o ibrido: cambiano le manopole che contano
function modeUi() {
  const e = Math.round(V.engine), ir = e === 1, hy = e === 2;
  const rack = document.getElementById('rack');
  rack.classList.toggle('ir', ir); rack.classList.toggle('hyb', hy);
  const show = (id, on) => { const w = document.querySelector(`#controls [data-k="${id}"]`); if (w) w.classList.toggle('hide', !on); };
  show('decay', !ir); show('size', !ir); show('irDecay', ir); show('irLength', ir);
  for (const id of ['diffusion', 'chorus']) { const w = document.querySelector(`#controls [data-k="${id}"]`); if (w) w.classList.toggle('dis', ir); }
  // tipi: in HYBRID una riga sola di nomi brevi; Non-Lin e Reverse lì sono già la stanza
  document.querySelectorAll('#types .ty').forEach((b, i) => b.classList.toggle('dis', hy && i >= 7));
  const hv = UI.hybView === 'algo' ? 'algo' : 'room';
  rack.classList.toggle('hv-room', hv === 'room'); rack.classList.toggle('hv-algo', hv === 'algo');
  hybLabels();
  const pi = document.getElementById('pgIr');
  if (pi) { pi.classList.toggle('off', e === 0); pi.classList.toggle('nohyb', !hy); pi.classList.toggle('nosplit', V.irParts < 0.5); }
  if (e > 0 && !IRS.listed) { IRS.listed = true; send({ type: 'listIrs' }); }
  drawRooms(); showReadout(); fxUi();
}

// ---------------------------------------------------------------- stanze (IR)
const IRS = { items: [], listed: false, cur: null, q: '', open: {} };
const roomName = it => (IT && it.nameIt ? it.nameIt : it.name);
function curRoomName() {
  const c = IRS.cur; if (!c) return '';
  const it = IRS.items.find(x => x.path === c.path);
  return it ? roomName(it) : c.name || '';
}
function drawRooms() {
  const box = document.getElementById('rlist');
  if (!box) return;
  box.innerHTML = '';
  if (!IRS.items.length) {
    box.append(el('div', 'rempty', T('No rooms yet. Measure a space with NAVATA (the app), put WAV impulse responses in Documents/FCP NAVATA/IR, or use LOAD FILE.',
      'Ancora nessuna stanza. Misura uno spazio con NAVATA (l\'app), metti le risposte all\'impulso WAV in Documenti/FCP NAVATA/IR, oppure usa LOAD FILE.')));
  }
  const q = IRS.q.trim().toLowerCase();
  const items = IRS.items.filter(it => !q || [it.name, it.nameIt, it.cat, it.catIt].join(' ').toLowerCase().includes(q));
  if (IRS.items.length && !items.length) box.append(el('div', 'rempty', T('Nothing found.', 'Nessun risultato.')));
  const names = { MISURA: T('YOUR MEASUREMENTS', 'LE TUE MISURE'), IR: T('YOUR IR FOLDER', 'LA TUA CARTELLA IR'), NAVATA: T('NAVATA LIBRARY', 'LIBRERIA NAVATA') };
  const groups = ['MISURA', 'IR', 'NAVATA'];
  for (const it of items) if (!groups.includes(it.group)) groups.push(it.group);
  const row = it => {
    const r = el('div', 'ri' + (it.cat ? ' rsub' : '') + (IRS.cur && IRS.cur.path === it.path ? ' on' : ''), esc(roomName(it)));
    r.title = it.info ? (IT && it.infoIt ? it.infoIt : it.info) : it.path;
    r.onclick = () => { send({ type: 'loadIr', path: it.path }); IRS.cur = { path: it.path, name: it.name, loading: true }; drawRooms(); showRoomInfo(); };
    return r;
  };
  for (const g of groups) {
    const gi = items.filter(it => it.group === g);
    if (!gi.length) continue;
    box.append(el('div', 'rg', names[g] || g));
    const cats = [];
    for (const it of gi) if (it.cat && !cats.includes(it.cat)) cats.push(it.cat);
    for (const it of gi) if (!it.cat) box.append(row(it));
    for (const c of cats) {
      const ci = gi.filter(it => it.cat === c), key = g + '/' + c;
      const open = !!q || IRS.open[key] === true || (IRS.open[key] === undefined && IRS.cur && ci.some(it => it.path === IRS.cur.path));
      const h = el('div', 'rc' + (open ? ' open' : ''), `<i>${open ? '▾' : '▸'}</i>${esc(IT && ci[0].catIt ? ci[0].catIt : c)}<span>${ci.length}</span>`);
      h.onclick = () => { IRS.open[key] = !open; drawRooms(); };
      box.append(h);
      if (open) for (const it of ci) box.append(row(it));
    }
  }
  showRoomInfo();
}
function showRoomInfo() {
  hybLabels();
  const ri = document.getElementById('rinfo'), c = IRS.cur;
  ri.classList.toggle('err', !!(c && c.error));
  if (!c || (!c.loaded && !c.loading && !c.error)) { ri.textContent = T('No room loaded', 'Nessuna stanza caricata'); return; }
  if (c.loading) { ri.textContent = T('Loading ', 'Carico ') + curRoomName() + '…'; return; }
  if (c.error) { ri.textContent = T('Cannot read ', 'Non riesco a leggere ') + (c.name || '') + ': ' + c.error; return; }
  const io = c.sources > 1 || c.mics > 2 ? `${c.sources}×${c.mics}` : c.mics === 2 ? 'STEREO' : 'MONO';
  // Place: quante posizioni, e questa rispetto alla piu' forte e alla piu' vicina
  const pl = Math.round(V.irLevel) !== 1 ? '' : c.placeCount > 1 ? ` · ${c.placeCount} POS ${c.placeDb > -0.05 ? '0' : c.placeDb.toFixed(1)} dB +${Math.max(0, c.placeMs - 0.5).toFixed(1)} ms` : c.placeCount === 1 ? T(' · 1 POSITION', ' · 1 POSIZIONE') : '';
  const four = c.fileChannels === 4 ? ` <button class="tiny chsel" title="${esc(T('How the 4 channels of this file are read. Click to choose.', 'Come si leggono i 4 canali di questo file. Clic per scegliere.'))}">${CH4[c.routing] ? CH4[c.routing][0] : '4 CH'}${c.channels && c.channels !== 'auto' ? '' : ' ?'}</button>` : '';
  ri.innerHTML = `<span class="rn" title="${esc(curRoomName())}">${esc(curRoomName())}</span>RT ${c.rt > 0 ? c.rt.toFixed(2) + ' s' : '--'} · ${c.seconds.toFixed(1)} s · ${io} · ${Math.round(c.fs / 100) / 10} kHz${pl}${four}`;
  const cb = ri.querySelector('.chsel'); if (cb) cb.onclick = chMenu;
}
// file a 4 canali: true stereo, Ambisonics o quadrifonia. Il nome del file da' solo il suggerimento, la scelta resta nel progetto
const CH4 = {
  ts: ['TRUE STEREO', 'LL LR RL RR'], ambix: ['AMBIX', 'W Y Z X · SN3D'], fuma: ['FUMA', 'W X Y Z · W -3 dB'], quad: ['QUAD', 'L R Ls Rs'],
};
function chMenu(e) {
  e.stopPropagation();
  if (document.querySelector('.menu.ch4')) { closeMenus(); return; }
  closeMenus();
  const c = IRS.cur, m = el('div', 'menu ch4'), now = c.channels || 'auto';
  m.append(el('div', 'mh', T('4 CHANNELS OF THE FILE', '4 CANALI DEL FILE')));
  const add = (key, name, sub) => {
    const it = el('div', 'mi' + (now === key ? ' cur' : ''), `${now === key ? '● ' : ''}${esc(name)}<small>${esc(sub)}</small>`);
    it.onclick = () => { closeMenus(); send({ type: 'irChannels', key }); if (!H.plugin) { c.channels = key; c.routing = key === 'auto' ? 'ts' : key; } showRoomInfo(); };
    m.append(it);
  };
  add('auto', T('Automatic', 'Automatico'), T('from the file name', 'dal nome del file'));
  for (const k in CH4) add(k, CH4[k][0], CH4[k][1]);
  const r = e.currentTarget.getBoundingClientRect();
  placeAt(m, r.left, r.top - 8);
  m.style.top = Math.max(6, r.top - m.offsetHeight - 6) + 'px';
}
async function openNavata(what) {
  if (!H.openNavata) { setHelp(T('Available inside the plugin.', 'Si può fare dentro il plugin.')); return; }
  const ok = await H.openNavata(what);
  if (!ok && what === 'app') {
    setHelp(T('The NAVATA app is not installed: install it from the NAVATA page or with FCP Factory.', 'L\'app NAVATA non è installata: installala dalla pagina di NAVATA o con FCP Factory.'));
    if (H.openUrl) H.openUrl(T('https://felicianochiriaco.it/en/software-navata.html#download', 'https://felicianochiriaco.it/software-navata.html#download'));
  }
}
// file audio trascinato sul pannello (dal plugin su Mac): diventa l'impulso; con ALGORITHMS passa a ROOMS · IR
function useIrFile(p) {
  send({ type: 'loadIr', path: p }); IRS.cur = { path: p, name: p.split(/[\\/]/).pop(), loading: true }; showRoomInfo();
  if (V.engine === 0) { send({ type: 'begin', id: 'engine' }); setParam('engine', 1, true); send({ type: 'end', id: 'engine' }); }
}
window.navataDragOver = on => document.body.classList.toggle('dropping', !!on);
window.navataDrop = p => { document.body.classList.remove('dropping'); if (p) useIrFile(p); };
async function pickFile() {
  if (!H.pickIr) { setHelp(T('Opening files is available inside the plugin and the app.', 'Aprire i file si può fare dentro il plugin e l\'app.')); return; }
  try { const p = await H.pickIr(); if (p) useIrFile(p); } catch (e) {}
}

// ---------------------------------------------------------------- display: decadimento per bande
const CURVE = { low: [], mid: [], high: [], dt: 0.02, seconds: 0, rt: [0, 0, 0], empty: true };
function bandRt(a, dt) {  // T20 (da -5 a -25 dB) x 3, oppure quello che c'e'
  if (!a || a.length < 3) return 0;
  let pk = 0; for (let i = 1; i < a.length; i++) if (a[i] > a[pk]) pk = i;
  const top = a[pk];
  let i5 = -1, i25 = -1, i15 = -1;
  for (let i = pk; i < a.length; i++) {
    if (i5 < 0 && a[i] <= top - 5) i5 = i;
    if (i15 < 0 && a[i] <= top - 15) i15 = i;
    if (a[i] <= top - 25) { i25 = i; break; }
  }
  if (i5 >= 0 && i25 > i5) return (i25 - i5) * dt * 3;
  if (i5 >= 0 && i15 > i5) return (i15 - i5) * dt * 6;
  return 0;
}
function setCurve(ev) {
  if (ev.empty) { Object.assign(CURVE, { low: [], mid: [], high: [], empty: true, rt: [0, 0, 0] }); showReadout(); return; }
  Object.assign(CURVE, { low: ev.low || [], mid: ev.mid || [], high: ev.high || [], dt: ev.dt || 0.02, seconds: ev.seconds || 0, empty: false });
  CURVE.rt = [bandRt(CURVE.low, CURVE.dt), bandRt(CURVE.mid, CURVE.dt), bandRt(CURVE.high, CURVE.dt)];
  showReadout();
}
// nel browser: curve calcolate qui (decadimenti esponenziali per banda, con pre-delay e attack)
function fakeCurve() {
  const e = Math.round(V.engine), ir = e === 1;
  if (e > 0 && !(IRS.cur && IRS.cur.loaded)) { setCurve({ empty: true }); return; }
  const rr = (IRS.cur && IRS.cur.rt) || 2.2, irT = [1.18, 1, 0.68].map(x => x * rr * V.irDecay * V.irSize / 100), alT = [V.decay * V.bass, V.decay, V.decay * Math.min(1.2, V.treble * 0.75)];
  const t60 = ir ? irT : e === 2 ? alT.map((v, i) => (V.route > 0.5 ? irT[i] + v : (1 - V.blend / 100) * irT[i] + V.blend / 100 * v)) : alT;
  if (!ir && Math.round(V.type) === 7) t60.fill(0.15);
  const echoS = V.echoOn > 0.5 ? (V.echoSync > 0.5 ? NOTE_BEATS[Math.round(V.echoNote)] * 0.5 : V.echoTime / 1000) * 6 : 0;
  const len = Math.min(12, Math.max(0.6, Math.max(...t60) * 1.6 + V.preDelay / 1000 + 0.3 + echoS)), dt = 0.02, n = Math.round(len / dt);
  const mk = rt => Array.from({ length: n }, (_, i) => {
    const t = i * dt - V.preDelay / 1000;
    if (t < 0) return -90;
    let db = -60 * t / Math.max(0.05, rt);
    if (!ir && Math.round(V.type) === 8) db = -60 * Math.max(0, V.decay * 0.8 - t) / Math.max(0.05, V.decay) - (t > V.decay * 0.8 ? 90 : 0);
    if (!ir && Math.round(V.type) === 7 && t > V.decay * 2) db = -90;
    const att = V.attack / 100 * 0.3;
    if (att > 0 && t < att) db += 20 * Math.log10(Math.max(1e-3, t / att));
    return Math.max(-90, db + (Math.random() - 0.5) * 1.2);
  });
  const lo = mk(t60[0]), mi = mk(t60[1]), hi = mk(t60[2]);
  // eco (prova nel browser): ripetizioni sopra la coda
  if (V.echoOn > 0.5) {
    const T = V.echoSync > 0.5 ? NOTE_BEATS[Math.round(V.echoNote)] * 0.5 : V.echoTime / 1000, fb = V.echoFeedback / 100;
    for (const [a, tilt] of [[lo, V.echoLowCut > 200 ? -6 : 0], [mi, 0], [hi, V.echoHighCut < 5000 ? -8 : 0]])
      for (let k = 1; k < 60; k++) {
        const t = k * T, db = V.echoLevel + 20 * Math.log10(Math.max(1e-4, Math.min(1, fb) ** (k - 1))) + tilt * (k - 1) / 2;
        if (t >= len || db < -70) break;
        for (let j = 0; j < 3; j++) {
          const i = Math.round(t / dt) + j;
          if (i < a.length) a[i] = 10 * Math.log10(10 ** (a[i] / 10) + 10 ** ((db - 6 * j) / 10));
        }
      }
  }
  setCurve({ dt, low: lo, mid: mi, high: hi, seconds: len });
}
const CV = { ctx: null };
// tele del display alla risoluzione vera (2 x i pixel CSS): niente testo stirato
function sizeCanvas(cv) {
  const w = cv.clientWidth, h = cv.clientHeight;
  if (!w || !h) return 0;
  if (cv.width !== w * 2 || cv.height !== h * 2) { cv.width = w * 2; cv.height = h * 2; }
  return 2;
}
// area del grafico: sotto la lettura (nome, tempo, bande) e i tasti in alto a destra
const curvePlot = (w, h) => ({ x: 42, y: 70, w: w - 42 - 18, h: h - 70 - 22 });
function drawCurve() {
  const cv = document.getElementById('curve'), k = sizeCanvas(cv);
  if (!k) return;
  const g = CV.ctx || (CV.ctx = cv.getContext('2d')), w = cv.width / k, h = cv.height / k;
  g.setTransform(k, 0, 0, k, 0, 0); g.clearRect(0, 0, w, h);
  const P = curvePlot(w, h), L = P.x, Tp = P.y, Rx = P.x + P.w, By = P.y + P.h;
  const span = Math.max(0.5, CURVE.empty ? Math.max(1, V.decay) : Math.min(CURVE.seconds || 1, Math.max(1, (CURVE.rt[1] || 1) * 1.4 + V.preDelay / 1000 + 0.15)));
  const x = t => L + P.w * t / span, y = db => Tp + P.h * Math.min(1, -db / 72);
  // griglia
  g.font = '600 9px Menlo, monospace'; g.textAlign = 'right'; g.lineWidth = 1;
  for (let db = 0; db >= -72; db -= 12) {
    g.strokeStyle = db === 0 ? 'rgba(217,164,65,.28)' : 'rgba(255,255,255,.06)';
    g.beginPath(); g.moveTo(L, y(db) + 0.5); g.lineTo(Rx, y(db) + 0.5); g.stroke();
    g.fillStyle = '#6a645a'; g.fillText(db === 0 ? '0 dB' : String(db), L - 6, y(db) + 3);
  }
  const step = [0.05, 0.1, 0.2, 0.25, 0.5, 1, 2, 5].find(s => span / s <= 8) || 5;
  g.textAlign = 'center';
  for (let t = 0; t <= span + 1e-6; t += step) {
    g.strokeStyle = 'rgba(255,255,255,.05)';
    g.beginPath(); g.moveTo(x(t) + 0.5, Tp); g.lineTo(x(t) + 0.5, By); g.stroke();
    const lab = step < 1 ? (t * 1000).toFixed(0) + (t + step > span + 1e-6 ? ' ms' : '') : t.toFixed(0) + ' s';
    g.fillStyle = '#6a645a'; g.fillText(lab, Math.min(Rx - 14, x(t)), By + 14);
  }
  if (CURVE.empty) {
    g.fillStyle = '#8a8378'; g.font = '600 13px Helvetica Neue, Arial'; g.textAlign = 'center';
    g.fillText(Math.round(V.engine) >= 1 ? T('Choose a room on the left', 'Scegli una stanza a sinistra') : T('Computing…', 'Calcolo…'), (L + Rx) / 2, (Tp + By) / 2);
    return;
  }
  const n = Math.min(CURVE.mid.length, Math.ceil(span / CURVE.dt) + 1);
  const path = a => { g.beginPath(); for (let i = 0; i < n && i < a.length; i++) { const px = x(i * CURVE.dt), py = y(Math.max(-72, a[i])); if (i) g.lineTo(px, py); else g.moveTo(px, py); } };
  const band = (a, col, fill) => {
    if (!a.length) return;
    if (fill) {
      path(a); g.lineTo(x(Math.min(n, a.length) * CURVE.dt), y(-72)); g.lineTo(x(0), y(-72)); g.closePath();
      const gr = g.createLinearGradient(0, Tp, 0, By); gr.addColorStop(0, fill); gr.addColorStop(1, 'rgba(0,0,0,0)');
      g.fillStyle = gr; g.fill();
    }
    path(a);
    g.strokeStyle = col; g.lineWidth = 1.6; g.shadowColor = col; g.shadowBlur = 6; g.stroke(); g.shadowBlur = 0;
  };
  band(CURVE.mid, '#efe6d6', 'rgba(240,195,106,.16)');
  band(CURVE.low, '#e8a935');
  band(CURVE.high, '#5fd6c6');
  g.lineWidth = 1;
  // pre-delay
  if (V.preDelay > 0.5) {
    g.setLineDash([4, 4]); g.strokeStyle = 'rgba(240,195,106,.4)';
    g.beginPath(); g.moveTo(x(V.preDelay / 1000), Tp); g.lineTo(x(V.preDelay / 1000), By); g.stroke(); g.setLineDash([]);
  }
  // stanza: dove finiscono il diretto e le prime riflessioni e comincia la coda
  const mk = V.irReverse > 0.5 || V.engine < 0.5 || !IRS.cur || !IRS.cur.loaded ? null : irMarks();
  if (mk) {
    const split = V.irParts > 0.5, t0 = V.preDelay / 1000, xd = x(t0 + mk.direct / 1000), xs = x(t0 + mk.split / 1000);
    g.font = '700 8px Arial'; g.textAlign = 'left';
    const line = (px, a) => { if (px > Rx) return; g.setLineDash([2, 3]); g.strokeStyle = `rgba(95,214,198,${a})`; g.beginPath(); g.moveTo(px + 0.5, Tp); g.lineTo(px + 0.5, By); g.stroke(); g.setLineDash([]); };
    if (split || V.irLevel > 0.5) line(xd, 0.45);
    line(xs, split ? 0.8 : 0.35);
    g.fillStyle = `rgba(95,214,198,${split ? 0.95 : 0.5})`;
    if (xs < Rx - 40) g.fillText('TAIL ' + Math.round(mk.split) + ' ms', xs + 4, By - 5);
    if (split && xs - xd > 34) { g.textAlign = 'right'; g.fillText('EARLY', xs - 4, By - 5); }
  }
  // freeze: velo sulla coda
  if (V.freeze > 0.5) { g.fillStyle = 'rgba(95,214,198,.07)'; g.fillRect(L, Tp, P.w, P.h); }
}
// gli stessi conti di irMarks() nel motore (Reverb.cpp), in ms
function irMarks() {
  const c = IRS.cur, k = V.irSize / 100, lv = Math.round(V.irLevel);
  const direct = lv === 2 ? (c.onsetMs || 0) * k : lv === 1 && c.placeCount > 0 ? Math.max(0, c.placeMs * k) : 0.5;
  return { direct, split: direct + (V.irParts > 0.5 ? Math.max(5, (c.mixMs || 80) * k + V.irSplit) : 80) };
}
function showReadout() {
  const r = document.getElementById('readout');
  if (!r) return;
  const e = Math.round(V.engine);
  const room = IRS.cur && IRS.cur.loaded ? curRoomName() : T('NO ROOM', 'NESSUNA STANZA');
  const algo = (V.machine > 0.5 ? MACHINES[Math.round(V.machine)][0] + ' · ' : '') + TYPES[Math.round(V.type)][0];
  const name = (e === 1 ? room : e === 2 ? room + (V.route > 0.5 ? ' → ' : ' + ') + algo : algo) + (V.era > 0.5 ? ' · ' + ERAS[Math.round(V.era)] : '');
  const rt = CURVE.rt, s = v => v > 0 ? (v < 1 ? Math.round(v * 1000) + ' ms' : v.toFixed(2) + ' s') : '--';
  const big = CURVE.empty ? '--' : s(rt[1]);
  r.innerHTML = `<div class="name">${esc(name)}</div><div class="row"><div class="big">${big.replace(/ (ms|s)$/, '<small>$1</small>')}</div><div class="bcol">` +
    `<div class="bands"><i class="l">LOW ${s(rt[0])}</i> · <i class="m">MID ${s(rt[1])}</i> · <i class="h">HIGH ${s(rt[2])}</i></div>` +
    (METERS.locked ? `<div class="bands" style="color:#e0503a">${T('ENTER YOUR EMAIL TO USE NAVATA', 'INSERISCI L\'EMAIL PER USARE NAVATA')}</div>`
      : METERS.duckDb < -0.5 ? `<div class="bands">DUCK ${METERS.duckDb.toFixed(1)} dB</div>` : '') + '</div></div>';
}

const LV_DB = i => -48 + 51 * i / 31;
const LV = [{ v: -90, hold: -90, t: 0 }, { v: -90, hold: -90, t: 0 }, { v: -90, hold: -90, t: 0 }];

// ---------------------------------------------------------------- stato
let curveTimer = 0;
function setParam(id, v, fromUser) {
  const p = P[id];
  v = Math.min(p.max, Math.max(p.min, v));
  if (p.steps === 2) v = v > 0.5 ? 1 : 0;
  else if (p.steps) v = Math.round(v);
  const changed = V[id] !== v;
  V[id] = v;
  if (widgets[id]) widgets[id]();
  if (fromUser) { send({ type: 'set', id, value: v }); markPresetEdited(); }
  if (changed) {
    showReadout();
    if (/^eq/.test(id)) drawEq();
    if (/^(eq|echo|spec|active)/.test(id)) fxUi();
    if (!H.plugin) { clearTimeout(curveTimer); curveTimer = setTimeout(fakeCurve, 120); }
  }
}
function markPresetEdited() { showPresetName(true); }
function applyValues(vals, fromUser = true) {
  for (const k in P) {
    if (LIVE.includes(k)) continue;
    const v = vals[k] !== undefined ? vals[k] : P[k].def;
    if (fromUser) send({ type: 'begin', id: k });
    setParam(k, v, fromUser);
    if (fromUser) send({ type: 'end', id: k });
  }
}
function showPresetName(edited) { document.getElementById('presetName').textContent = UI.preset + (edited ? ' *' : ''); }
const needIr = p => p.ir && (!IRS.cur || IRS.cur.path !== p.ir || (IRS.cur.channels || 'auto') !== (p.irCh || 'auto'));
function loadPreset(pr) {
  applyValues(pr.values || pr.p || {});
  if (needIr(pr)) { send({ type: 'loadIr', path: pr.ir, channels: pr.irCh || 'auto' }); IRS.cur = { path: pr.ir, name: pr.ir.split(/[\\/]/).pop(), loading: true }; showRoomInfo(); }
  UI.preset = pr.name; showPresetName(); saveUi();
}
function stepPreset(d) {
  const a = allPresets(), i = Math.max(0, a.findIndex(p => p.name === UI.preset));
  loadPreset(a[(i + d + a.length) % a.length]);
}
function closeMenus() { document.querySelectorAll('.menu,.sub').forEach(m => m.remove()); }
function placeAt(m, x, y, alt) {
  document.body.append(m);
  if (x + m.offsetWidth > innerWidth - 6) x = alt !== undefined ? alt - m.offsetWidth : innerWidth - 6 - m.offsetWidth;
  if (y + m.offsetHeight > innerHeight - 6) y = Math.max(6, innerHeight - 6 - m.offsetHeight);
  m.style.left = Math.max(6, x) + 'px'; m.style.top = Math.max(6, y) + 'px';
}
function presetMenu() {
  closeMenus();
  const m = el('div', 'menu'), cur = UI.preset;
  const item = (html, cls, onClick) => { const d = el('div', 'mi ' + (cls || ''), html); if (onClick) d.onclick = e => { e.stopPropagation(); onClick(); }; return d; };
  const presetItem = (pr, label) => item(esc(label || pr.name) + (pr.d ? `<small>${esc(pr.d[IT ? 1 : 0])}</small>` : ''), pr.name === cur ? 'cur' : '', () => { closeMenus(); loadPreset(pr); });
  const fly = (row, fill) => {
    row.classList.add('fly');
    row.addEventListener('mouseenter', () => {
      document.querySelectorAll('.sub').forEach(x => x.remove()); m.querySelectorAll('.mi.open').forEach(x => x.classList.remove('open'));
      row.classList.add('open');
      const sb = el('div', 'sub'); fill(sb);
      const r = row.getBoundingClientRect(); placeAt(sb, r.right + 2, r.top - 6, r.left - 2);
    });
  };
  m.addEventListener('mouseover', e => { const r = e.target.closest('.mi'); if (r && !r.classList.contains('fly')) { document.querySelectorAll('.sub').forEach(x => x.remove()); m.querySelectorAll('.mi.open').forEach(x => x.classList.remove('open')); } });
  m.append(item('Init<small>' + T('Starting values', 'Valori di partenza') + '</small>', cur === 'Init' ? 'cur' : '', () => { closeMenus(); loadPreset({ name: 'Init', p: {} }); }));
  m.append(el('div', 'msep'));
  const fc = item('<b>Feliciano Chiriaco</b>', 'fc');
  fly(fc, sb => { for (const g of FC_PRESETS) { const best = g.items.filter(x => x.fc); if (!best.length) continue; sb.append(el('div', 'mh', esc(g.name[IT ? 1 : 0]))); best.forEach(pr => sb.append(presetItem(pr))); } });
  m.append(fc, el('div', 'msep'));
  for (const g of FC_PRESETS) {
    const row = item(esc(g.name[IT ? 1 : 0]));
    fly(row, sb => {
      if (!g.byMachine) { g.items.forEach(pr => sb.append(presetItem(pr))); return; }
      // macchine: un titolo per macchina, voci senza il nome ripetuto, su piu' colonne
      sb.classList.add('cols');
      let last = '';
      for (const pr of g.items) {
        const mn = (MACHINES[pr.values.machine] || [''])[0];
        if (mn !== last) { sb.append(el('div', 'mh', esc(mn))); last = mn; }
        sb.append(presetItem(pr, pr.name.startsWith(mn + ' ') ? pr.name.slice(mn.length + 1) : pr.name));
      }
    });
    m.append(row);
  }
  m.append(el('div', 'msep'));
  const mine = item(T('My presets', 'I miei preset') + (USER_PRESETS.length ? `<span class="cnt">${USER_PRESETS.length}</span>` : ''));
  fly(mine, sb => {
    if (!USER_PRESETS.length) sb.append(el('div', 'mempty', T('No presets saved yet', 'Nessun preset salvato')));
    USER_PRESETS.forEach((u, i) => {
      const r = item(esc(u.name) + (u.ir ? `<small>${esc(u.ir.split(/[\\/]/).slice(-2).join(' / '))}</small>` : ''), u.name === cur ? 'cur' : '', () => { closeMenus(); loadPreset(u); });
      const x = el('em', 'del', '×'); x.title = T('Delete this preset', 'Elimina questo preset');
      x.onclick = e => {
        e.stopPropagation();
        if (!x.classList.contains('ask')) { x.classList.add('ask'); x.textContent = T('Delete?', 'Elimina?'); return; }
        USER_PRESETS.splice(i, 1); saveUserPresets(); presetMenu();
      };
      r.append(x); sb.append(r);
    });
  });
  m.append(mine);
  const sv = el('div', 'msave');
  sv.innerHTML = `<input maxlength="40" placeholder="${T('Name of the new preset', 'Nome del nuovo preset')}"><button>${T('Save', 'Salva')}</button>`;
  const inp = sv.querySelector('input');
  inp.value = UI.preset !== 'Init' && USER_PRESETS.some(u => u.name === UI.preset) ? UI.preset : '';
  const doSave = () => {
    const n = inp.value.trim(); if (!n) { inp.focus(); return; }
    if (n === 'Init' || allPresets().some(p => !p.user && p.name === n)) { inp.value = ''; inp.placeholder = T('Name used by a factory preset', 'Nome usato da un preset di fabbrica'); inp.focus(); return; }
    const k = USER_PRESETS.findIndex(x => x.name === n);
    const btn = sv.querySelector('button');
    if (k >= 0 && btn.dataset.ask !== n) { btn.dataset.ask = n; btn.textContent = T('Replace?', 'Sostituisci?'); return; }
    const snap = snapshot(), pr = { name: n, values: snap.values };
    if (snap.ir && Math.round(V.engine) >= 1) { pr.ir = snap.ir; if (snap.irCh) pr.irCh = snap.irCh; }   // il preset ricorda anche la stanza
    if (k >= 0) USER_PRESETS[k] = pr; else USER_PRESETS.push(pr);
    USER_PRESETS.sort((a, b) => a.name.localeCompare(b.name));
    saveUserPresets(); UI.preset = n; showPresetName(); saveUi(); closeMenus();
  };
  sv.querySelector('button').onclick = e => { e.stopPropagation(); doSave(); };
  inp.oninput = () => { const b = sv.querySelector('button'); delete b.dataset.ask; b.textContent = T('Save', 'Salva'); };
  inp.onkeydown = e => { e.stopPropagation(); if (e.key === 'Enter') doSave(); if (e.key === 'Escape') closeMenus(); };
  sv.onclick = e => e.stopPropagation();
  m.append(sv);
  const r = document.getElementById('presetName').getBoundingClientRect();
  placeAt(m, r.left, r.bottom + 6);
}
document.addEventListener('keydown', e => { if (e.key === 'Escape' && document.querySelector('.menu,.sub')) { closeMenus(); e.preventDefault(); } });
document.addEventListener('pointerdown', e => { if (!(e.target.closest && e.target.closest('.menu,.sub,#presetName,#ioBtn,#mplate,.chsel'))) closeMenus(); });
function snapshot() {
  const s = {};
  for (const k in P) if (!LIVE.includes(k)) s[k] = V[k];
  const c = IRS.cur && IRS.cur.loaded ? IRS.cur : null, r = { values: s, preset: UI.preset, ir: c ? c.path : '' };
  if (c && c.channels && c.channels !== 'auto') r.irCh = c.channels;
  return r;
}
function selectSlot(i) {
  if (i === UI.slot) return;
  UI.slots[UI.slot] = snapshot();
  UI.slot = i;
  const s = UI.slots[i];
  if (s) {
    applyValues(s.values);
    if (needIr(s)) { send({ type: 'loadIr', path: s.ir, channels: s.irCh || 'auto' }); IRS.cur = { path: s.ir, name: s.ir.split(/[\\/]/).pop(), loading: true }; }
    UI.preset = s.preset || 'Init'; showPresetName();
  }
  refreshSlots(); saveUi();
}
function refreshSlots() { document.querySelectorAll('.mbtn').forEach((b, i) => b.classList.toggle('on', i === UI.slot)); }

const tipEl = document.getElementById('tip');
function tip(e, id) {
  if (!e) { tipEl.classList.remove('show'); return; }
  tipEl.textContent = fmt(id, V[id]);
  tipEl.style.left = e.clientX + 16 + 'px'; tipEl.style.top = e.clientY - 10 + 'px';
  tipEl.classList.add('show');
}
function showHelp(id) { setHelp(id ? help(id) : ' '); }
// il testo d'aiuto sta sempre intero: una riga se basta, altrimenti due, e solo se non bastano carattere piu' piccolo
function setHelp(text) {
  const el = document.getElementById('help');
  el.textContent = text;
  el.classList.remove('two'); el.style.fontSize = '';
  if (el.scrollWidth <= el.clientWidth + 1) return;
  el.classList.add('two');
  for (let fs = 10.5; fs >= 8; fs -= 0.5) {
    el.style.fontSize = fs + 'px';
    if (el.scrollHeight <= el.clientHeight + 1) return;
  }
}

// ---------------------------------------------------------------- meter
const METERS = { inPeakDb: -90, outPeakDb: -90, wetPeakDb: -90, duckDb: 0, sr: 48000, conv: false, locked: false };
let lastDuck = 0;
function showMeters() {
  const now = performance.now();
  const dbs = [METERS.inPeakDb, METERS.wetPeakDb, METERS.outPeakDb];
  document.querySelectorAll('.lrow2').forEach((row, k) => {
    const L = LV[k], db = dbs[k];
    L.v = db > L.v ? db : L.v - 0.6;
    if (db >= L.hold || now - L.t > 1500) { L.hold = db; L.t = now; }
    const hi = L.hold;
    row.querySelectorAll('i').forEach((s, i) => { s.classList.toggle('on', LV_DB(i) <= L.v); s.classList.toggle('hold', i > 0 && LV_DB(i) <= hi && LV_DB(i + 1) > hi && LV_DB(i) > L.v); });
    row.querySelector('em').textContent = hi < -89 ? '-inf' : (hi > 0 ? '+' : '') + hi.toFixed(1);
  });
  if (Math.abs(METERS.duckDb - lastDuck) > 0.3 || (METERS.duckDb > -0.5) !== (lastDuck > -0.5)) { lastDuck = METERS.duckDb; showReadout(); }
}
let fakeT = 0;
function fakeMeters(dt) {  // prova nel browser: un colpo ogni 1,2 s e la coda che lo segue
  fakeT += dt;
  const ph = fakeT % 1.2, hit = ph < 0.08;
  const rr = (IRS.cur && IRS.cur.rt) || 2.2, rt = Math.round(V.engine) === 1 ? rr * V.irDecay * V.irSize / 100 : Math.round(V.engine) === 2 ? Math.max(V.decay, rr * V.irDecay) : V.decay;
  METERS.inPeakDb = hit ? -8 : -90;
  const wet = -14 - 60 * Math.max(0, ph - V.preDelay / 1000) / rt + 20 * Math.log10(Math.max(0.01, V.mix / 100));
  METERS.wetPeakDb = V.active > 0.5 ? Math.max(-90, wet) : -90;
  METERS.outPeakDb = Math.max(METERS.inPeakDb * (V.mix < 100 ? 1 : 0) - (V.mix > 50 ? 6 * (V.mix - 50) / 50 : 0), METERS.wetPeakDb) + V.output;
  METERS.duckDb = V.duck > 0 && hit ? -V.duck : 0;
}

let last = performance.now();
function frame(t) {
  requestAnimationFrame(frame);
  const dt = Math.min(0.1, Math.max(0, (t - last) / 1000)); last = t;
  if (!H.plugin) fakeMeters(dt);
  showMeters(); drawCurve();
  const ac = document.getElementById('art');
  if (sizeCanvas(ac)) drawArt(ac, { x: 0, y: 0, w: ac.width / 2, h: ac.height / 2 }, V, METERS, dt);
  if (UI.scope) {
    if (!H.plugin) { demoAcc += dt; if (demoAcc >= 0.033) { demoScope(demoAcc, V); demoAcc = 0; } }
    scDraw();
  }
}
let demoAcc = 0;

H.onEvent(ev => {
  if (!ev || !ev.type) return;
  if (ev.type === 'params') { for (const k in ev.values) if (P[k]) setParam(k, ev.values[k], false); }
  else if (ev.type === 'meters') {
    const wasLocked = METERS.locked;
    Object.assign(METERS, ev.m);
    if (wasLocked !== METERS.locked) showReadout();
  } else if (ev.type === 'ui' && ev.data) {
    Object.assign(UI, ev.data);
    UI.preset = UI.preset || 'Init'; showPresetName(); refreshSlots(); showPage(); applyScopeUi();
  } else if (ev.type === 'layout') { Object.assign(IO, ev); showIo(); }
  else if (ev.type === 'scope') { if (UI.scope) scopeEvent(ev); }
  else if (ev.type === 'curve') setCurve(ev);
  else if (ev.type === 'irs') { IRS.items = ev.items || []; IRS.listed = true; drawRooms(); }
  else if (ev.type === 'ir') {
    IRS.cur = ev.loaded ? { path: ev.path, name: ev.name || '', loaded: true, rt: ev.rt || 0, sources: ev.sources || 1, mics: ev.mics || 1, seconds: ev.seconds || 0, fs: ev.fs || 48000,
      mixMs: ev.mixMs || 80, onsetMs: ev.onsetMs || 0, placeCount: ev.placeCount || 0, placeMs: ev.placeMs || 0, placeDb: ev.placeDb || 0,
      fileChannels: ev.fileChannels || 0, routing: ev.routing || '', channels: ev.channels || 'auto' }
      : ev.error ? { path: ev.path, name: ev.name || ev.path, error: ev.error } : null;
    drawRooms(); showReadout(); showCurRoom(); if (!H.plugin) fakeCurve();
  }
});
// porta in vista nell'elenco la stanza che suona (solo quando ne arriva una nuova, così non si combatte con chi scorre)
function showCurRoom() {
  const box = document.getElementById('rlist'), r = box && box.querySelector('.ri.on');
  if (!r) return;
  const top = r.offsetTop - box.offsetTop, h = box.clientHeight;
  if (top < box.scrollTop || top + r.offsetHeight > box.scrollTop + h) box.scrollTop = Math.max(0, top - (h - r.offsetHeight) / 2);
}

// ---------------------------------------------------------------- formato e ordine dei canali
const IO = { key: 'stereo', name: 'Stereo', chosen: 'auto', channels: 2, choices: [], inOrder: 'smpte', outOrder: 'smpte',
  orders: [{ key: 'smpte', name: 'SMPTE / ITU' }, { key: 'film', name: 'Film / Pro Tools' }, { key: 'dts', name: 'DTS' }, { key: 'aac', name: 'AAC / MPEG' }] };
// prova nel browser: gli stessi formati, nomi e ordini del nucleo (NavataCore.cpp)
const FAKE_FORMATS = [['mono', 1], ['stereo', 2], ['quad', 4], ['ambi1', 4], ['5.1', 6], ['7.1', 8], ['octo', 8], ['ambi2', 9], ['7.1.4', 12], ['discrete', 12], ['ambi3', 16]];
const FAKE_NAMES = { mono: 'M', stereo: 'L R', quad: 'L R Ls Rs', '5.1': 'L R C LFE Ls Rs', '7.1': 'L R C LFE Ls Rs Lrs Rrs', '7.1.4': 'L R C LFE Ls Rs Lrs Rrs Ltf Rtf Ltr Rtr',
  octo: 'L22 R22 L67 R67 L112 R112 L157 R157', ambi1: 'W Y Z X', ambi2: 'W Y Z X V T R S U', ambi3: 'W Y Z X V T R S U Q O M K L N P' };
const FAKE_LNAME = { mono: 'Mono', stereo: 'Stereo', quad: 'Quad', ambi1: 'Ambisonics 1st order (AmbiX)', '5.1': '5.1', '7.1': '7.1', octo: 'Octophony',
  ambi2: 'Ambisonics 2nd order (AmbiX)', '7.1.4': '7.1.4 Atmos bed', ambi3: 'Ambisonics 3rd order (AmbiX)', discrete: 'Discrete / WFS' };
function fakeOrders(key, n) {
  const id = Array.from({ length: n }, (_, i) => i), f71 = [0, 2, 1, 7, 3, 4, 5, 6, 8, 9, 10, 11], d71 = [0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 10, 11], a71 = [1, 2, 0, 7, 3, 4, 5, 6, 8, 9, 10, 11];
  const fam = /^ambi/.test(key) ? [['ambix', 'AmbiX (ACN / SN3D)', id], ['n3d', 'ACN / N3D', id], ['fuma', 'FuMa (B-format)', [0, 2, 3, 1, 8, 6, 4, 5, 7, 15, 13, 11, 9, 10, 12, 14].slice(0, n)]]
    : /^(5|7)/.test(key) ? [['smpte', 'SMPTE / ITU', id], ['film', 'Film / Pro Tools', n === 6 ? [0, 2, 1, 5, 3, 4] : f71.slice(0, n)], ['dts', 'DTS', n === 6 ? [0, 1, 4, 5, 2, 3] : d71.slice(0, n)], ['aac', 'AAC / MPEG', n === 6 ? [1, 2, 0, 5, 3, 4] : a71.slice(0, n)]]
    : key === 'stereo' ? [['lr', 'L R', id], ['rl', 'R L (swapped)', [1, 0]]] : key === 'quad' ? [['quad', 'L R Ls Rs', id], ['quadring', 'Ring: L R Rs Ls', [0, 1, 3, 2]]]
    : key === 'octo' ? [['octpairs', 'Pairs, front to back', id], ['octcw', 'Ring, clockwise', [0, 1, 7, 2, 6, 3, 5, 4]], ['octccw', 'Ring, counter-clockwise', [0, 7, 1, 6, 2, 5, 3, 4]]]
    : key === 'discrete' ? [['fwd', '1 to N', id], ['rev', 'N to 1 (reversed)', id.map(i => n - 1 - i)]] : [];
  return fam;
}
function applyFakeLayout(key, n) {
  const names = (FAKE_NAMES[key] || '').split(' ').filter(Boolean); while (names.length < n) names.push(String(names.length + 1));
  const ords = fakeOrders(key, n);
  const pick = k => ords.find(o => o[0] === k) || ords[0];
  const seq = p => { const b = []; p.forEach((bi, c) => b[bi] = names[c]); return b.join(' '); };
  const oi = pick(IO.inOrder), oo = pick(IO.outOrder);
  const ev = { type: 'layout', key, name: FAKE_LNAME[key] || key, chosen: 'auto', channels: n, choices: [{ key, name: FAKE_LNAME[key] || key }],
    names: names.slice(0, n), inOrder: oi ? oi[0] : '', outOrder: oo ? oo[0] : '', inMap: oi ? oi[2] : names.map((_, i) => i), outMap: oo ? oo[2] : names.map((_, i) => i),
    orders: ords.map(o => ({ key: o[0], name: o[1], seq: seq(o[2]) })) };
  Object.assign(IO, ev); showIo();
}
let VERSION_SHORT = '1.0';
function showIo() {
  document.getElementById('ver').textContent = 'NAVATA ' + VERSION_SHORT;
  const b = document.getElementById('ioBtn');
  b.textContent = String(IO.name || IO.key || '').toUpperCase() + (IO.chosen && IO.chosen !== 'auto' ? ' *' : '');
  b.classList.toggle('on', IO.chosen && IO.chosen !== 'auto');
  const info = document.getElementById('scopeInfo');
  if (info) {
    const on = (IO.orders || []).find(o => o.key === IO.outOrder), oi = (IO.orders || []).find(o => o.key === IO.inOrder);
    info.innerHTML = `<b>${esc(String(IO.channels || 2))} CH</b> · ${esc(String(IO.name || '').replace(/ \(AmbiX\)| bed$/, ''))}` + (on ? `<br>${esc(oi && oi.key !== on.key ? 'IN ' + oi.name + ' · OUT ' + on.name : on.name)}` : '<br>&nbsp;');
    info.title = info.textContent;
  }
  b.title = T('Format of the track: stereo, quad, surround, Ambisonics, octophony or discrete channels for WFS. Click to choose.',
    'Formato della traccia: stereo, quadrifonia, surround, Ambisonics, ottofonia o canali discreti per la WFS. Clic per scegliere.');
}
window.__navataVersion = v => { VERSION_SHORT = String(v).replace(/\.0$/, ''); showIo(); };
function ioMenu(e) {
  e.stopPropagation();
  if (document.querySelector('.menu.io')) { closeMenus(); return; }
  closeMenus();
  const m = el('div', 'menu io');
  m.append(el('div', 'mh', T('Channels of the track: ', 'Canali della traccia: ') + IO.channels));
  const cols = el('div', 'iocols'); m.append(cols);
  const fc = el('div', 'iocol'); cols.append(fc);
  fc.append(el('div', 'mh', T('FORMAT', 'FORMATO')));
  const fmtItem = (key, name, sub) => {
    const on = (IO.chosen || 'auto') === key;
    const it = el('div', 'mi' + (on ? ' cur' : ''), `${on ? '● ' : ''}${esc(name)}${sub ? `<small>${esc(sub)}</small>` : ''}`);
    it.onclick = () => { send({ type: 'format', key }); IO.chosen = key; showIo(); closeMenus(); };
    fc.append(it);
  };
  fmtItem('auto', T('Automatic', 'Automatico'), T('From the channel count: ', 'Dal numero di canali: ') + (IO.choices.find(c => c.key === IO.key)?.name || IO.name || ''));
  for (const c of IO.choices || []) fmtItem(c.key, c.name);
  if ((IO.orders || []).length > 1) {
    for (const [side, label] of [['inOrder', T('INPUT order', 'Ordine INGRESSO')], ['outOrder', T('OUTPUT order', 'Ordine USCITA')]]) {
      const c = el('div', 'iocol'); cols.append(c);
      c.append(el('div', 'mh', label));
      for (const o of IO.orders) {
        const it = el('div', 'mi' + (IO[side] === o.key ? ' cur' : ''), `${IO[side] === o.key ? '● ' : ''}${esc(o.name)}<small class="seq">${esc(o.seq || '')}</small>`);
        it.onclick = () => { IO[side] = o.key; showIo(); send({ type: 'order', in: IO.inOrder, out: IO.outOrder }); if (!H.plugin) applyFakeLayout(IO.chosen === 'auto' ? IO.key : IO.chosen, IO.channels); closeMenus(); };
        c.append(it);
      }
    }
  }
  if (/^ambi/.test(IO.key)) {
    m.append(el('div', 'mh', T('EARLY REFLECTIONS', 'PRIME RIFLESSIONI')));
    const row = el('div', 'msave');
    ['DIFFUSE', 'DIRECTIONAL'].forEach((n, i) => {
      const b = el('button', 'tiny' + (Math.round(V.erDir) === i ? ' on' : ''), n);
      b.onclick = () => { send({ type: 'begin', id: 'erDir' }); setParam('erDir', i, true); send({ type: 'end', id: 'erDir' }); closeMenus(); };
      row.append(b);
    });
    m.append(row, el('div', 'mempty', T('DIRECTIONAL: every early reflection comes from its own direction, and the rooms of the NAVATA library play in 3rd order Ambisonics. DIFFUSE: as in version 1.0.',
      'DIRECTIONAL: ogni prima riflessione arriva da una sua direzione, e le stanze della libreria NAVATA suonano in Ambisonics di 3º ordine. DIFFUSE: come nella 1.0.')));
  }
  m.append(el('div', 'mempty', T('Ambisonics: only W feeds the reverb, the diffuse tail comes out on every order (AmbiX, N3D or FuMa on the bus). WFS and octophony: each channel gets its own decorrelated tail.',
    'Ambisonics: solo W entra nel riverbero, la coda diffusa esce su tutti gli ordini (sul bus AmbiX, N3D o FuMa). WFS e ottofonia: ogni canale ha la sua coda decorrelata.')));
  if (!H.plugin) {  // prova nel browser: qualsiasi numero di canali
    m.append(el('div', 'mh', T('BROWSER PREVIEW · CHANNELS', 'PROVA NEL BROWSER · CANALI')));
    const row = el('div', 'msave');
    for (const [k, nch] of FAKE_FORMATS) {
      const b = el('button', 'tiny' + (IO.key === k ? ' on' : ''), `${nch} ${k.toUpperCase()}`);
      b.onclick = () => { IO.inOrder = IO.outOrder = ''; applyFakeLayout(k, nch); closeMenus(); };
      row.append(b);
    }
    row.style.flexWrap = 'wrap'; m.append(row);
  }
  const r = e.currentTarget.getBoundingClientRect();
  placeAt(m, r.left, r.top - 8);
  m.style.top = Math.max(6, r.top - m.offsetHeight - 6) + 'px';
}
document.getElementById('ioBtn').onclick = ioMenu;

// ---------------------------------------------------------------- scala: il rack sta sempre intero nella finestra
function fit() {
  const st = document.getElementById('stage');
  const s = Math.min(st.clientWidth / 1240, st.clientHeight / (UI.scope ? 884 : 640));
  document.getElementById('rack').style.transform = `translate(-50%, -50%) scale(${s})`;
}
window.addEventListener('resize', fit);
if (window.ResizeObserver) new ResizeObserver(fit).observe(document.getElementById('stage'));

// ---------------------------------------------------------------- unita' NAVATA SCOPE (si chiude per un pannello piu' piccolo)
let SCOPE = null;
function applyScopeUi() {
  if (!SCOPE) return;
  document.getElementById('rack').classList.toggle('noscope', !UI.scope);
  document.getElementById('scopeBtn').classList.toggle('on', !!UI.scope);
  SCOPE.setView(UI.scopeView || 'field'); SCOPE.setSrc(UI.scopeSrc || 'out');
  send({ type: 'scope', on: !!UI.scope });
  fit();
}
function buildScope() {
  SCOPE = scBuild();
  document.getElementById('scopeBtn').onclick = () => { UI.scope = !UI.scope; applyScopeUi(); saveUi(); };
  const sh = (sel, id) => { const e = document.getElementById(sel); e.addEventListener('mouseenter', () => showHelp(id)); e.addEventListener('mouseleave', () => showHelp(null)); };
  sh('scopeSel', 'scopeView'); sh('scopeSrc', 'scopeSrc'); sh('scope', 'scopeScreen'); sh('scopeInfo', 'scopeInfo');
  applyScopeUi();
}

function applyLang() {
  document.querySelectorAll('.mbtn').forEach((b, i) => b.title = T('Memory ', 'Memoria ') + 'ABCD'[i] + T(': saved automatically when you switch', ': si salva da sola quando passi a un\'altra'));
  document.getElementById('presetName').title = T('Presets: click for the menu, save your own', 'Preset: clic per il menu, salva i tuoi');
  document.querySelectorAll('#types .ty small').forEach((s, i) => s.textContent = TYPES[i][IT ? 2 : 1]);
  if (widgets.machine) widgets.machine();
  const eng = document.getElementById('engSel').children;
  eng[0].textContent = T('ALGORITHMS', 'ALGORITMI'); eng[1].textContent = T('ROOMS · IR', 'STANZE · IR'); eng[2].textContent = T('HYBRID', 'HYBRID');
  const rs = document.getElementById('rsearch'); if (rs) rs.placeholder = T('Search', 'Cerca');
  document.body.dataset.drop = T('DROP THE AUDIO: IT BECOMES THE IMPULSE', 'LASCIA L\'AUDIO: DIVENTA L\'IMPULSO');
  const mt = document.getElementById('mkTitle'); if (mt) mt.textContent = T('MAKE YOUR OWN IMPULSES', 'FAI I TUOI IMPULSI');
  const mx = document.getElementById('mkText'); if (mx) mx.textContent = T('Measure a real space with a speaker and one or two microphones, or turn any sound into a space.',
    'Misura uno spazio vero con una cassa e uno o due microfoni, oppure trasforma qualsiasi suono in uno spazio.');
  document.querySelectorAll('.mkir .mk').forEach(b => { b.textContent = { measure: T('MEASURE A SPACE', 'MISURA UNO SPAZIO'), load: T('LOAD AUDIO', 'APRI AUDIO'), folder: T('IR FOLDER', 'CARTELLA IR') }[b.dataset.mk]; });
  document.getElementById('roomsTitle').textContent = T('ROOMS', 'STANZE');
  document.getElementById('loadFile').textContent = T('LOAD FILE', 'APRI FILE');
  document.getElementById('refresh').title = T('Scan the folders again', 'Rileggi le cartelle');
  const lb = document.getElementById('langBtn');
  lb.innerHTML = `<b class="${IT ? '' : 'on'}">EN</b> <b class="${IT ? 'on' : ''}">IT</b>`;
  lb.title = T('Language of help and menus', 'Lingua di aiuto e menu');
  document.getElementById('scopeBtn').title = T('Show or hide the NAVATA SCOPE unit: sound field, waveform, spectrogram, sonogram of every channel',
    'Mostra o nasconde l\'unità NAVATA SCOPE: campo sonoro, forma d\'onda, spettrogramma, sonogramma di ogni canale');
  document.documentElement.lang = IT ? 'it' : 'en';
  closeMenus(); showHelp(null); showIo(); drawRooms(); showReadout();
}
async function loadLang() { const l = await store('lang'); IT = l === 'it'; applyLang(); }
document.getElementById('langBtn').onclick = () => { IT = !IT; storeSet('lang', IT ? 'it' : 'en'); applyLang(); };

build();
buildPages();
buildScope();
fxUi();
applyLang();
modeUi();
loadLang();
fit();
loadUserPresets();
if (!H.plugin) { fakeCurve(); applyFakeLayout('stereo', 2); }
else send({ type: 'curve' });
requestAnimationFrame(frame);
