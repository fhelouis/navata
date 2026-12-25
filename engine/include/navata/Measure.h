// FCP NAVATA - misura delle risposte all'impulso con lo sweep esponenziale di Angelo Farina (ESS):
// segnale di prova (rumore iniziale, poi per ogni cassa le ripetizioni dello sweep con il silenzio della coda),
// deconvoluzione, scarto delle ripetizioni disturbate, separazione della distorsione della cassa, controlli
// della ripresa (clip, livello, rumore, INR) e analisi ISO 3382 di ogni coppia cassa -> microfono.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <string>
#include <vector>

#include "navata/Acoustics.h"
#include "navata/Jnd.h"

namespace navata {

struct SweepParams {
    double fs = 48000;
    double f1 = 20, f2 = 22000;  // Hz (f2 si ferma comunque al 46% della frequenza di campionamento)
    double T = 15;               // s, durata di uno sweep
    double gap = 8;              // s di silenzio dopo ogni sweep (la coda deve finire nel rumore)
    double preroll = 2;          // s di silenzio iniziale: misura il rumore di fondo
    double levelDb = -12;        // dBFS di picco dello sweep
    int reps = 3;                // ripetizioni per ogni cassa
    int sources = 1;             // casse suonate a turno (matrice casse x microfoni)

    double f2eff() const;
    double L() const;            // costante del tempo dello sweep sincronizzato (Novak), s
    size_t sweepLen() const;
    size_t slotLen() const;      // sweep + silenzio
    size_t start(int source, int rep) const;  // campione d'inizio dello sweep
    size_t totalLen() const;
};

// Sweep sincronizzato (Farina / Novak): x(t) = sin(2 pi f1 L (e^{t/L} - 1)), dissolvenze di 1/6 d'ottava all'inizio
// e di 1/12 d'ottava alla fine, picco a levelDb.
std::vector<float> makeSweep(const SweepParams& p);
// Segnale di prova completo per una cassa (le altre restano mute nei suoi turni).
std::vector<float> makeTestSignal(const SweepParams& p, int source);

struct Check {
    std::string code;      // vedi Measure.cpp: clip, low-level, hot-level, noise, inr-low, inr-ok, rep-rejected, reps-differ, reps-jnd, distortion, no-signal, drift
    int severity = 0;      // 0 informazione, 1 attenzione, 2 da rifare
    int source = -1, mic = -1, rep = -1;
    double value = 0;
    int param = -1;        // per reps-jnd: il parametro che cambia di piu' (JndParam)
};

struct PairResult {
    int source = 0, mic = 0;
    double recPeakDb = -200;          // picco registrato durante gli sweep
    double noiseDb = -200;            // rumore di fondo dal silenzio iniziale (dBFS RMS)
    std::vector<double> noiseBandDb;  // rumore per banda d'ottava (dBFS)
    double delayMs = 0;               // arrivo del suono diretto (comprende la latenza della scheda)
    double h2Db = -200, h3Db = -200;  // distorsione della cassa (2a e 3a armonica, dB rispetto alla risposta lineare)
    int repsUsed = 0;
    std::vector<int> repsRejected;
    double repSpreadDb = -200;        // differenza fra le ripetizioni (dB sotto la risposta)
    Params broadband;
    std::vector<Params> bands;        // kBands
    double lengthSec = 0;             // lunghezza dell'IR pulita
    double drrDb = 0;                 // rapporto diretto/riverbero a banda larga (dalla IR pulita)
    Single single;                    // numeri unici ISO 3382-1 (500 Hz-1 kHz) per i confronti in JND
    double repJnd = -1;               // differenza piu' grande fra le ripetizioni tenute, in JND (-1 = una sola)
    int repJndParam = -1;
};

struct MeasureOptions {
    double keepBeforeMs = 1.0;  // margine prima del suono diretto
    bool keepDelay = false;     // true: l'IR comincia al momento dello sweep (latenza compresa)
    double latencyMs = -1;      // latenza nota della scheda (da loopback); <0 = sconosciuta
};

struct MeasureResult {
    SweepParams params;
    int mics = 0;
    std::vector<PairResult> pairs;               // sources * mics, ordine cassa-microfono
    std::vector<std::vector<float>> irRaw;       // stesso ordine, dopo deconvoluzione e taglio
    std::vector<std::vector<float>> irClean;     // coda ricostruita sotto il rumore, stessa normalizzazione
    double trimMs = 0;                          // silenzio tolto prima del suono diretto (uguale per tutte le coppie)
    bool timeRef = false;                       // tempi d'arrivo veri: sweep suonato e registrato dalla stessa scheda
    double normGainDb = 0;                       // guadagno applicato per portare il picco massimo a -6 dBFS
    std::vector<Check> checks;
    int verdict = 0;                             // 0 ottima, 1 buona, 2 utilizzabile, 3 da rifare
    // consigli per la misura successiva (dalla coda più lunga trovata)
    double suggestT = 0, suggestGap = 0;
    int suggestReps = 0;
    double rtMax = 0;                            // T30 (o T20) più lungo fra 125 Hz e 4 kHz
};

// Analisi di una registrazione fatta con lo stesso orologio (riproduzione e registrazione sulla stessa scheda):
// rec[m] = canale del microfono m, allineato al campione 0 del segnale di prova.
MeasureResult analyzeRecording(const std::vector<std::vector<float>>& rec, const SweepParams& p,
                               const MeasureOptions& opt = MeasureOptions());

// Registrazione fatta con un altro apparecchio (registratore separato): trova gli sweep, stima la deriva fra i due
// orologi, ricampiona e poi analizza come sopra. 'shiftOut' = campioni tolti all'inizio, 'ppmOut' = deriva stimata.
MeasureResult analyzeExternal(std::vector<std::vector<float>> rec, const SweepParams& p, const MeasureOptions& opt,
                              double* ppmOut = nullptr);

// Impulsi (palloncino, ciak, colpo di pistola a salve): ogni evento forte diventa una risposta; si tiene la migliore.
MeasureResult analyzeImpulses(const std::vector<std::vector<float>>& rec, double fs, const MeasureOptions& opt);

// Analisi di una IR già pronta (un file della libreria o di un altro programma).
MeasureResult analyzeIr(const std::vector<std::vector<float>>& ir, double fs);

// Ricampionamento di alta qualità (sinc finestrata): out[n] = in(n * ratio).
std::vector<float> resample(const std::vector<float>& in, double ratio);

// Rapporto in JSON (per l'app e per il file report.json accanto alle IR).
std::string resultJson(const MeasureResult& r);

}  // namespace navata
