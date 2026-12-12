// FCP NAVATA - libreria di stanze NAVATA: risposte all'impulso calcolate qui, da modelli nostri.
// Stanze a parallelepipedo (sorgenti immagine per le prime riflessioni, coda diffusa per banda d'ottava con il tempo
// di riverbero di Eyring dai materiali delle superfici e dall'assorbimento dell'aria, coppia di microfoni distanziati),
// piastre e molle registrate dagli algoritmi di NAVATA, texture sintetiche. Nessun file e nessuna misura di altri.
// Il percorso di una stanza della libreria e' "navata:<id>": loadIr() lo riconosce e la calcola (circa 0,1-1 s).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <memory>
#include <string>
#include <vector>

namespace navata {

struct IrData;

struct LibItem {
    std::string id;              // per il percorso navata:<id>
    std::string cat, catIt;      // categoria (inglese, italiano)
    std::string name, nameIt;    // nome (inglese, italiano)
    std::string info, infoIt;    // una riga: dimensioni, materiali, tempo di riverbero previsto
    double rtPredicted = 0;      // T30 previsto a 500 Hz-1 kHz (s), 0 se non e' una stanza
};

const std::vector<LibItem>& libraryItems();
bool isLibraryPath(const std::string& path);
// Calcola la stanza (stereo, 48 kHz). nullptr se l'id non esiste.
std::shared_ptr<IrData> libraryIr(const std::string& path, std::string& err);

}  // namespace navata
