// Lancia electron-builder usando Electron come Node (questo Mac non ha Node). Riusa le dipendenze di VIXER/FCP-VIXER-app.
// uso (da "NAVATA/app"): ELECTRON_NO_ASAR=1 ELECTRON_RUN_AS_NODE=1 ../../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron scripts/eb.js --mac dir --universal
// (prima: "make" nella cartella NAVATA, perche' l'app include build/navatad)
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
process.defaultApp = true;
require('../../../VIXER/FCP-VIXER-app/node_modules/electron-builder/cli.js');
