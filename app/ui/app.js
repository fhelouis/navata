// FCP NAVATA · app di misura: passi guidati (luogo, collegamenti, livelli, prova, misura), importazione e guida.
// Parla con il servizio audio navatad tramite window.navata (preload.js).
'use strict';
const N = window.navata;
const $ = (s, r = document) => r.querySelector(s);
const esc = s => String(s == null ? '' : s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const fmt = (v, d = 1) => (v == null || !isFinite(v) ? '—' : Number(v).toFixed(d).replace('.', LANG.cur === 'it' ? ',' : '.'));

const S = {
  step: 'place', root: '', place: '', position: '', notes: '', speakerDesc: '', micDesc: '', distance: '', temp: '',
  inDev: '', outDev: '', fs: 48000,
  mics: [{ ch: 0, name: 'L' }, { ch: 1, name: 'R' }], speakers: [{ ch: 0, name: 'C1' }],
  sweep: { T: 15, gap: 8, reps: 3, level: -12, f1: 20, f2: 22000, preroll: 2 }, pinkLevel: -30,
  importMode: 'external', importFile: '',
  // non salvati
  svc: null, devices: null, monitor: false, pink: false, busy: null, progress: null, peaks: [], result: null,
  resultKind: null, resultLabels: null, lastDir: '', pair: 0, info: null, testResult: null, others: []
};
const SAVED = ['guideDone', 'root', 'place', 'position', 'notes', 'speakerDesc', 'micDesc', 'distance', 'temp', 'inDev', 'outDev', 'fs', 'mics', 'speakers', 'sweep', 'pinkLevel', 'importMode'];

const STEPS = [
  { id: 'place', n: 1, it: 'Luogo', en: 'Place' },
  { id: 'connect', n: 2, it: 'Collegamenti', en: 'Connections' },
  { id: 'level', n: 3, it: 'Livelli', en: 'Levels' },
  { id: 'test', n: 4, it: 'Prova', en: 'Test' },
  { id: 'measure', n: 5, it: 'Misura', en: 'Measure' },
  { id: 'import', it: 'Importa', en: 'Import' },
  { id: 'guide', it: 'Guida', en: 'Guide' }
];

// ---------- utilità
let saveTimer = 0;
function persist() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => { const o = { lang: LANG.cur }; for (const k of SAVED) o[k] = S[k]; N.saveSettings(o); }, 300);
}
function toast(msg, bad) {
  const t = $('#toast'); t.textContent = msg; t.className = 'show' + (bad ? ' bad' : '');
  clearTimeout(toast.t); toast.t = setTimeout(() => { t.className = ''; }, 5000);
}
function totalSeconds(sw, sources) { return sw.preroll + sources * sw.reps * (sw.T + sw.gap); }
function mmss(s) { s = Math.max(0, Math.round(s)); return Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0'); }
function devCh(kind, name) {
  const list = S.devices ? (kind === 'in' ? S.devices.inputs : S.devices.outputs) : [];
  const d = list.find(x => x.name === name) || list.find(x => x.default);
  return d ? d.channels : 8;
}
function chOptions(n, sel) { let s = ''; for (let i = 0; i < n; i++) s += `<option value="${i}"${i === sel ? ' selected' : ''}>${i + 1}</option>`; return s; }
function infoObj() {
  return { place: S.place, position: S.position, notes: S.notes, speaker: S.speakerDesc, microphones: S.micDesc, distance: S.distance,
    temperature: S.temp, mics: S.mics.map(m => m.name), speakers: S.speakers.map(s => s.name), date: new Date().toISOString(),
    app: S.info ? S.info.version : '' };
}
const VERDICT = () => [L('Ottima', 'Excellent'), L('Buona', 'Good'), L('Utilizzabile', 'Usable'), L('Da rifare', 'Redo')];

// ---------- controlli della misura in parole
function checkText(c, labels) {
  const mic = c.mic >= 0 && labels ? (labels.mics[c.mic] || 'mic ' + (c.mic + 1)) : '';
  const spk = c.source >= 0 && labels && labels.speakers.length > 1 ? (labels.speakers[c.source] || '') + ' → ' : '';
  const who = mic ? `<b>${esc(spk + mic)}</b>: ` : '';
  const v = fmt(c.value);
  switch (c.code) {
    case 'clip': return who + L(`è andato in clip (${c.value} campioni). Abbassa il gain del microfono o il volume della cassa e rifai.`, `clipped (${c.value} samples). Lower the mic gain or the speaker volume and redo.`);
    case 'hot-level': return who + L(`picco a ${v} dBFS, quasi al limite: abbassa un po' il gain.`, `peak at ${v} dBFS, close to the limit: lower the gain a little.`);
    case 'no-signal': return who + L(`non riceve lo sweep (${v} dBFS). Controlla cavo, phantom +48V e canale d'ingresso.`, `does not receive the sweep (${v} dBFS). Check cable, +48V phantom and input channel.`);
    case 'low-level': return who + L(`livello basso (${v} dBFS): alza il gain del microfono o il volume della cassa.`, `low level (${v} dBFS): raise the mic gain or the speaker volume.`);
    case 'noise': return who + L(`rumore di fondo alto (${v} dBFS). Spegni riscaldamento e ventole, aspetta il silenzio.`, `high background noise (${v} dBFS). Turn off heating and fans, wait for silence.`);
    case 'inr-low': return who + (c.sev >= 2
      ? L(`rapporto impulso/rumore (INR) ${v} dB: troppo basso per una coda pulita. Alza il volume, allunga lo sweep o aggiungi ripetizioni.`, `impulse-to-noise ratio (INR) ${v} dB: too low for a clean decay. Raise the volume, use a longer sweep or more repetitions.`)
      : L(`INR ${v} dB: va bene per il riverbero, i parametri T30 sono meno precisi.`, `INR ${v} dB: fine for the reverb, T30 values are less precise.`));
    case 'inr-ok': return who + L(`INR ${v} dB.`, `INR ${v} dB.`);
    case 'rep-rejected': return who + L(`ripetizione ${c.rep + 1} scartata (un rumore durante la misura: passi, porta, voce?). Le altre bastano.`, `repetition ${c.rep + 1} dropped (a noise during the measurement: steps, door, voice?). The others are enough.`);
    case 'reps-differ': return who + L('le due ripetizioni non coincidono: usane almeno 3, così NAVATA scarta quella disturbata.', 'the two repetitions differ: use at least 3 so NAVATA can drop the disturbed one.');
    case 'distortion': return who + L(`la cassa distorce (armoniche a ${v} dB): abbassa il volume di 3–6 dB. La distorsione viene comunque tolta dall'IR.`, `the speaker distorts (harmonics at ${v} dB): lower the volume by 3–6 dB. The distortion is removed from the IR anyway.`);
    case 'drift': return L(`differenza di velocità fra lettore e registratore: ${v} ppm, corretta.`, `speed difference between player and recorder: ${v} ppm, corrected.`);
    case 'drift-unknown': return L('con un solo sweep la differenza di velocità fra apparecchi diversi non si può correggere.', 'with a single sweep the speed difference between devices cannot be corrected.');
    case 'preroll-short': return L('la registrazione comincia tardi: il rumore di fondo non è misurato.', 'the recording starts late: background noise is not measured.');
    case 'sweeps-missing': return L(`trovati solo ${c.value} sweep: controlla che la registrazione sia completa e che i parametri siano quelli del file di sweep.`, `only ${c.value} sweeps found: check that the recording is complete and the settings match the sweep file.`);
    case 'reps-jnd': {
      const what = (JNDP().find(q => q[0] === c.param) || [c.param, c.param])[1];
      return who + (c.sev > 0
        ? L(`le ripetizioni differiscono di ${v} JND (${what}): durante la misura qualcosa è cambiato (aria, temperatura, un rumore). I confronti fra posizioni sono meno sicuri: rifai la misura.`, `the repetitions differ by ${v} JND (${what}): something changed during the measurement (air, temperature, a noise). Comparisons between positions are less reliable: measure again.`)
        : L(`le ripetizioni coincidono (differenza ${v} JND): la misura si ripete meglio di quanto l'orecchio distingua.`, `the repetitions match (difference ${v} JND): the measurement repeats better than the ear can tell apart.`));
    }
    case 'impulses': return L(`trovati ${c.value} colpi: tenuto quello con il rapporto segnale/rumore migliore.`, `${c.value} hits found: kept the one with the best signal-to-noise ratio.`);
    default: return esc(c.code) + ' ' + v;
  }
}

// ---------- disegno
function render() {
  document.documentElement.lang = LANG.cur;
  for (const b of document.querySelectorAll('#lang button')) b.classList.toggle('sel', b.dataset.v === LANG.cur);
  const svc = $('#svc');
  svc.textContent = S.svc && S.svc.simulate ? L('SIMULAZIONE', 'SIMULATION') : '';
  svc.className = 'svc' + (S.svc && S.svc.simulate ? ' sim' : '');
  $('#steps').innerHTML = STEPS.map(s => `<button class="st${s.id === S.step ? ' sel' : ''}${s.n ? '' : ' extra'}" data-step="${s.id}">${s.n ? `<i>${s.n}</i>` : ''}<span>${esc(s[LANG.cur])}</span></button>`).join('');
  const g = GUIDE[S.step];
  $('#guide').innerHTML = S.step === 'guide' ? '' : (g ? `<h3><button class="gt" id="gtoggle">${L('Guida', 'Guide')} <span>${S.guideOpen ? '▾' : '▸'}</span></button></h3><div class="gbody">${g[LANG.cur]}</div>` : '');
  $('#guide').classList.toggle('open', !!S.guideOpen);
  const gt = $('#gtoggle'); if (gt) gt.onclick = () => { S.guideOpen = !S.guideOpen; render(); };
  $('#guide').hidden = S.step === 'guide';
  const v = $('#view');
  v.innerHTML = VIEWS[S.step]();
  bind[S.step] && bind[S.step](v);
  drawCharts();
  updateMeters();
}

const field = (id, label, value, attrs = '') => `<label class="fld"><span>${label}</span><input id="${id}" value="${esc(value)}" ${attrs}></label>`;
const num = (id, label, value, min, max, step, unit) =>
  `<label class="fld num"><span>${label}</span><div><input id="${id}" type="number" value="${value}" min="${min}" max="${max}" step="${step}"><em>${unit || ''}</em></div></label>`;

const VIEWS = {
  place: () => `<h2>${L('Dove misuri', 'Where you measure')}</h2>
    <div class="grid2">
      ${field('place', L('Luogo', 'Place'), S.place, `placeholder="${L('Abbazia di San Marco in Lamis', 'Abbey of San Marco in Lamis')}"`)}
      ${field('position', L('Posizione', 'Position'), S.position, `placeholder="${L('Navata · cassa all\'altare · microfoni a metà', 'Nave · speaker at the altar · mics half way')}"`)}
      ${field('speakerDesc', L('Cassa (modello e dove sta)', 'Speaker (model and where)'), S.speakerDesc)}
      ${field('micDesc', L('Microfoni (modello, tecnica, altezza)', 'Microphones (model, technique, height)'), S.micDesc)}
      ${field('distance', L('Distanza cassa–microfoni (m)', 'Speaker–microphone distance (m)'), S.distance)}
      ${field('temp', L('Temperatura e umidità', 'Temperature and humidity'), S.temp)}
    </div>
    <label class="fld"><span>${L('Note', 'Notes')}</span><textarea id="notes" rows="3">${esc(S.notes)}</textarea></label>
    <div class="row"><span class="dim">${L('Le misure vanno in', 'Measurements are saved in')}</span> <code>${esc(S.root)}</code>
      <button class="small ghost" id="chroot">${L('Cambia', 'Change')}</button></div>
    <div class="row end"><button class="primary" data-go="connect">${L('Avanti: collegamenti', 'Next: connections')} →</button></div>`,

  connect: () => {
    const ins = S.devices ? S.devices.inputs : [], outs = S.devices ? S.devices.outputs : [];
    const nIn = devCh('in', S.inDev), nOut = devCh('out', S.outDev);
    const same = S.inDev && S.inDev === S.outDev;
    const opt = (list, sel) => list.map(d => `<option${d.name === sel ? ' selected' : ''}>${esc(d.name)}</option>`).join('');
    return `<h2>${L('Scheda audio, microfoni e casse', 'Audio interface, microphones and speakers')}</h2>
    <div class="grid3">
      <label class="fld"><span>${L('Ingresso (microfoni)', 'Input (microphones)')}</span><select id="inDev">${opt(ins, S.inDev)}</select></label>
      <label class="fld"><span>${L('Uscita (casse)', 'Output (speakers)')}</span><select id="outDev">${opt(outs, S.outDev)}</select></label>
      <label class="fld"><span>${L('Frequenza', 'Sample rate')}</span><select id="fs">${[44100, 48000, 88200, 96000].map(r => `<option value="${r}"${r === S.fs ? ' selected' : ''}>${r / 1000} kHz</option>`).join('')}</select></label>
    </div>
    ${S.devices && !same ? `<p class="note warn">${L('Ingresso e uscita sono apparecchi diversi: NAVATA corregge la differenza di velocità fra i due orologi, ma con la stessa scheda la misura è migliore.', 'Input and output are different devices: NAVATA corrects the clock difference, but one interface gives a better measurement.')}</p>` : ''}
    <div class="row"><button class="small ghost" id="refresh">${L('Aggiorna l\'elenco', 'Refresh list')}</button></div>
    <h3>${L('Formato', 'Format')}</h3>
    <div class="seg presets">
      <button data-preset="mono">Mono<small>1 × 1</small></button>
      <button data-preset="stereo">${L('Stereo', 'Stereo')}<small>1 × 2</small></button>
      <button data-preset="truestereo">True stereo<small>2 × 2</small></button>
      <button data-preset="quad">${L('Quadrifonia', 'Quad')}<small>1 × 4</small></button>
      <button data-preset="ambi">Ambisonics A<small>1 × 4</small></button>
      <button data-preset="octo">${L('Ottofonia', 'Octophony')}<small>1 × 8</small></button>
    </div>
    <div class="cols">
      <div><h3>${L('Microfoni', 'Microphones')} <span class="opt">${S.mics.length}</span></h3>
        ${S.mics.map((m, i) => `<div class="chrow"><input class="nm" data-mic="${i}" value="${esc(m.name)}"><span>→ ${L('ingresso', 'input')}</span>
          <select data-micch="${i}">${chOptions(Math.max(nIn, m.ch + 1), m.ch)}</select>
          <button class="small ghost x" data-delmic="${i}"${S.mics.length < 2 ? ' disabled' : ''}>×</button></div>`).join('')}
        <button class="small" id="addmic">+ ${L('microfono', 'microphone')}</button></div>
      <div><h3>${L('Casse (suonano a turno)', 'Speakers (played in turn)')} <span class="opt">${S.speakers.length}</span></h3>
        ${S.speakers.map((s, i) => `<div class="chrow"><input class="nm" data-spk="${i}" value="${esc(s.name)}"><span>→ ${L('uscita', 'output')}</span>
          <select data-spkch="${i}">${chOptions(Math.max(nOut, s.ch + 1), s.ch)}</select>
          <button class="small ghost x" data-delspk="${i}"${S.speakers.length < 2 ? ' disabled' : ''}>×</button></div>`).join('')}
        <button class="small" id="addspk">+ ${L('cassa', 'speaker')}</button></div>
    </div>
    <p class="dim">${L(`Risultato: ${S.speakers.length * S.mics.length} risposte (ogni cassa verso ogni microfono).`, `Result: ${S.speakers.length * S.mics.length} responses (each speaker to each microphone).`)}</p>
    <div class="row end"><button class="primary" data-go="level">${L('Avanti: livelli', 'Next: levels')} →</button></div>`;
  },

  level: () => `<h2>${L('Livelli', 'Levels')}</h2>
    <div class="row">
      <button class="${S.pink ? 'warnbtn' : 'primary'}" id="pink">${S.pink ? L('Ferma il pink noise', 'Stop pink noise') : L('Suona pink noise', 'Play pink noise')}</button>
      <button class="ghost" id="listen"${S.monitor ? ' disabled' : ''}>${L('Ascolta solo i microfoni', 'Monitor microphones only')}</button>
      <button class="ghost" id="stopmon"${S.monitor ? '' : ' disabled'}>${L('Ferma', 'Stop')}</button>
    </div>
    <label class="fld slider"><span>${L('Volume del pink noise', 'Pink noise level')} <output>${fmt(S.pinkLevel, 0)} dBFS</output></span>
      <input type="range" id="pinkLevel" min="-50" max="-10" step="1" value="${S.pinkLevel}"></label>
    ${S.svc && S.svc.simulate ? `<p class="note">${L('Simulazione: nessuna scheda audio, i meter restano fermi.', 'Simulation: no audio interface, meters stay still.')}</p>` : ''}
    <div class="meters big">${S.mics.map((m, i) => meterHtml(m, i)).join('')}</div>
    <p class="dim">${L('Zona verde: da −24 a −12 dBFS con il pink noise. Senza rumore guardi il rumore di fondo: più basso è, meglio è.', 'Green zone: −24 to −12 dBFS with pink noise. Without noise you see the background noise: the lower, the better.')}</p>
    <div class="row end"><button class="primary" data-go="test">${L('Avanti: prova', 'Next: test')} →</button></div>`,

  test: () => `<h2>${L('Misura di prova', 'Test measurement')}</h2>
    <p>${L('Sweep di 5 s, una ripetizione, al livello scelto', 'A 5 s sweep, one repetition, at level')} (${fmt(S.sweep.level, 0)} dBFS). ${L('Dura circa', 'Takes about')} ${mmss(totalSeconds({ ...S.sweep, T: 5, gap: 6, reps: 1 }, S.speakers.length))}.</p>
    ${runBar('test')}
    ${S.resultKind === 'test' && S.result ? resultHtml(S.result) : ''}
    ${S.resultKind === 'test' && S.result ? `<div class="row end"><button class="primary" data-go="measure">${L('Avanti: misura con i valori proposti', 'Next: measure with the suggested values')} →</button></div>` : ''}`,

  measure: () => {
    const sw = S.sweep;
    return `<h2>${L('Misura', 'Measurement')}</h2>
    <div class="row"><b>${esc(S.place || L('Luogo senza nome', 'Unnamed place'))}</b><span class="dim">·</span><span>${esc(S.position || L('Posizione 1', 'Position 1'))}</span>
      <button class="small ghost" data-go="place">${L('Cambia', 'Change')}</button></div>
    <div class="grid6">
      ${num('T', L('Sweep', 'Sweep'), sw.T, 2, 120, 1, 's')}
      ${num('gap', L('Silenzio dopo', 'Silence after'), sw.gap, 1, 60, 1, 's')}
      ${num('reps', L('Ripetizioni', 'Repetitions'), sw.reps, 1, 16, 1, '')}
      ${num('level', L('Livello', 'Level'), sw.level, -40, -3, 1, 'dBFS')}
      ${num('f1', L('Da', 'From'), sw.f1, 10, 200, 1, 'Hz')}
      ${num('f2', L('A', 'To'), sw.f2, 2000, 48000, 100, 'Hz')}
    </div>
    <p class="dim">${L('Durata totale', 'Total time')} <b>${mmss(totalSeconds(sw, S.speakers.length))}</b> · ${S.speakers.length} ${L('cassa/e', 'speaker(s)')} × ${S.mics.length} ${L('microfoni', 'microphones')}${S.testResult ? ` · ${L('valori dalla prova: riverbero più lungo', 'values from the test: longest reverb')} ${fmt(S.testResult.rtMax, 2)} s` : ''}</p>
    ${runBar('measure')}
    ${S.resultKind === 'measure' && S.result ? resultHtml(S.result) : ''}`;
  },

  import: () => `<h2>${L('Importa', 'Import')}</h2>
    <div class="card"><h3>${L('1 · Sweep da suonare con un altro lettore', '1 · Sweep to play from another device')}</h3>
      <p class="dim">${L('Usa i parametri della pagina Misura', 'Uses the settings of the Measure page')}: ${L('sweep', 'sweep')} ${S.sweep.T} s, ${L('silenzio', 'silence')} ${S.sweep.gap} s, ${S.sweep.reps} ${L('ripetizioni', 'repetitions')}, ${S.speakers.length} ${L('tracce (una per cassa)', 'tracks (one per speaker)')}, ${S.fs / 1000} kHz · ${mmss(totalSeconds(S.sweep, S.speakers.length))}</p>
      <button id="exportSweep">${L('Esporta lo sweep (WAV)', 'Export the sweep (WAV)')}</button></div>
    <div class="card"><h3>${L('2 · Analizza una registrazione', '2 · Analyse a recording')}</h3>
      <div class="seg" id="imode">
        <button data-v="external">${L('Sweep registrato a parte', 'Sweep recorded separately')}</button>
        <button data-v="impulses">${L('Palloncino o ciak', 'Balloon or clapper')}</button>
        <button data-v="ir">${L('IR già pronta', 'Ready-made IR')}</button></div>
      <div class="row"><button id="pickFile">${L('Scegli il file WAV', 'Choose the WAV file')}</button><code class="file">${esc(S.importFile || '—')}</code></div>
      <div class="row">${runBar('analyze', true)}</div></div>
    ${S.resultKind === 'analyze' && S.result ? resultHtml(S.result) : ''}`,

  guide: () => `<div class="fullguide">${FULL_GUIDE[LANG.cur]}</div>`
};

function meterHtml(m, i) {
  return `<div class="meter" data-meter="${i}"><span class="ml">${esc(m.name)} <small>${L('in', 'in')} ${m.ch + 1}</small></span>
    <div class="bar"><div class="zone"></div><div class="fill"></div></div><output>—</output></div>`;
}

function runBar(kind, small) {
  const busy = S.busy === kind, other = S.busy && !busy;
  const label = kind === 'test' ? L('Avvia la prova', 'Start the test') : kind === 'measure' ? L('Avvia la misura', 'Start the measurement') : L('Analizza', 'Analyse');
  const p = busy ? S.progress : null;
  let phase = '', frac = 0;
  if (p) {
    if (p.phase === 'analysis') { phase = L('Analisi…', 'Analysing…'); frac = 1; }
    else {
      frac = p.total ? p.t / p.total : 0;
      const spk = S.resultLabels && S.resultLabels.speakers.length > 1 ? ` · ${esc(S.resultLabels.speakers[p.source] || '')}` : '';
      phase = p.phase === 'preroll' ? L('Rumore di fondo: silenzio…', 'Background noise: silence…')
        : p.phase === 'sweep' ? `${L('Sweep', 'Sweep')} ${p.rep + 1}/${S.sweep.reps}${spk}`
        : p.phase === 'tail' ? `${L('Coda', 'Decay')} ${p.rep + 1}/${S.sweep.reps}${spk} · ${L('silenzio!', 'silence!')}` : '';
      phase += ` · ${mmss(p.t)} / ${mmss(p.total)}`;
    }
  }
  return `<div class="run${small ? ' small' : ''}">
    ${busy ? `<button class="warnbtn" id="stopRun">${L('Ferma', 'Stop')}</button>` : `<button class="primary" id="go-${kind}"${other || (kind === 'analyze' && !S.importFile) ? ' disabled' : ''}>${label}</button>`}
    <div class="prog"${busy ? '' : ' hidden'}><div class="pbar"><div style="width:${(frac * 100).toFixed(1)}%"></div></div><span>${phase}</span></div>
    ${busy && kind !== 'analyze' ? `<div class="meters">${S.mics.map((m, i) => meterHtml(m, i)).join('')}</div>` : ''}
  </div>`;
}

// ---------- JND: la più piccola differenza che si sente (valori e fonti nel motore, engine/src/Jnd.cpp e docs/JND.md)
// chiave, nome, unità, decimali
const JNDP = () => [['edt', 'EDT', 's', 2], ['t', 'T', 's', 2], ['tLow', L('T bassi', 'T low'), 's', 2], ['tHigh', L('T alti', 'T high'), 's', 2], ['t8k', 'T 8k', 's', 2],
  ['c80', 'C80', 'dB', 1], ['c50', 'C50', 'dB', 1], ['d50', 'D50', '%', 0], ['ts', 'Ts', 'ms', 0], ['drr', 'DRR', 'dB', 1]];
// differenza in JND: la JND di ogni valore la scrive il motore nel report; qui si usa la media delle due
function jndN(a, ja, b, jb) {
  if (a == null || b == null || ja == null || jb == null) return null;
  const j = (ja + jb) / 2;
  return j > 0 ? Math.abs(a - b) / j : null;
}
const jndCls = n => (n == null ? '' : n < 1 ? 'j0' : n < 2 ? 'j1' : 'j2');
function jndHtml(p, pairName) {
  if (!p.single) return '';
  const P = JNDP();
  const head = `<tr><th>${L('Posizione', 'Position')}</th>${P.map(q => `<th>${q[1]}</th>`).join('')}<th>${L('più grande', 'largest')}</th></tr>`;
  const cur = `<tr class="cur"><th title="${esc(S.position)}">${esc(S.position || L('Questa', 'This one'))}</th>${P.map(q => `<td>${p.single[q[0]] == null ? '—' : fmt(p.single[q[0]], q[3]) + '<small> ' + q[2] + '</small>'}</td>`).join('')}<td></td></tr>`;
  const jrow = `<tr class="jr"><th>1 JND</th>${P.map(q => `<td>${p.single[q[0]] == null || !p.jnd ? '—' : '± ' + fmt(p.jnd[q[0]], q[3] + 1)}</td>`).join('')}<td></td></tr>`;
  const rows = [];
  for (const o of S.others || []) {
    const op = o.pairs.find(x => x.source === p.source && x.mic === p.mic);
    if (!op || !op.single || !op.jnd) continue;
    let big = 0, bigName = '';
    const cells = P.map(q => {
      const n = jndN(p.single[q[0]], p.jnd[q[0]], op.single[q[0]], op.jnd[q[0]]);
      if (n != null && n > big) { big = n; bigName = q[1]; }
      return `<td class="${jndCls(n)}" title="${esc(o.position)}: ${op.single[q[0]] == null ? '—' : fmt(op.single[q[0]], q[3]) + ' ' + q[2]}">${n == null ? '—' : fmt(n, 1)}</td>`;
    }).join('');
    rows.push(`<tr><th title="${esc(o.position)}">${esc(o.position)}</th>${cells}<td class="${jndCls(big)}"><b>${fmt(big, 1)}</b> ${esc(bigName)}</td></tr>`);
  }
  return `<div class="jndbox">
    <h4>${L('Confronto fra le posizioni, in JND', 'Comparison between positions, in JND')} · ${esc(pairName)}</h4>
    <p class="dim">${L('1 JND è la più piccola differenza che si sente in un confronto diretto (ISO 3382-1 e ricerche successive). Sotto 1 le due posizioni suonano uguali per quel parametro. Valori: media 500 Hz–1 kHz; T bassi 125–250 Hz, T alti 2–4 kHz, T 8k a 8 kHz; DRR = suono diretto contro riverbero.',
      '1 JND is the smallest difference you can hear in a direct comparison (ISO 3382-1 and later research). Below 1 the two positions sound the same for that parameter. Values: 500 Hz–1 kHz average; T low 125–250 Hz, T high 2–4 kHz, T 8k at 8 kHz; DRR = direct sound versus reverberation.')}</p>
    <div class="tscroll"><table class="params jnd"><thead>${head}</thead><tbody>${cur}${jrow}${rows.join('')}</tbody></table></div>
    ${rows.length ? `<div class="legend jl"><i class="j0"></i>${L('uguali (sotto 1 JND)', 'same (below 1 JND)')} <i class="j1"></i>${L('al limite: si sente in un confronto diretto', 'borderline: audible in a direct comparison')} <i class="j2"></i>${L('diverse: si sente', 'different: audible')}</div>`
      : `<p class="dim">${L('Misura un\'altra posizione dello stesso luogo: qui vedrai quanto suonano diverse.', 'Measure another position in the same place: here you will see how different they sound.')}</p>`}
  </div>`;
}

function resultHtml(r) {
  const labels = S.resultLabels || { mics: S.mics.map(m => m.name), speakers: S.speakers.map(s => s.name) };
  const checks = (r.checks || []).filter(c => c.sev > 0 || ['drift', 'impulses', 'drift-unknown'].includes(c.code));
  const sevs = { 0: 'info', 1: 'warn', 2: 'bad' };
  const pi = Math.min(S.pair, (r.pairs || []).length - 1);
  const p = r.pairs[pi];
  const pairName = q => (r.sources > 1 ? (labels.speakers[q.source] || 'C' + (q.source + 1)) + ' → ' : '') + (labels.mics[q.mic] || 'mic ' + (q.mic + 1));
  const bandRows = [];
  for (let b = 1; b <= 8; b++) {
    const q = p.bandParams[b];
    bandRows.push(`<tr><th>${r.bands[b]}</th><td>${q.edt ? fmt(q.edt, 2) : '—'}</td><td>${q.t20 ? fmt(q.t20, 2) : '—'}</td><td>${q.t30 ? fmt(q.t30, 2) : '—'}</td><td>${fmt(q.c80)}</td><td>${fmt(q.d50, 0)}</td><td>${q.inr ? fmt(q.inr, 0) : '—'}</td></tr>`);
  }
  const test = S.resultKind === 'test';
  return `<div class="result">
    <div class="verdict v${r.verdict}"><b>${VERDICT()[r.verdict]}</b>
      <span>${L('Riverbero più lungo', 'Longest reverb')} ${fmt(r.rtMax, 2)} s</span>
      ${test ? `<span>${L('Valori proposti', 'Suggested values')}: ${L('sweep', 'sweep')} ${r.suggestT} s · ${L('silenzio', 'silence')} ${r.suggestGap} s · ${r.suggestReps} ${L('ripetizioni', 'repetitions')} <em>${L('(già inseriti nella pagina Misura)', '(already set on the Measure page)')}</em></span>` : ''}</div>
    ${checks.length ? `<ul class="checks">${checks.map(c => `<li class="${sevs[c.sev]}">${checkText(c, labels)}</li>`).join('')}</ul>` : `<p class="ok">${L('Nessun problema trovato.', 'No problems found.')}</p>`}
    ${r.pairs.length > 1 ? `<div class="seg pairs">${r.pairs.map((q, i) => `<button data-pair="${i}" class="${i === pi ? 'sel' : ''}">${esc(pairName(q))}</button>`).join('')}</div>` : ''}
    <div class="rcols">
      <div class="chartbox"><canvas id="envChart"></canvas>
        <div class="legend"><i class="raw"></i>${L('grezza', 'raw')} <i class="clean"></i>${L('pulita (coda ricostruita)', 'clean (rebuilt decay)')}</div></div>
      <table class="params"><thead><tr><th>Hz</th><th>EDT</th><th>T20</th><th>T30</th><th>C80</th><th>D50 %</th><th>INR</th></tr></thead><tbody>${bandRows.join('')}</tbody></table>
    </div>
    ${S.lastDir && !test ? jndHtml(p, pairName(p)) : ''}
    <p class="facts">${L('Picco', 'Peak')} ${fmt(p.recPeak)} dBFS · ${L('rumore di fondo', 'background noise')} ${p.noise > -150 ? fmt(p.noise) + ' dBFS' : '—'} · ${L('arrivo', 'arrival')} ${fmt(p.delayMs, 2)} ms · H2 ${p.h2 > -150 ? fmt(p.h2, 0) : '—'} dB · H3 ${p.h3 > -150 ? fmt(p.h3, 0) : '—'} dB · ${L('ripetizioni usate', 'repetitions used')} ${p.repsUsed}${p.repJnd >= 0 ? ` (${L('differenza fra loro', 'difference between them')} ${fmt(p.repJnd, 2)} JND)` : ''} · DRR ${p.drr != null ? fmt(p.drr) + ' dB' : '—'} · IR ${fmt(p.length, 2)} s</p>
    ${S.lastDir && !test && Number.isFinite(r.normGainDb) ? `<p class="facts">${L('Guadagno dato ai file ir.wav e ir-grezza.wav (picco a -6 dBFS)', 'Gain applied to ir.wav and ir-grezza.wav (peak at -6 dBFS)')}: <b>${r.normGainDb >= 0 ? '+' : ''}${fmt(r.normGainDb, 2)} dB</b>${Number.isFinite(r.trimMs) ? ` · ${L('silenzio tolto all\u2019inizio', 'silence removed at the start')}: <b>${fmt(r.trimMs, 2)} ms</b>` : ''}. ${L('Sono scritti anche in report.json: con IR Level su PLACE il plugin li annulla e le posizioni tornano ai livelli veri.', 'They are also in report.json: with IR Level on PLACE the plug-in undoes them and the positions keep their real levels.')}</p>` : ''}
    ${S.lastDir && !test ? `<div class="row"><code class="file">${esc(S.lastDir)}</code><button class="small" id="reveal">${L('Apri la cartella', 'Show folder')}</button>
      <button class="small primary" id="nextPos">${L('Posizione successiva', 'Next position')}</button></div>` : ''}
  </div>`;
}

function drawCharts() {
  try { drawChartsInner(); } catch (e) { window.__chartError = String(e && e.stack || e); }
}
function drawChartsInner() {
  const c = $('#envChart');
  if (!c || !S.result) return;
  const r = S.result, p = r.pairs[Math.min(S.pair, r.pairs.length - 1)];
  const dpr = window.devicePixelRatio || 1, w = c.clientWidth, h = c.clientHeight;
  c.width = w * dpr; c.height = h * dpr;
  const g = c.getContext('2d'); g.scale(dpr, dpr);
  const cs = getComputedStyle(document.body);
  const n = Math.max(p.envRaw.length, p.envClean.length, 2), sec = n * 0.01, top = 0, bot = -120;
  const X = i => 34 + (w - 44) * i / (n - 1), Y = d => 8 + (h - 30) * (top - Math.max(bot, d)) / (top - bot);
  g.fillStyle = cs.getPropertyValue('--display'); g.fillRect(0, 0, w, h);
  g.strokeStyle = 'rgba(255,255,255,.07)'; g.fillStyle = '#7E8791'; g.font = '10px ' + cs.getPropertyValue('--font'); g.lineWidth = 1;
  for (let d = 0; d >= bot; d -= 20) { g.beginPath(); g.moveTo(34, Y(d)); g.lineTo(w - 10, Y(d)); g.stroke(); g.fillText(String(d), 4, Y(d) + 3); }
  const stepS = sec > 8 ? 2 : sec > 3 ? 1 : 0.5;
  for (let s = 0; s <= sec; s += stepS) { const x = X(s / 0.01); g.beginPath(); g.moveTo(x, 8); g.lineTo(x, h - 22); g.stroke(); g.fillText(s + ' s', x - 6, h - 8); }
  const line = (arr, col, lw) => { g.strokeStyle = col; g.lineWidth = lw; g.beginPath(); arr.forEach((d, i) => (i ? g.lineTo(X(i), Y(d)) : g.moveTo(X(i), Y(d)))); g.stroke(); };
  line(p.envRaw, 'rgba(170,176,184,.55)', 1);
  // la pulita finisce dove l'IR è finita (dopo restano zeri)
  let end = p.envClean.length;
  while (end > 1 && p.envClean[end - 1] <= -119) end--;
  line(p.envClean.slice(0, end), '#2FA89B', 1.6);
}

function updateMeters() {
  for (const m of document.querySelectorAll('[data-meter]')) {
    const i = +m.dataset.meter, mic = S.mics[i];
    if (!mic) continue;
    const db = S.peaks[mic.ch];
    const v = db == null ? -120 : db;
    const frac = Math.max(0, Math.min(1, (v + 60) / 60));
    const f = m.querySelector('.fill'); f.style.width = (frac * 100).toFixed(1) + '%';
    f.className = 'fill' + (v > -1 ? ' clip' : v > -12 ? ' hot' : v > -24 ? ' good' : '');
    m.querySelector('output').textContent = db == null ? '—' : fmt(v) + ' dBFS';
  }
}

// ---------- azioni
function sendMonitor() {
  N.send({ cmd: 'monitor', in: S.inDev, out: S.outDev, fs: S.fs, signal: S.pink ? 'pink' : 'off', speakers: S.speakers.map(s => s.ch), level: S.pinkLevel });
}
function stopMonitor() { if (S.monitor || S.pink) { S.monitor = false; S.pink = false; N.send({ cmd: 'stop' }); } }

async function startRun(kind) {
  if (S.busy) return;
  stopMonitor();
  const sweep = kind === 'test' ? { ...S.sweep, T: 5, gap: 6, reps: 1 } : { ...S.sweep };
  S.resultLabels = { mics: S.mics.map(m => m.name), speakers: S.speakers.map(s => s.name) };
  S.busy = kind; S.result = null; S.progress = null; S.resultKind = kind; S.lastDir = ''; S.pair = 0;
  if (kind === 'analyze') {
    const pos = (S.position || L('Posizione 1', 'Position 1')) + ' · ' + L('importata', 'imported');
    const dir = await N.measureDir(S.root, S.place, pos);
    render();
    N.send({ cmd: 'analyze', file: S.importFile, mode: S.importMode, sweep, sources: S.speakers.length, dir });
    return;
  }
  const dir = kind === 'measure' ? await N.measureDir(S.root, S.place, S.position) : '';
  render();
  const ok = await N.send({ cmd: 'measure', in: S.inDev, out: S.outDev, fs: S.fs, mics: S.mics.map(m => m.ch), speakers: S.speakers.map(s => s.ch),
    sweep, dir, info: JSON.stringify(infoObj()) });
  if (!ok) { S.busy = null; render(); toast(L('Il servizio audio non risponde (email mancante?).', 'The audio service is not responding (email missing?).'), true); }
}

function applyPreset(k) {
  const mk = (names, base = 0) => names.map((n, i) => ({ ch: base + i, name: n }));
  if (k === 'mono') { S.mics = mk(['Omni']); S.speakers = mk(['C1']); }
  if (k === 'stereo') { S.mics = mk(['L', 'R']); S.speakers = mk(['C1']); }
  if (k === 'truestereo') { S.mics = mk(['L', 'R']); S.speakers = mk([L('Cassa L', 'Speaker L'), L('Cassa R', 'Speaker R')]); }
  if (k === 'quad') { S.mics = mk(['FL', 'FR', 'RL', 'RR']); S.speakers = mk(['C1']); }
  if (k === 'ambi') { S.mics = mk(['FLU', 'FRD', 'BLD', 'BRU']); S.speakers = mk(['C1']); }
  if (k === 'octo') { S.mics = mk(['1', '2', '3', '4', '5', '6', '7', '8']); S.speakers = mk(['C1']); }
  persist(); render();
}

function nextPosition() {
  const m = /^(.*?)(\d+)\s*$/.exec(S.position || '');
  S.position = m ? m[1] + (parseInt(m[2], 10) + 1) : (S.position ? S.position + ' 2' : L('Posizione 2', 'Position 2'));
  S.result = null; S.resultKind = null; S.lastDir = ''; S.others = [];
  persist(); S.step = 'place'; render();
  toast(L('Nuova posizione: cambia il nome se vuoi, sposta i microfoni e rifai i livelli.', 'New position: rename it if you like, move the microphones and check the levels again.'));
}

const bind = {
  place(v) {
    for (const id of ['place', 'position', 'speakerDesc', 'micDesc', 'distance', 'temp', 'notes'])
      v.querySelector('#' + id).addEventListener('input', e => { S[id] = e.target.value; persist(); });
    v.querySelector('#chroot').onclick = async () => { const d = await N.chooseDir(S.root); if (d) { S.root = d; persist(); render(); } };
  },
  connect(v) {
    v.querySelector('#inDev').onchange = e => { S.inDev = e.target.value; persist(); render(); };
    v.querySelector('#outDev').onchange = e => { S.outDev = e.target.value; persist(); render(); };
    v.querySelector('#fs').onchange = e => { S.fs = +e.target.value; persist(); };
    v.querySelector('#refresh').onclick = () => N.send({ cmd: 'devices' });
    v.querySelectorAll('[data-preset]').forEach(b => { b.onclick = () => applyPreset(b.dataset.preset); });
    v.querySelectorAll('[data-mic]').forEach(i => i.addEventListener('input', e => { S.mics[+i.dataset.mic].name = e.target.value; persist(); }));
    v.querySelectorAll('[data-spk]').forEach(i => i.addEventListener('input', e => { S.speakers[+i.dataset.spk].name = e.target.value; persist(); }));
    v.querySelectorAll('[data-micch]').forEach(s => { s.onchange = e => { S.mics[+s.dataset.micch].ch = +e.target.value; persist(); }; });
    v.querySelectorAll('[data-spkch]').forEach(s => { s.onchange = e => { S.speakers[+s.dataset.spkch].ch = +e.target.value; persist(); }; });
    v.querySelectorAll('[data-delmic]').forEach(b => { b.onclick = () => { S.mics.splice(+b.dataset.delmic, 1); persist(); render(); }; });
    v.querySelectorAll('[data-delspk]').forEach(b => { b.onclick = () => { S.speakers.splice(+b.dataset.delspk, 1); persist(); render(); }; });
    v.querySelector('#addmic').onclick = () => { const ch = Math.max(-1, ...S.mics.map(m => m.ch)) + 1; S.mics.push({ ch, name: 'M' + (S.mics.length + 1) }); persist(); render(); };
    v.querySelector('#addspk').onclick = () => { const ch = Math.max(-1, ...S.speakers.map(s => s.ch)) + 1; S.speakers.push({ ch, name: 'C' + (S.speakers.length + 1) }); persist(); render(); };
  },
  level(v) {
    v.querySelector('#pink').onclick = () => { S.pink = !S.pink; S.monitor = true; sendMonitor(); render(); };
    v.querySelector('#listen').onclick = () => { S.pink = false; S.monitor = true; sendMonitor(); render(); };
    v.querySelector('#stopmon').onclick = () => { stopMonitor(); render(); };
    const sl = v.querySelector('#pinkLevel');
    sl.oninput = e => { S.pinkLevel = +e.target.value; sl.previousElementSibling.querySelector('output').textContent = fmt(S.pinkLevel, 0) + ' dBFS'; persist(); };
    sl.onchange = () => { if (S.pink) sendMonitor(); };
  },
  test(v) { bindRun(v); bindResult(v); },
  measure(v) {
    for (const k of ['T', 'gap', 'reps', 'level', 'f1', 'f2'])
      v.querySelector('#' + k).onchange = e => { const x = parseFloat(e.target.value); if (isFinite(x)) { S.sweep[k] = x; persist(); render(); } };
    bindRun(v); bindResult(v);
  },
  import(v) {
    v.querySelector('#exportSweep').onclick = async () => {
      const p = await N.saveWav(`NAVATA sweep ${S.sweep.T}s x${S.sweep.reps} ${S.fs / 1000}k.wav`);
      if (p) N.send({ cmd: 'sweepfile', path: p, fs: S.fs, sources: S.speakers.length, sweep: S.sweep });
    };
    v.querySelectorAll('#imode button').forEach(b => { b.classList.toggle('sel', b.dataset.v === S.importMode); b.onclick = () => { S.importMode = b.dataset.v; persist(); render(); }; });
    v.querySelector('#pickFile').onclick = async () => { const f = await N.openWav(); if (f) { S.importFile = f; render(); } };
    bindRun(v); bindResult(v);
  }
};
function bindRun(v) {
  for (const k of ['test', 'measure', 'analyze']) { const b = v.querySelector('#go-' + k); if (b) b.onclick = () => startRun(k); }
  const s = v.querySelector('#stopRun');
  if (s) s.onclick = () => { N.send({ cmd: 'stop' }); };
}
function bindResult(v) {
  v.querySelectorAll('[data-pair]').forEach(b => { b.onclick = () => { S.pair = +b.dataset.pair; render(); }; });
  const rv = v.querySelector('#reveal'); if (rv) rv.onclick = () => N.reveal(S.lastDir + '/ir.wav');
  const np = v.querySelector('#nextPos'); if (np) np.onclick = nextPosition;
}

// ---------- eventi del servizio
function onEvent(ev) {
  switch (ev.type) {
    case 'hello': S.svc = ev; N.send({ cmd: 'devices' }); render(); break;
    case 'devices': {
      S.devices = ev;
      const hasIn = n => ev.inputs.some(d => d.name === n), hasOut = n => ev.outputs.some(d => d.name === n);
      if (!hasIn(S.inDev)) S.inDev = (ev.inputs.find(d => d.default) || ev.inputs[0] || {}).name || '';
      if (!hasOut(S.outDev)) S.outDev = hasOut(S.inDev) ? S.inDev : (ev.outputs.find(d => d.default) || ev.outputs[0] || {}).name || '';
      if (S.step === 'connect') render();
      break;
    }
    case 'monitor': S.monitor = true; break;
    case 'levels': S.peaks = ev.peaks; updateMeters(); break;
    case 'progress':
      S.progress = ev;
      if (ev.peaks) S.peaks = ev.peaks;
      { const run = $('.run'); if (run && S.busy) { const tmp = document.createElement('div'); tmp.innerHTML = runBar(S.busy, S.busy === 'analyze'); run.replaceWith(tmp.firstElementChild); bindRun($('#view')); updateMeters(); } }
      break;
    case 'result':
      S.result = ev;
      if (S.busy === 'test') {
        S.testResult = ev;
        S.sweep.T = ev.suggestT; S.sweep.gap = ev.suggestGap; S.sweep.reps = ev.suggestReps;
        persist();
        S.busy = null;
      }
      if (!S.busy) render(); else { render(); }
      break;
    case 'saved':
      S.lastDir = ev.dir; S.busy = null; S.others = []; render(); toast(L('Misura salvata.', 'Measurement saved.'));
      if (N.placeReports) N.placeReports(ev.dir).then(o => { if (S.lastDir === ev.dir) { S.others = o || []; render(); } }).catch(() => {});
      break;
    case 'sweepfile': toast(L(`Sweep esportato: ${mmss(ev.seconds)}, ${ev.channels} tracce.`, `Sweep exported: ${mmss(ev.seconds)}, ${ev.channels} tracks.`)); N.reveal(ev.path); break;
    case 'stopped': S.busy = null; S.monitor = false; S.pink = false; S.progress = null; render(); break;
    case 'error':
      S.busy = null; S.pink = false; S.monitor = false;
      if (ev.error === 'rate') toast(L(`La scheda lavora a ${ev.inRate} Hz (ingresso) e ${ev.outRate} Hz (uscita): scegli la stessa frequenza in NAVATA o nella configurazione della scheda.`, `The interface runs at ${ev.inRate} Hz (input) and ${ev.outRate} Hz (output): choose the same rate in NAVATA or in the interface settings.`), true);
      else toast(ev.error, true);
      render();
      break;
    case 'service': if (!ev.ok) toast(ev.error, true); break;
    case 'account': if (ev.valid === false) emailGate(L('Il server non ha accettato la tua email: inseriscila di nuovo.', 'The server did not accept your email: please enter it again.')); break;
  }
}

// ---------- email obbligatoria
function emailGate(message) {
  document.querySelector('.ovl')?.remove();
  return new Promise(done => {
    const d = document.createElement('div'); d.className = 'ovl';
    d.innerHTML = `<div class="ncard"><img src="symbol.svg" alt="" class="nlogo"><h2>${L('Inserisci la tua email per usare NAVATA', 'Enter your email to use NAVATA')}</h2>
      <p>${L('NAVATA è gratuito. Per usarlo inserisci il tuo indirizzo email: basta farlo una volta.', 'NAVATA is free. To use it, enter your email address: you only need to do it once.')}</p>
      <div class="row"><input type="email" class="lem" placeholder="${L('La tua email', 'Your email')}"><button class="primary go">${L('Continua', 'Continue')}</button></div>
      <div class="lmsg${message ? ' bad' : ''}">${esc(message || '')}</div>
      <p class="dim">${L('La tua email viene registrata da Feliciano Chiriaco Plugins e aggiunta alla mailing list FCP per gli aggiornamenti; puoi disiscriverti quando vuoi con il link presente in ogni email.', 'Your email is registered by Feliciano Chiriaco Plugins and added to the FCP mailing list for updates; unsubscribe anytime with the link in every email.')}</p></div>`;
    document.body.append(d);
    const inp = d.querySelector('.lem'), go = d.querySelector('.go'), msg = d.querySelector('.lmsg');
    go.onclick = async () => {
      const email = String(inp.value || '').trim().toLowerCase();
      if (!/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email)) { msg.className = 'lmsg bad'; msg.textContent = L('Indirizzo email non valido.', 'Invalid email address.'); return; }
      go.disabled = true;
      const r = await N.setAccount(email, LANG.cur).catch(() => null);
      go.disabled = false;
      if (r && r.ok) { d.remove(); if (r.offline) toast(L('Salvata. Nessuna connessione: la registrazione verrà completata la prossima volta.', 'Saved. No internet connection: the registration will be completed next time.')); done(true); }
      else { msg.className = 'lmsg bad'; msg.textContent = L('Indirizzo email non valido.', 'Invalid email address.'); }
    };
    inp.addEventListener('keydown', e => { if (e.key === 'Enter') go.onclick(); });
    setTimeout(() => inp.focus(), 50);
  });
}

