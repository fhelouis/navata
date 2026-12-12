// FCP NAVATA - convoluzione a latenza zero per riverberi lunghi (anche 30 s), qualsiasi matrice ingressi x uscite.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// Partizioni non uniformi (schema di Gardner / Garcia):
//   - testa  [0, 64)            : FIR diretto nel tempo (nessun ritardo)
//   - fascia 1 [64, 1024)       : blocchi da 64   (FFT 128),   calcolata nel thread audio
//   - fascia 2 [1024, 8192)     : blocchi da 512  (FFT 1024),  nel thread audio
//   - fascia 3 [8192, 65536)    : blocchi da 4096 (FFT 8192),  in un thread di lavoro
//   - fascia 4 [65536, fine)    : blocchi da 32768 (FFT 65536), in un thread di lavoro
// Ogni fascia con blocco B parte dall'istante S >= B (>= 2B se lavora in un thread): il suo ritardo di calcolo e'
// coperto dalle fasce precedenti, quindi la somma e' la convoluzione esatta senza latenza.
// Ogni fascia usa la linea di ritardo in frequenza (FDL): uno spettro di ingresso per blocco, condiviso da tutte le uscite.
// Nel thread audio: niente allocazioni ne' blocchi; aspetta il thread di lavoro solo se e' in ritardo
// (render offline piu' veloce del tempo reale), cosi' il risultato e' sempre identico.
#pragma once
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace navata {

// FFT reale di lunghezza N (potenza di 2), tabelle precalcolate, nessuna allocazione dopo la costruzione.
// Spettro: N/2+1 coppie (re, im). inverse() restituisce x * 1 (scala gia' applicata).
class RealFft {
public:
    explicit RealFft(int n);
    int size() const { return n_; }
    void forward(const float* in, float* re, float* im);   // re, im: n/2+1
    void inverse(const float* re, const float* im, float* out);
private:
    void cfft(float* re, float* im, bool inv);
    int n_, m_;
    std::vector<int> rev_;
    std::vector<float> cw_, sw_;     // twiddle della FFT complessa (m/2)
    std::vector<float> rw_, iw_;     // twiddle della separazione reale (m)
    std::vector<float> zr_, zi_;     // lavoro
};

class Convolver {
public:
    // ir[i][o]: risposta dall'ingresso i all'uscita o (vuota = nessun percorso). threaded=false: tutto nel chiamante.
    Convolver(const std::vector<std::vector<std::vector<float>>>& ir, int nIn, int nOut, bool threaded);
    ~Convolver();
    int inputs() const { return nIn_; }
    int outputs() const { return nOut_; }
    size_t length() const { return len_; }
    void reset();
    // out[o][0..n) = convoluzione (sovrascrive). in e out non devono coincidere.
    void process(const float* const* in, float* const* out, int n);
    // secondi passati da questo thread ad aspettare le fasce lunghe (solo piu' veloce del tempo reale)
    static double& waitSeconds();

private:
    struct Tier;
    void runTier(Tier& t);
    void worker(Tier* t);

    int nIn_, nOut_;
    size_t len_ = 0;
    // testa diretta
    int head_ = 0;
    std::vector<std::vector<float>> headIr_;   // [i*nOut+o] (head_ campioni, al contrario)
    std::vector<std::vector<float>> hist_;     // per ingresso: head_-1 campioni passati + blocco
    // fasce
    std::vector<std::unique_ptr<Tier>> tiers_;
    // anello di uscita
    std::vector<std::vector<float>> ring_;
    size_t ringMask_ = 0;
    unsigned long long now_ = 0;
    bool threaded_;
public:
    bool threaded() const { return threaded_; }
};

}  // namespace navata
