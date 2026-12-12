// FCP NAVATA - moduli intorno al riverbero, tutti sul ramo riverberato (l'asciutto non si tocca mai):
//   INPUT EQ  low shelf, mid peak, high shelf sul segnale che entra nello spazio (e nell'eco)
//   ECHO      eco a nastro: tempo libero o a tempo della DAW, Normal / Ping-Pong / Wide, feedback con filtri,
//             drive e modulazione nel giro, duck. Tre instradamenti: in parallelo, dentro il riverbero, dopo.
//   SPECTRAL  STFT (2048 punti a 48 kHz, sovrapposizione 75 %): freeze dello spettro, delay per frequenza
//             (Tilt: alti piu' tardi o prima dei bassi; Spray: ogni banda un po' diversa), feedback, blur
//             (lo spettro si allunga nel tempo: diventa una coda) e shift in semitoni (con il feedback: shimmer).
//             Prima del riverbero (lo spazio riverbera il risultato) o dopo (lavora sulla coda).
// Tutto senza allocazioni nel thread audio (memoria preparata in prepare).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <memory>
#include <utility>
#include <vector>

#include "navata/Reverb.h"

namespace navata {

// Valori delle scelte (stessi indici dei parametri)
enum EchoRoute { echoParallel, echoIntoReverb, echoAfterReverb, kNumEchoRoutes };
enum EchoMode { echoNormal, echoPingPong, echoWide, kNumEchoModes };
enum SpecPos { specBefore, specAfter };
constexpr int kNumEchoNotes = 15;
const char* echoNoteName(int i);        // "1/32" ... "2/1"
double echoNoteBeats(int i);            // durata in quarti
double fxTailSeconds(const RevParams& p, double bpm);   // coda in piu' data da ECHO e SPECTRAL (s)

class InputEq {
public:
    void prepare(double fs, int channels);
    void set(const RevParams& p);
    bool active() const { return on_; }
    void process(float* const* x, int channels, int n);
    void clear();
    // risposta in dB a una frequenza (per le prove e il disegno)
    static double responseDb(const RevParams& p, double fs, double f);
private:
    // filtro a variabili di stato trapezoidale (Simper): stessa risposta dei biquad RBJ, ma i coefficienti si
    // possono muovere mentre suona senza transitori (lo stato sono le correnti dei due integratori)
    struct Bq { double a1 = 1, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0, z1 = 0, z2 = 0; };
    void design(int band);
    double fs_ = 48000;
    double cur_[7] = {}, mid_[7] = {}, tgt_[7] = {};
    bool on_ = false;
    Bq coef_[3];
    std::vector<Bq> st_;   // [canale * 3 + banda]
};

class Echo {
public:
    void prepare(double fs, int channels, int maxBlock);
    void set(const RevParams& p, double bpm);
    bool on() const { return on_ || gate_ > 0.0; }          // acceso, o ancora in dissolvenza
    int route() const { return liveRoute_; }               // percorso che suona (cambia a eco muta)
    void snap() { gate_ = on_ ? 1.0 : 0.0; liveRoute_ = route_; fbC_ = fb_; hpC_ = hpA_; lpC_ = lpA_; modC_ = mod_; driveC_ = drive_; }
    double seconds() const { return timeS_; }     // tempo attuale dell'eco (per la coda del plugin)
    double feedback() const { return fb_; }
    // in -> out (out sovrascritto: solo le ripetizioni); pairs per Ping-Pong e Wide
    void process(const float* const* in, float* const* out, int channels, int n, const std::vector<std::pair<int, int>>& pairs);
    void clear();
private:
    struct Ch {
        std::vector<float> buf;
        unsigned mask = 0, w = 0;
        double hp1 = 0, lp1 = 0, lp2 = 0;   // filtri del giro (un polo ciascuno, lp a due poli)
        int partner = -1, role = 0;          // Ping-Pong: 1 = prima voce (riceve l'ingresso), 2 = seconda
        double timeMul = 1.0;
        double ph = 0;
        unsigned fresh = 0;   // campioni scritti dall'ultimo azzeramento (oltre: il buffer vale vuoto)
    };
    double fs_ = 48000;
    std::vector<Ch> ch_;
    std::vector<std::vector<float>> tap_;
    bool on_ = false;
    int route_ = 0, mode_ = 0, lastMode_ = -1;
    double timeS_ = 0.375, curD_ = 0, fb_ = 0.35, hpA_ = 0, lpA_ = 0, mod_ = 0, drive_ = 0, level_ = 0.5, curLevel_ = 0;
    double duckDb_ = 0, env_ = 0, envA_ = 0, envR_ = 0, duckG_ = 1;
    double gate_ = 0, oldD_ = 0, fbC_ = 0, hpC_ = 0, lpC_ = 0, modC_ = 0, driveC_ = 0;
    int liveRoute_ = 0, xf_ = 0, xfLen_ = 1;
};

class Spectral {
public:
    Spectral();
    ~Spectral();
    void prepare(double fs, int channels);
    void set(const RevParams& p);
    bool on() const { return on_ || gate_ > 0.0; }          // acceso, o ancora in dissolvenza
    int position() const { return livePos_; }              // posizione che suona (cambia a muto)
    void snap() { gate_ = on_ ? 1.0 : 0.0; livePos_ = pos_; }
    int latency() const;                         // campioni di ritardo del solo segnale spettrale
    // in -> out (out sovrascritto con il solo segnale spettrale, gia' con il livello)
    void process(const float* const* in, float* const* out, int channels, int n);
    void clear();
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
    bool on_ = false, wasOn_ = false;
    int pos_ = specAfter, livePos_ = specAfter;
    double gate_ = 0;
};

}  // namespace navata