// ---------- avvio
(async function init() {
  N.onEvent(onEvent);
  S.info = await N.info();
  const saved = await N.loadSettings();
  if (saved) { for (const k of SAVED) if (saved[k] != null) S[k] = saved[k]; if (saved.lang) LANG.cur = saved.lang; }
  if (!S.root || S.info.selftest) S.root = S.info.root;
  document.getElementById('lang').addEventListener('click', e => { const b = e.target.closest('button'); if (b) { LANG.cur = b.dataset.v; persist(); render(); } });
  document.getElementById('steps').addEventListener('click', e => { const b = e.target.closest('[data-step]'); if (b) { if (b.dataset.step !== 'level') stopMonitor(); S.step = b.dataset.step; render(); } });
  document.getElementById('view').addEventListener('click', e => { const b = e.target.closest('[data-go]'); if (b) { stopMonitor(); S.step = b.dataset.go; render(); } });
  window.addEventListener('resize', drawCharts);
  render();
  const acc = await N.account();
  if (!acc.valid) await emailGate();
  N.send({ cmd: 'hello' });
  startGuide();
})();

// ---------- guida a riquadri della prima apertura (guide.js, uguale in tutti i software FCP): dopo l'email, una volta sola
function startGuide() {
  if (!window.FCPGuide) return;
  FCPGuide.init({
    accent: 'var(--gold, #D9A441)', lang: () => LANG.cur, delay: 800,
    load: () => S.guideDone, save: v => { S.guideDone = v; persist(); },
    busy: () => !!document.querySelector('.ovl'),
    steps: [
      { sel: null, t: ['Welcome to NAVATA MEASURE', 'Benvenuto in NAVATA MISURA'],
        x: ['Measure a real space: NAVATA plays a sweep through the speakers, records it with the microphones and computes the impulse responses that the NAVATA plug-in uses as a room. The ? button opens this guide again.',
            'Misura uno spazio vero: NAVATA suona uno sweep dalle casse, lo registra con i microfoni e calcola le risposte all\'impulso che il plugin NAVATA usa come stanza. Il pulsante ? riapre questa guida.'] },
      { sel: '#steps', t: ['The steps', 'I passi'], x: ['The measurement in order, from the top: follow the numbers. The pages without a number are extras.', 'La misura in ordine, dall\'alto: segui i numeri. Le pagine senza numero sono in piu\'.'] },
      { sel: '#view', t: ['The page of the step', 'La pagina del passo'], x: ['Settings, buttons and results of the step you are on.', 'Impostazioni, pulsanti e risultati del passo in cui sei.'] },
      { sel: '#guide', t: ['Instructions', 'Istruzioni'], x: ['What to do in this step and what to check. Click Guide to open or close them.', 'Cosa fare in questo passo e cosa controllare. Clic su Guida per aprirle o chiuderle.'] },
      { sel: '.hright', t: ['Language and guide', 'Lingua e guida'], x: ['IT / EN changes the language, ? opens this guide.', 'IT / EN cambia la lingua, ? riapre questa guida.'] }
    ]
  });
}
document.getElementById('guideBtn').onclick = () => window.FCPGuide && FCPGuide.open();

