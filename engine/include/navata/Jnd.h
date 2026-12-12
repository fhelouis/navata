// FCP NAVATA - JND (just noticeable difference, la piu' piccola differenza udibile) dei parametri delle stanze.
// Serve a dire se due risposte (due posizioni, due ripetizioni, la stanza prevista e quella calcolata, due MACHINES)
// suonano diverse o no: ogni differenza si conta in JND (1 = al limite dell'udibile in un confronto diretto).
//
// Valori usati e fonti (vedi docs/JND.md per il dettaglio e i limiti):
//  - EDT, T20/T30 ........ 5 % del valore (ISO 3382-1:2009, appendice A; Seraphim 1958). Le ricerche successive
//                          trovano soglie piu' larghe (Blevins 2013: 24,5 % con rumore a banda stretta; Meng 2006:
//                          21-39 % con la musica): il 5 % e' il valore prudente e resta quello della norma.
//  - C50, C80 ............ 1 dB (ISO 3382-1; Bradley, Reich e Norcross 1999: C50 1,1 dB per la voce). Martellotta
//                          2010: la JND di C80 quasi non dipende dal tempo di riverbero.
//  - D50 ................. 0,05 (5 punti percentuali, ISO 3382-1).
//  - Ts .................. 10 ms (ISO 3382-1); negli spazi grandi e riverberanti l'8,5 % di Ts (Martellotta 2010).
//                          Si usa il maggiore dei due.
//  - DRR (diretto/riverbero, banda larga) 2 dB attorno a 0 e +10 dB, 6 dB a -10 e +20 dB (Larsen, Iyer, Lansing e
//                          Feng 2008, rumore a banda larga: 2-3 dB e 6-8 dB; qui l'estremo basso), in mezzo lineare.
//  - T alle basse (125-250 Hz), alle alte (2-4 kHz) e a 8 kHz: stesso 5 %. La norma da' la JND solo come media
//    500 Hz-1 kHz: e' un'estensione di NAVATA per il colore della coda (le macchine d'epoca si distinguono sopra i 4 kHz,
//    dove la ISO 3382 non guarda).
// I numeri unici sono quelli della ISO 3382-1: media delle bande d'ottava di 500 Hz e 1 kHz.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <string>
#include <vector>

#include "navata/Acoustics.h"

namespace navata {

enum JndParam { jEdt, jT, jTLow, jTHigh, jT8k, jC50, jC80, jD50, jTs, jDrr, kJndParams };
const char* jndKey(int p);        // "edt", "t", "tLow", "tHigh", "t8k", "c50", "c80", "d50", "ts", "drr"
const char* jndUnit(int p);       // "s", "s", "s", "s", "s", "dB", "dB", "%", "ms", "dB"

// Numeri unici di una risposta. ok[p] = false se il parametro non si puo' misurare (coda troppo corta o rumorosa).
struct Single {
    double v[kJndParams] = {};    // EDT, T, T basse, T alte, T a 8 kHz (s); C50, C80 (dB); D50 (%); Ts (ms); DRR (dB)
    bool ok[kJndParams] = {};
};

// bands: parametri per banda d'ottava (kBands, vedi Acoustics.h); drrDb: rapporto diretto/riverbero a banda larga.
Single singleNumbers(const std::vector<Params>& bands, double drrDb, bool drrOk = true);

// Rapporto diretto/riverbero (dB): energia entro 2,5 ms dal picco del suono diretto contro tutto il resto.
// h: risposta a banda larga, t0: inizio del suono diretto (onsetIndex).
double directToReverberant(const std::vector<float>& h, size_t t0, double fs);

// La JND del parametro p attorno al valore 'value' (nell'unita' del parametro).
double jndOf(int p, double value);

struct JndItem {
    int param = 0;
    double a = 0, b = 0;   // valori confrontati
    double jnd = 0;        // JND usata (attorno alla media di a e b)
    double n = 0;          // |a - b| in JND
    bool ok = false;       // entrambi misurabili
};
std::vector<JndItem> jndCompare(const Single& a, const Single& b);
// Differenza piu' grande in JND (0 se nulla e' confrontabile); 'which' = parametro.
double jndMax(const std::vector<JndItem>& items, int* which = nullptr);
inline double jndDistance(const Single& a, const Single& b, int* which = nullptr) { return jndMax(jndCompare(a, b), which); }

// Lettura per le persone: 0 sotto la JND (non si sente), 1 attorno alla JND (si sente in un confronto diretto),
// 2 oltre il doppio della JND (si sente chiaramente). Raggruppamento di NAVATA, non della norma.
int jndClass(double n);

}  // namespace navata
