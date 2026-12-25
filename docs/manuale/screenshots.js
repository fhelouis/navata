// FCP NAVATA - immagini dei manuali (shots/navata-<nome>-<lingua>.jpg) dal pannello vero (ui/index.html), con il segnale
// di prova, le curve e lo SCOPE che il pannello genera da solo quando gira fuori dal plugin.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
// Uso (dalla cartella NAVATA), una lingua per avvio:
//   NAVATA_LANGS=it ../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron docs/manuale/screenshots.js
//   NAVATA_SHOTS=window,rooms,... per rifarne solo alcune (predefinito: tutte)
const { app, BrowserWindow } = require('electron');
const path = require('path'), fs = require('fs');
const out = path.join(__dirname, 'shots');
const LANGS = (process.env.NAVATA_LANGS || 'it').split(',');
const SHOTS = (process.env.NAVATA_SHOTS || 'window,church,machines,presets,rooms,ir,drop,eq,echo,spectral,ambi,sono,io,help,small,email,support,about').split(',');
const preset = n => `loadPreset(allPresets().find(p => p.name === ${JSON.stringify(n)}));`;
const page = k => `UI.page = '${k}'; showPage();`;
// elenco delle stanze: due misure e un file d'esempio, poi la libreria NAVATA vera (library.json, scritta dal motore);
// suona la Navata di pietra della libreria, con la categoria Chiese aperta
const LIB = JSON.parse(fs.readFileSync(path.join(__dirname, 'library.json'), 'utf8'));
const ITEMS = [{ group: 'MISURA', name: 'San Marco - nave - centre', path: '/m/1/ir.wav' }, { group: 'MISURA', name: 'San Marco - nave - back', path: '/m/2/ir.wav' },
  { group: 'IR', name: 'Rehearsal room.wav', path: '/ir/sala.wav' }, ...LIB];
const nave = LIB.find(x => x.path === 'navata:stone-nave') || LIB[0];
const rooms = `H._emit({type:'irs', items:${JSON.stringify(ITEMS)}}); IRS.open = {'NAVATA/Churches': true};` +
  `H._emit({type:'ir', loaded:true, path:${JSON.stringify(nave.path)}, name:${JSON.stringify(nave.name)}, rt:${nave.rt || 5}, sources:1, mics:2, seconds:6.4, fs:48000});`;
const STATE = {
  window: preset('WALTHAM 86 Dark Church') + page('space'),
  church: "setParam('machine',0,true); setParam('type',4,true); setParam('decay',3.4,true); setParam('size',85,true);" + page('space'),
  machines: preset('WALTHAM 86 Medium Hall') + "machineMenu();",
  presets: preset('WALTHAM 86 Medium Hall') + "document.getElementById('presetName').click(); const r = [...document.querySelectorAll('.menu .mi')].find(e => /^(Machines|Macchine)/.test(e.textContent.trim())); r && r.dispatchEvent(new MouseEvent('mouseenter'));",
  rooms: preset('Stone Abbey') + "setParam('engine',1,true);" + rooms + page('space'),
  ir: preset('Stone Abbey') + "setParam('engine',2,true);" + rooms + page('ir'),
  drop: preset('Stone Abbey') + "setParam('engine',1,true);" + rooms + page('space') + "document.body.classList.add('dropping');",
  eq: preset('Dark Room') + page('eq'),
  echo: preset('Dub Plate Echo') + page('echo'),
  spectral: preset('Spectral Wash') + page('spec'),
  ambi: preset('AARHUS 00 Large Hall') + "IO.outOrder='fuma'; applyFakeLayout('ambi3',16); SCOPE.setView('field');",
  sono: preset('FERRY 86 Large Hall') + "applyFakeLayout('7.1.4',12); SCOPE.setView('sono');",
  io: "applyFakeLayout('7.1.4',12); document.getElementById('ioBtn').click();" +
    "const h = [...document.querySelectorAll('.menu .mh')].find(e => /BROWSER|BROWSER/.test(e.textContent) && /CHANNELS|CANALI/.test(e.textContent)); if (h) { h.nextElementSibling && h.nextElementSibling.remove(); h.remove(); }",
  help: preset('WALTHAM 86 Medium Hall') + "showHelp('machine');",
  small: preset('Velvet Vocal Hall') + "UI.scope=false; applyScopeUi(); fit();",
  email: "showEmailGate();",
  support: "window.__nagShot = showNag();",
  about: "showAbout();",
};
const ui = 'file://' + path.join(__dirname, '..', '..', 'ui', 'index.html');
const wait = ms => new Promise(r => setTimeout(r, ms));
app.on('window-all-closed', () => {});
app.whenReady().then(async () => {
  fs.mkdirSync(out, { recursive: true });
  for (const lang of LANGS) {
    const w = new BrowserWindow({ width: 1240, height: 884, useContentSize: true, show: false, backgroundColor: '#121315' });
    await w.loadURL(ui);
    await w.webContents.executeJavaScript(`localStorage.setItem('navata.email','demo@example.com'); localStorage.setItem('navata.lang','${lang}'); localStorage.setItem('navata.guide','1'); sessionStorage.setItem('navata.nag','1'); void 0`);
    await new Promise(r => { w.webContents.once('did-finish-load', r); w.webContents.reload(); });
    await wait(8000);
    for (const sh of SHOTS) {
      w.setContentSize(1240, sh === 'small' ? 640 : 884); await wait(400);
      await w.webContents.executeJavaScript(STATE[sh] + ' void 0');
      await wait(sh === 'support' ? 2600 : ['ambi', 'sono'].includes(sh) ? 9000 : 3000);
      await w.webContents.executeJavaScript("document.querySelectorAll('.fcpg').forEach(o => o.remove()); void 0"); await wait(200);  // la guida a riquadri non deve coprire le immagini (1.1)
      const img = await w.webContents.capturePage();
      fs.writeFileSync(path.join(out, `navata-${sh}-${lang}.jpg`), img.toJPEG(88));
      console.log('shot', sh, lang);
      await w.webContents.executeJavaScript("document.body.classList.remove('dropping'); closeMenus(); showHelp(null); document.querySelectorAll('.ovl').forEach(o => o.remove()); setParam('engine',0,true); UI.scope=true; applyScopeUi(); UI.page='space'; showPage(); SCOPE.setView('field'); IO.outOrder='smpte'; applyFakeLayout('stereo',2); fit(); void 0");
    }
    await w.webContents.executeJavaScript('localStorage.clear(); sessionStorage.clear(); void 0');
    w.destroy();
  }
  app.quit();
});