// per la prova automatica (main.js)
window.__navata = {
  go: s => { S.step = s; render(); },
  setPlace: (place, position) => { S.place = place; S.position = position; render(); },
  runTest: () => { S.step = 'test'; return startRun('test'); },
  runMeasure: () => { S.step = 'measure'; return startRun('measure'); },
  nextPosition: () => nextPosition(),
  jnd: () => ({ others: (S.others || []).length, rows: document.querySelectorAll('.jndbox tbody tr').length,
    cells: [...document.querySelectorAll('.jndbox tbody tr:last-child td')].map(t => t.textContent.trim()) }),
  scrollJnd: () => { const b = $('.jndbox'); if (b) b.scrollIntoView({ block: 'center' }); return !!b; },
  chartCheck: () => { const c = $('#envChart'); if (!c) return { canvas: false };
    const d = c.getContext('2d').getImageData(0, 0, Math.min(50, c.width), Math.min(50, c.height)).data;
    return { canvas: true, w: c.width, h: c.height, cw: c.clientWidth, pixel: [d[0], d[1], d[2], d[3]], error: window.__chartError || '',
      env: S.result && S.result.pairs[0] ? [typeof S.result.pairs[0].envRaw, (S.result.pairs[0].envRaw || []).length] : null }; },
  summary: () => ({ step: S.step, sweep: S.sweep, verdict: S.result && S.result.verdict, lastDir: S.lastDir,
    overflowX: document.documentElement.scrollWidth > window.innerWidth, viewOverflowX: $('#view').scrollWidth > $('#view').clientWidth + 1 })
};
