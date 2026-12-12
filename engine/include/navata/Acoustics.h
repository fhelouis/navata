// FCP NAVATA - analisi acustica di una risposta all'impulso (ISO 3382-1): bande d'ottava, metodo di Lundeby
// (punto in cui la coda finisce nel rumore), integrale di Schroeder con compensazione, EDT/T20/T30, C50/C80/D50/Ts,
// e ricostruzione della coda sotto il rumore (la coda continua a decadere invece di restare un fruscio).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <vector>

namespace navata {

// Bande d'ottava: centri 31,5 .. 16000 Hz. La prima comprende anche tutto il basso, l'ultima tutto l'alto:
// la somma delle bande ridà il segnale (filtri a fase zero, complementari).
constexpr int kBands = 10;
double bandCenter(int b);         // 31.5, 63, 125, ..., 16000
const char* bandName(int b);      // "31.5", "63", ..., "16k"
std::vector<std::vector<float>> octaveSplit(const std::vector<float>& x, double fs);

// Retta del decadimento trovata da Lundeby: livello (dB, energia per campione) = slope * t + icpt, t in secondi
// dall'inizio del segnale passato.
struct DecayFit {
    bool ok = false;
    double slope = 0;       // dB/s (negativo)
    double icpt = 0;        // dB a t = 0
    double noiseDb = 0;     // rumore di fondo (energia media per campione, dB)
    double cross = 0;       // s, dove la coda entra nel rumore
    double inr = 0;         // dB, rapporto impulso/rumore: icpt - noiseDb
    double tail = 0;        // energia stimata oltre cross (compensazione di Schroeder)
};
DecayFit lundeby(const std::vector<double>& energy, double fs);

struct Params {
    bool ok = false;
    DecayFit fit;
    double edt = 0, t20 = 0, t30 = 0;        // s (0 = non misurabile)
    double r20 = 0, r30 = 0;                 // coefficiente di correlazione delle rette (qualità)
    double c50 = 0, c80 = 0, d50 = 0, ts = 0;  // dB, dB, %, ms
    double curvature = 0;                    // % = 100 (T30/T20 - 1): oltre 10 = doppia pendenza (cappelle, volumi accoppiati)
    bool t20Valid = false, t30Valid = false, edtValid = false;
};

// Inizio dell'impulso secondo la ISO 3382: primo campione oltre -20 dB del picco (nella finestra prima del picco).
size_t onsetIndex(const std::vector<float>& h);

// Parametri di una banda (o del segnale intero). h: risposta della banda, t0: inizio del suono diretto.
Params analyze(const std::vector<float>& h, size_t t0, double fs);

// Ricostruzione della coda: in ogni banda l'inviluppo segue la retta di Lundeby anche sotto il rumore
// (guadagno sqrt(S / (S + N)), che vale ~1 dove il segnale domina). Restituisce la nuova lunghezza utile
// (dove tutte le bande sono scese di 'depthDb' sotto il picco), senza mai allungare il segnale.
struct Rebuilt {
    std::vector<float> h;
    double lengthSec = 0;
};
Rebuilt rebuildTail(const std::vector<float>& h, size_t t0, double fs, double depthDb = 100.0);

}  // namespace navata
