// FCP NAVATA - codici dell'Audio Unit (devono coincidere con Info.plist del bundle .component).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#pragma once

#define kNavataAUType 'aufx'
#define kNavataAUSubtype 'Navt'
#define kNavataAUManufacturer 'Fcpl'
#define NAVATA_AU_BUNDLE_ID "it.felicianochiriaco.navata.au"
#define NAVATA_AU_VIEW_CLASS "FCPNavataAUViewFactory"
// Proprieta' privata: puntatore al nucleo, per la finestra (stesso processo)
#define kNavataAUPropertyCore 64000
