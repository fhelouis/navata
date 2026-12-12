// FCP NAVATA - salvataggio di una misura (cartella della stanza) e stanza simulata per provare l'app senza scheda.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <string>
#include <vector>

#include "navata/Measure.h"

namespace navata {

// Scrive nella cartella 'dir' (creata se manca):
//   ir.wav            IR pulita (coda ricostruita), 32 bit float, un canale per coppia cassa -> microfono
//   ir-grezza.wav     IR come esce dalla deconvoluzione (solo tagliata e normalizzata)
//   registrazione.wav la registrazione originale (se rec non è nullo)
//   report.json       parametri, controlli, consigli; 'infoJson' (oggetto JSON) finisce sotto "info"
bool saveMeasurement(const std::string& dir, const MeasureResult& r, const std::vector<std::vector<float>>* rec,
                     const std::string& infoJson, std::string& err);

// JSON su una riga sola (per il protocollo a righe del servizio).
std::string oneLine(const std::string& json);

// Stanza simulata: suono diretto, riflessioni e coda con tempi di riverbero da chiesa (circa 5 s a 500 Hz).
std::vector<float> demoRoom(double fs, unsigned seed, double directMs, double lengthSec);

}  // namespace navata
