// FCP NAVATA - nucleo del plugin, comune ad AU e VST3.
// Audio: navata::Reverb su 1-16 canali (stessi ingressi e uscite), latenza zero. Formato del bus scelto
// nell'interfaccia quando lo stesso numero di canali puo' voler dire cose diverse (4: quad o ambisonics 1o ordine,
// 8: 7.1 o ottofonia, 16: ambisonics 3o ordine o canali discreti per la WFS), ordine dei canali surround
// (SMPTE, Film, DTS, AAC).
// Lavoro pesante fuori dal thread audio, in un thread del nucleo: lettura delle risposte (WAV di MISURA o altri),
// costruzione del convolutore, cambio di formato (un motore nuovo preparato a parte e scambiato al volo),
// curva di decadimento per il display, elenco delle stanze (misure in Documenti/FCP NAVATA/Misure e file in
// Documenti/FCP NAVATA/IR).
// Interfaccia: comandi JSON in ingresso (set, begin, end, ui, order, format, loadIr, listIrs, clearIr), eventi in
// uscita (params, ui, layout, meters, ir, irs, curve). Senza un'email valida l'audio passa senza elaborazione.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#pragma once
#include <atomic>
#include <complex>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "navata/Reverb.h"

namespace navata {

constexpr const char* kNavataVersion = "1.1.0";

// nomi usati dai wrapper AU e VST3
using ParamInfo = RevParamInfo;
inline const ParamInfo& paramInfo(int i) { return revParamInfo(i); }
inline int paramIndex(const std::string& id) { return revParamIndex(id); }
inline const char* switchLabel(int i, int v) { return revSwitchLabel(i, v); }
constexpr int kNumParams = kNumRevParams;

class NavataCore {
public:
    static constexpr int kMaxCh = 16;

    explicit NavataCore(const std::string& format);  // "AU" o "VST3"
    ~NavataCore();

    // ---- lato host (prepare/reset non durante process)
    void prepare(double fs, int maxBlock, int channels);
    void reset();
    void process(const float* const* in, float* const* out, int nch, int n);  // in e out possono coincidere
    int channels() const { return nch_; }
    double sampleRate() const { return fs_; }
    void setHostBypass(bool on) { hostBypass_.store(on); }
    bool hostBypass() const { return hostBypass_.load(); }
    static bool channelsSupported(int n) { return n >= 1 && n <= kMaxCh; }
    int latency() const { return 0; }
    double tailSeconds() const;
    void setTempo(double bpm) { if (bpm > 20 && bpm < 999) bpm_.store(bpm, std::memory_order_relaxed); }  // dalla DAW, nel thread audio

    static int paramCount() { return kNumParams; }
    // Ordine dei parametri per la DAW: banchi da 8 per Ableton Push e i controller (MAIN, TONE, IR, EQ, ECHO 1, ECHO 2,
    // SPECTRAL 1, SPECTRAL 2). Gli id restano quelli del motore: l'automazione salvata non cambia.
    static int hostOrder(int k) {
        static const int o[kNumParams] = {
            rMix, rDecay, rPreDelay, rSize, rType, rMachine, rBlend, rOutput,
            rBass, rTreble, rLowCut, rHighCut, rDiffusion, rChorus, rAttack, rWidth,
            rEngine, rIrDecay, rIrSize, rIrLength, rIrReverse, rRoute, rEarly, rLate,
            rEqLowFreq, rEqLowGain, rEqMidFreq, rEqMidGain, rEqMidQ, rEqHighFreq, rEqHighGain, rEra,
            rEchoOn, rEchoRoute, rEchoMode, rEchoTime, rEchoSync, rEchoNote, rEchoFeedback, rEchoLevel,
            rEchoLowCut, rEchoHighCut, rEchoMod, rEchoDrive, rEchoDuck, rDuck, rFreeze, rActive,
            rSpecOn, rSpecPos, rSpecFreeze, rSpecTime, rSpecFeedback, rSpecShift, rSpecBlur, rSpecLevel,
            rSpecTilt, rSpecSpray,
            rIrLevel, rIrParts, rIrDirect, rIrSplit, rIrEarlyDelay, rIrTailDelay, rErDir   // 1.1: in fondo, gli altri non si spostano
        };
        return k >= 0 && k < kNumParams ? o[k] : k;
    }
    double param(int i) const { return i >= 0 && i < kNumParams ? vals_[i].load(std::memory_order_relaxed) : 0.0; }
    void setParamFromHost(int i, double v);

    void setOffline(bool on) { offline_.store(on); }   // la DAW sta esportando (non in tempo reale)

    std::string saveState() const;
    bool loadState(const std::string& json);

    std::function<void(int index, double value)> onParamFromUi;
    std::function<void(int index, bool begin)> onGesture;

