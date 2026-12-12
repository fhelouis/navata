// FCP NAVATA · app di misura delle stanze (Electron).
// L'audio non gira in Electron: lo fa il servizio nativo `navatad` (C++, miniaudio), figlio dell'app, con comandi
// ed eventi a righe JSON su stdin/stdout. Se l'app si chiude, navatad vede stdin chiuso ed esce.
// Avvio in sviluppo (da NAVATA/app): ../../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron .
//   NAVATA_SIMULATE=1  nessuna scheda: le misure passano per una chiesa simulata
//   NAVATA_SELFTEST=<cartella>  prova automatica (simulata): misura di prova, misura completa, screenshot e chiude
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
'use strict';
const { app, BrowserWindow, ipcMain, dialog, shell } = require('electron');
const { spawn } = require('child_process');
const fs = require('fs'), path = require('path'), os = require('os');
const account = require('./account');

app.setName('FCP NAVATA');
if (process.env.NAVATA_USERDATA) app.setPath('userData', process.env.NAVATA_USERDATA);
const SELFTEST = process.env.NAVATA_SELFTEST || '';
const SIMULATE = !!process.env.NAVATA_SIMULATE || !!SELFTEST;
const UI = path.join(__dirname, 'ui', 'index.html');

const SERVICE = process.platform === 'win32' ? 'navatad.exe' : 'navatad';
function servicePath() {
  const packed = path.join(process.resourcesPath || '', SERVICE);
  if (app.isPackaged && fs.existsSync(packed)) return packed;
  return path.join(__dirname, '..', 'build', SERVICE);
}

let win = null, child = null, buf = '', quitting = false, restarts = 0;
const stderr = [], waiters = [];
function toUI(ev) { if (win && !win.isDestroyed()) win.webContents.send('nv-event', ev); }
function onLine(line) {
  let ev; try { ev = JSON.parse(line); } catch (e) { return; }
  for (let i = waiters.length - 1; i >= 0; i--) if (waiters[i].type === ev.type) { waiters[i].resolve(ev); waiters.splice(i, 1); }
  toUI(ev);
}
const waitFor = (type, ms = 120000) => new Promise((resolve, reject) => {
  const w = { type, resolve }; waiters.push(w);
  setTimeout(() => { const i = waiters.indexOf(w); if (i >= 0) { waiters.splice(i, 1); reject(new Error('attesa scaduta: ' + type)); } }, ms);
});

function startService() {
  const exe = servicePath();
  if (!fs.existsSync(exe)) { toUI({ type: 'service', ok: false, error: 'navatad non trovato: ' + exe + ' (compila con make in NAVATA)' }); return; }
  buf = '';
  child = spawn(exe, SIMULATE ? ['--simulate'] : [], { stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true });
  child.stdout.setEncoding('utf8');
  child.stdout.on('data', d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i); buf = buf.slice(i + 1); if (l) onLine(l); } });
  child.stderr.on('data', d => { stderr.push(String(d)); if (stderr.length > 50) stderr.shift(); });
  child.on('exit', code => {
    child = null;
    if (quitting) return;
    toUI({ type: 'service', ok: false, error: 'il servizio audio si è fermato (codice ' + code + ')' });
    if (restarts++ < 3) setTimeout(() => { startService(); send({ cmd: 'hello' }); toUI({ type: 'service', ok: true, restarted: true }); }, 800);
  });
  toUI({ type: 'service', ok: true });
}
function send(cmd) {
  if (!child || !child.stdin.writable) return false;
  child.stdin.write(JSON.stringify(cmd) + '\n');
  return true;
}

// Email obbligatoria: senza un'email valida il servizio riceve solo hello e devices.
const sharedDir = () => account.sharedDir(app.getPath('appData'));
let accountOk = false;
const netFetch = (...a) => require('electron').net.fetch(...a);
const accountVersion = () => app.getVersion() + ' (app)';
ipcMain.handle('nv-send', (e, cmd) => (accountOk || (cmd && ['hello', 'devices'].includes(cmd.cmd))) ? send(cmd) : false);
ipcMain.handle('nv-account-get', () => {
  const a = account.load(sharedDir()); accountOk = account.validEmail(a.email) || !!SELFTEST;
  return { email: account.validEmail(a.email) ? a.email : '', valid: accountOk };
});
ipcMain.handle('nv-account-set', async (e, email, lang) => {
  const r = await account.submit(sharedDir(), email, { version: accountVersion(), lang, fetch: netFetch, timeoutMs: 8000 });
  if (r.ok) accountOk = true;
  return r;
});
function registerAtStart() {
  accountOk = account.validEmail(account.load(sharedDir()).email) || !!SELFTEST;
  if (SELFTEST || !accountOk) return;
  account.registerSaved(sharedDir(), { version: accountVersion(), fetch: netFetch, timeoutMs: 5000 }).then(r => {
    if (r === 'invalid_email') { accountOk = false; toUI({ type: 'account', valid: false, error: 'invalid_email' }); }
  }).catch(() => {});
}

