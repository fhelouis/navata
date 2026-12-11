// FCP NAVATA · ponte verso il processo principale. Niente Node nel renderer: solo queste funzioni.
'use strict';
const { contextBridge, ipcRenderer } = require('electron');
contextBridge.exposeInMainWorld('navata', {
  send: cmd => ipcRenderer.invoke('nv-send', cmd),
  onEvent: fn => ipcRenderer.on('nv-event', (e, ev) => fn(ev)),
  info: () => ipcRenderer.invoke('nv-info'),
  loadSettings: () => ipcRenderer.invoke('nv-settings-load'),
  saveSettings: data => ipcRenderer.invoke('nv-settings-save', data),
  measureDir: (root, place, position) => ipcRenderer.invoke('nv-measure-dir', root, place, position),
  placeReports: dir => ipcRenderer.invoke('nv-place-reports', dir),
  chooseDir: start => ipcRenderer.invoke('nv-choose-dir', start),
  openWav: () => ipcRenderer.invoke('nv-open-wav'),
  saveWav: suggested => ipcRenderer.invoke('nv-save-wav', suggested),
  reveal: p => ipcRenderer.invoke('nv-reveal', p),
  openUrl: u => ipcRenderer.invoke('nv-open-url', u),
  account: () => ipcRenderer.invoke('nv-account-get'),
  setAccount: (email, lang) => ipcRenderer.invoke('nv-account-set', email, lang)
});