    // ---- lato interfaccia
    void attachUi(std::function<void(const std::string&)> emit);
    void detachUi();
    void handle(const std::string& json);
    std::string versionTag() const;
    int inOrder() const { return inOrder_.load(); }
    int outOrder() const { return outOrder_.load(); }

    struct UiLink {
        std::mutex m;
        NavataCore* core = nullptr;
    };
    std::shared_ptr<UiLink> uiLink() const { return link_; }

    // per le prove: aspetta che il thread del nucleo abbia finito il lavoro in coda (risposta, convolutore, formato)
    bool waitIdle(double seconds);

private:
    void emit(const std::string& json);
    void emitParams();
    void emitLayout();
    void emitUi();
    void emitIr();
    void timerLoop();
    void work();                // nel thread del nucleo
    // stanza richiesta, formato, convolutore: tutto il lavoro in attesa (con cfgMx_ gia' preso)
    struct Done { bool ir = false, layout = false; };
    Done applyPending(bool offline);
    void syncOffline();         // render offline: il lavoro in attesa si fa qui, prima del blocco (risultato sempre uguale)
    bool refreshIr(const Layout& lay);   // stanza in Ambisonics e livello del luogo, se servono
    void setFromUi(int i, double v);
    RevParams snapshot() const;
    void listIrs();
    void computeCurve(const RevParams& p);

    std::string format_;
    double fs_ = 48000;
    int maxBlock_ = 512, nch_ = 2;

    // motore attuale (thread audio), in arrivo (cambio di formato), dismesso
    std::unique_ptr<Reverb> engine_;
    std::atomic<Reverb*> nextEngine_{nullptr};
    std::atomic<Reverb*> oldEngine_{nullptr};
    Reverb* latest_ = nullptr;        // l'ultimo motore consegnato (per il thread del nucleo)
    Layout latestLayout_;
    mutable std::mutex cfgMx_;        // prepare e lavoro del nucleo
    std::atomic<double> bpm_{120.0};
    std::string fmtKey_ = "auto";     // formato scelto nell'interfaccia
    std::atomic<bool> fmtDirty_{false};

    std::atomic<double> vals_[kNumParams];
    std::atomic<unsigned> gen_{1};
    unsigned appliedGen_ = 0;
    std::atomic<unsigned> hostGen_{0};
    std::atomic<int> inOrder_{0}, outOrder_{0};
    std::atomic<bool> hostBypass_{false};
    std::vector<float> work_;
    std::vector<float*> ptr_;

    // risposta caricata
    std::shared_ptr<IrData> ir_;
    std::string irPath_, irPending_, irError_;
    std::string irChannels_ = "auto", irPendingCh_ = "auto";   // canali di un file a 4 (vedi irChannelKeys)
    IrData::Place irPlace_;           // livello e inizio del luogo salvati nel progetto (valgono finche' non si carica un'altra IR)
    std::atomic<bool> offline_{false}, irChanged_{false};
    std::atomic<double> offlineAt_{0};
    std::atomic<bool> irRequest_{false}, listRequest_{false}, clearRequest_{false};
    std::string builtKey_;
    std::atomic<bool> busy_{false};
    unsigned curveGen_ = 0;
    double curveAt_ = 0;

    // ordine dei canali del bus (cache del thread audio, ricalcolata quando cambiano ordine o motore)
    int mapInKey_ = -2, mapOutKey_ = -2;
    const void* mapEng_ = nullptr;
    int permIn_[kMaxCh] = {}, permOut_[kMaxCh] = {};
    float gainIn_[kMaxCh] = {}, gainOut_[kMaxCh] = {};
    bool idIn_ = true, idOut_ = true;

    // NAVATA SCOPE: ingresso e uscita di ogni canale (ordine canonico) per forme d'onda, spettri, campo e correlazioni
    static constexpr int kRing = 1 << 15;
    std::vector<float> ringIn_, ringOut_;
    std::atomic<unsigned long long> ringW_{0};
    unsigned long long ringR_ = 0;
    std::atomic<bool> scopeOn_{true};
    std::atomic<bool> layoutPending_{false};
    std::vector<float> wMin_, wMax_;   // colonna in corso della forma d'onda (sorgente x canale)
    double wCount_ = 0;
    std::vector<std::complex<double>> fftBuf_;
    std::vector<float> fftWin_;
    void emitScope();

    // misure
    std::atomic<double> inPk_{0}, outPk_{0}, wetPk_{0}, duck_{0};
    std::atomic<bool> locked_{false}, conv_{false};

    // interfaccia
    mutable std::mutex mx_;
    std::string uiJson_;
    std::mutex emitMx_;
    std::function<void(const std::string&)> emit_;
    std::atomic<bool> uiOpen_{false};
    unsigned hostGenSent_ = 0;
    std::atomic<bool> running_{true};
    std::thread timer_;
    std::shared_ptr<UiLink> link_;
};

}  // namespace navata
