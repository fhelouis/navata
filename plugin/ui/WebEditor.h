// FCP NAVATA - finestra del plugin: l'interfaccia HTML (ui/) in una WKWebView collegata al nucleo (NavataCore).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#pragma once

namespace navata { class NavataCore; }

// Crea la vista (NSView*, +1: chi la riceve la rilascia con navataReleaseEditor o CFRelease).
void* navataCreateEditor(navata::NavataCore* core, const char* uiDir, double width, double height);
void navataReleaseEditor(void* view);
void navataAttachEditor(void* view, void* parent);
void navataResizeEditor(void* view, double width, double height);
// Cartella Resources/ui del bundle che contiene questo codice (vuota se non trovata).
const char* navataUiDir();

// Dimensioni predefinite della finestra (il rack si scala sempre intero, vedi fit() in ui/app.js)
constexpr double kNavataEditorWidth = 1066, kNavataEditorHeight = 760;  // 0,86 x il rack 1240 x 884 (con NAVATA SCOPE)