// Cartella delle misure: Documenti/FCP NAVATA/Misure (si può cambiare)
const defaultRoot = () => SELFTEST ? path.join(SELFTEST, 'Misure') : path.join(app.getPath('documents'), 'FCP NAVATA', 'Misure');
const settingsFile = () => path.join(app.getPath('userData'), 'settings.json');
ipcMain.handle('nv-settings-load', () => { try { return JSON.parse(fs.readFileSync(settingsFile(), 'utf8')); } catch (e) { return null; } });
ipcMain.handle('nv-settings-save', (e, data) => {
  try {
    fs.mkdirSync(path.dirname(settingsFile()), { recursive: true });
    const tmp = settingsFile() + '.tmp';
    fs.writeFileSync(tmp, JSON.stringify(data, null, 1));
    fs.renameSync(tmp, settingsFile());
    return true;
  } catch (e) { return false; }
});
ipcMain.handle('nv-info', () => ({ version: app.getVersion(), simulate: SIMULATE, selftest: !!SELFTEST, root: defaultRoot(), platform: process.platform }));
// Cartella nuova e libera per una misura: <radice>/<luogo>/<posizione> [2], [3]...
const clean = s => String(s || '').replace(/[\\/:*?"<>|\u0000-\u001f]/g, ' ').replace(/\s+/g, ' ').trim().slice(0, 80);
ipcMain.handle('nv-measure-dir', (e, root, place, position) => {
  const base = path.join(root || defaultRoot(), clean(place) || 'Luogo', clean(position) || 'Posizione 1');
  let d = base;
  for (let n = 2; fs.existsSync(d); n++) d = base + ' ' + n;
  return d;
});
// Le altre misure dello stesso luogo (cartelle sorelle con report.json), per i confronti in JND fra le posizioni.
ipcMain.handle('nv-place-reports', (e, dir) => {
  const out = [];
  try {
    const parent = path.dirname(String(dir || '')), self = path.resolve(String(dir || ''));
    for (const name of fs.readdirSync(parent)) {
      const d = path.join(parent, name);
      if (path.resolve(d) === self) continue;
      const f = path.join(d, 'report.json');
      if (!fs.existsSync(f)) continue;
      try {
        const r = JSON.parse(fs.readFileSync(f, 'utf8'));
        if (!Array.isArray(r.pairs)) continue;
        out.push({
          name, time: fs.statSync(f).mtimeMs, position: (r.info && r.info.position) || name,
          pairs: r.pairs.map(p => ({ source: p.source, mic: p.mic, single: p.single || null, jnd: p.jnd || null }))
        });
      } catch (err) { /* report illeggibile: si salta */ }
    }
  } catch (err) { /* cartella del luogo non leggibile */ }
  return out.sort((a, b) => a.time - b.time);
});
ipcMain.handle('nv-choose-dir', async (e, start) => {
  const r = await dialog.showOpenDialog(win, { title: 'Cartella delle misure', defaultPath: start || defaultRoot(), properties: ['openDirectory', 'createDirectory'] });
  return r.canceled ? null : r.filePaths[0];
});
ipcMain.handle('nv-open-wav', async () => {
  const r = await dialog.showOpenDialog(win, { title: 'Registrazione o IR (WAV)', properties: ['openFile'], filters: [{ name: 'WAV', extensions: ['wav', 'wave'] }] });
  return r.canceled ? null : r.filePaths[0];
});
ipcMain.handle('nv-save-wav', async (e, suggested) => {
  const r = await dialog.showSaveDialog(win, { title: 'Sweep da suonare', defaultPath: path.join(app.getPath('documents'), suggested || 'NAVATA sweep.wav'), filters: [{ name: 'WAV', extensions: ['wav'] }] });
  return r.canceled ? null : r.filePath;
});
ipcMain.handle('nv-reveal', (e, p) => { if (p && fs.existsSync(p)) shell.showItemInFolder(p); });
ipcMain.handle('nv-open-url', (e, u) => { if (/^https:\/\//.test(String(u))) shell.openExternal(u); });

function createWindow() {
  win = new BrowserWindow({
    width: 1280, height: 840, minWidth: 900, minHeight: 620, backgroundColor: '#121417', title: 'FCP NAVATA',
    ...(process.platform === 'darwin' ? { titleBarStyle: 'hiddenInset' } : { autoHideMenuBar: true }), show: !SELFTEST,
    webPreferences: { preload: path.join(__dirname, 'preload.js'), contextIsolation: true, nodeIntegration: false, sandbox: true }
  });
  win.loadFile(UI);
  win.webContents.setWindowOpenHandler(({ url }) => { if (/^https:\/\//.test(url)) shell.openExternal(url); return { action: 'deny' }; });
  win.webContents.on('will-navigate', (e, url) => { if (!url.startsWith('file://')) e.preventDefault(); });
}

// Prova automatica: misura di prova e misura completa sulla chiesa simulata, screenshot di ogni passo a due larghezze.
async function selftest() {
  const out = SELFTEST; fs.mkdirSync(out, { recursive: true });
  const result = { steps: [] };
  const js = code => win.webContents.executeJavaScript(code);
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  const shot = async name => { await sleep(350); const img = await win.webContents.capturePage(); fs.writeFileSync(path.join(out, name), img.toPNG()); };
  try {
    for (const [w, h] of [[1280, 840], [900, 620]]) {
      win.setContentSize(w, h); await sleep(300);
      for (const s of ['place', 'connect', 'level', 'test', 'measure', 'import', 'guide']) { await js(`window.__navata.go(${JSON.stringify(s)})`); await shot(`${w}-${s}.png`); }
    }
    win.setContentSize(1280, 840);
    await js(`window.__navata.setPlace("Abbazia di prova", "Navata, cassa all'altare")`);
    await js('window.__navata.go("test")');
    const r1 = waitFor('result', 180000);
    await js('window.__navata.runTest()');
    const t = await r1; result.steps.push({ name: 'test', verdict: t.verdict, rtMax: t.rtMax, suggestT: t.suggestT });
    await shot('1280-test-done.png');
    await js('window.__navata.go("measure")');
    const r2 = waitFor('saved', 300000);
    await js('window.__navata.runMeasure()');
    const s = await r2; result.steps.push({ name: 'measure', dir: s.dir, files: fs.readdirSync(s.dir) });
    await sleep(800);
    await shot('1280-result.png');
    // seconda posizione dello stesso luogo: confronto in JND con la prima
    await js('window.__navata.nextPosition()');
    const r3 = waitFor('saved', 300000);
    await js('window.__navata.runMeasure()');
    const s2 = await r3; result.steps.push({ name: 'measure-2', dir: s2.dir });
    await sleep(1200);
    result.jnd = await js('window.__navata.jnd()');
    await js('window.__navata.scrollJnd()');
    await shot('1280-result-jnd.png');
    win.setContentSize(900, 620); await js('window.__navata.scrollJnd()'); await shot('900-result.png');
    result.ui = await js('window.__navata.summary()');
    result.chart = await js('window.__navata.chartCheck()');
    result.ok = true;
  } catch (err) {
    result.ok = false; result.error = String(err && err.stack || err);
    try { await shot('errore.png'); } catch (e) {}
  }
  result.serviceStderr = stderr.join('');
  fs.writeFileSync(path.join(out, 'selftest.json'), JSON.stringify(result, null, 1));
  quitting = true; app.quit();
}

app.whenReady().then(() => {
  registerAtStart();
  createWindow();
  startService();
  win.webContents.once('did-finish-load', () => { send({ cmd: 'hello' }); if (SELFTEST) setTimeout(selftest, 800); });
});
app.on('window-all-closed', () => app.quit());
app.on('before-quit', () => {
  quitting = true;
  if (child) { const c = child; try { c.stdin.end(); } catch (e) {} setTimeout(() => { try { c.kill(); } catch (e) {} }, 1500); }
});
