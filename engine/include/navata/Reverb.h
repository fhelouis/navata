// FCP NAVATA - il riverbero: algoritmi originali (hall, plate, room, chamber, church, ambience, spring, non-lin,
// reverse) e convoluzione con le stanze misurate, a latenza zero, da mono a 16 canali (stereo, quadrifonia,
// ottofonia, 5.1, 7.1, 7.1.4, ambisonics fino al 3o ordine, canali discreti per la WFS).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// ALGO (tutto nel thread audio):
//   pre-delay -> diffusione d'ingresso (4 passa-tutto) -> attack (3 passa-tutto lunghi: la coda "fiorisce")
//   -> FDN di 16 linee (matrice di Hadamard, modulazione lenta, decadimento per bande alla Jot: bassi, medi, alti)
//   + riflessioni iniziali (prime riflessioni diverse per ogni uscita, densita' e tempi dal tipo e da Size).
//   Ogni uscita legge le 16 linee con segni diversi (righe di Hadamard): uscite scorrelate su qualsiasi formato.
//   SPRING: due molle (anelli con catene di passa-tutto disperdenti, il "boing").
//   NON-LIN e REVERSE: risposta generata (rumore "velvet" con inviluppo a cancello o crescente) nel convolutore.
// IR: la risposta misurata (MISURA o file) entra nel convolutore, modellata fuori dal thread audio:
//   Decay x per banda (Bass e Treble), Length, Attack, Early/Late.
// ERA: Clean, Vintage (banda stretta e grana), Lo-Fi (campionamento basso e 12 bit), solo sul segnale riverberato.
// Uscita: Low Cut / High Cut, Width, Duck (la coda si abbassa mentre si canta), Mix, Output.
// Moduli (Effects.h), tutti sul ramo riverberato:
//   ingresso -> INPUT EQ -> [ECHO dentro il riverbero] -> [SPECTRAL prima] -> pre-delay -> spazio
//   -> + ECHO in parallelo -> [ECHO dopo il riverbero] -> [SPECTRAL dopo] -> era, filtri, width, duck, mix.
#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "navata/Convolver.h"

namespace navata {

enum RevParam {
    rActive, rEngine, rType, rEra, rDecay, rPreDelay, rSize, rAttack, rDiffusion, rBass, rTreble, rChorus,
    rEarly, rLate, rWidth, rLowCut, rHighCut, rDuck, rFreeze, rIrDecay, rIrLength, rMix, rOutput,
    // INPUT EQ (sul segnale che entra nello spazio)
    rEqLowFreq, rEqLowGain, rEqMidFreq, rEqMidGain, rEqMidQ, rEqHighFreq, rEqHighGain,
    // ECHO
    rEchoOn, rEchoRoute, rEchoMode, rEchoTime, rEchoSync, rEchoNote, rEchoFeedback, rEchoLowCut, rEchoHighCut,
    rEchoMod, rEchoDrive, rEchoDuck, rEchoLevel,
    // SPECTRAL
    rSpecOn, rSpecPos, rSpecFreeze, rSpecTime, rSpecTilt, rSpecSpray, rSpecFeedback, rSpecBlur, rSpecShift, rSpecLevel,
    // MACHINE: carattere di una macchina d'epoca sopra i tipi algoritmici (0 = NAVATA)
    rMachine,
    // IR e HYBRID: forma dell'impulso, poi stanza e algoritmo insieme (in parallelo o la stanza dentro l'algoritmo)
    rRoute, rBlend, rIrSize, rIrReverse,
    // dalla 1.1 (sempre in fondo: gli id dei parametri nelle DAW sono questi numeri; i valori predefiniti lasciano il
    // suono della 1.0, cosi' i progetti gia' fatti suonano uguali)
    rIrLevel,                                    // livello e inizio della IR: Auto, Place (uguali per tutto il luogo), As Measured
    rIrParts, rIrDirect, rIrSplit, rIrEarlyDelay, rIrTailDelay,   // diretto, prime riflessioni e coda separati
    rErDir,                                      // Ambisonics: prime riflessioni con una direzione, stanze della libreria in 3o ordine
    kNumRevParams
};
enum RevEngine { kAlgo, kIr, kHybrid, kNumEngines };
enum RevIrLevel { lvAuto, lvPlace, lvMeasured };
enum RevRoute { routeParallel, routeSerial };
enum RevType { tHall, tPlate, tRoom, tChamber, tChurch, tAmbience, tSpring, tNonLin, tReverse, kNumTypes };
enum RevEra { eClean, eVintage, eLoFi, kNumEras };
// Macchine: 0 NAVATA, poi in ordine di anno (nomi: citta' + anno). Cosa le ispira e' scritto solo nel manuale.
constexpr int kNumMachines = 11;
const char* machineName(int m);

struct RevParamInfo {
    const char* id;
    const char* name;
    double min, max, def;
    const char* unit;
    int steps;
    bool log;
};
const RevParamInfo& revParamInfo(int i);
int revParamIndex(const std::string& id);
const char* revSwitchLabel(int i, int v);
const char* typeName(int t);

struct RevParams {
    double v[kNumRevParams];
    RevParams();
    double& operator[](int i) { return v[i]; }
    double operator[](int i) const { return v[i]; }
    bool set(const std::string& id, double value);
};

// Formato dei canali del bus
enum class Fmt { Mono, Stereo, Quad, S51, S71, S714, Octo, Ambi1, Ambi2, Ambi3, Discrete };
struct Layout {
    Fmt fmt = Fmt::Stereo;
    int channels = 2;
    const char* key = "stereo";
    std::vector<double> wetGain;   // peso del riverbero per canale (LFE 0, ambisonics per ordine)
    std::vector<int> feeds;        // canali che alimentano il riverbero (ambisonics: solo W; LFE escluso)
    std::vector<std::pair<int, int>> pairs;  // coppie per Width
};
Layout layoutFor(int channels);                            // il piu' probabile per quel numero di canali
Layout layoutFromKey(const std::string& key, int channels);
std::vector<std::string> layoutKeys(int channels);         // scelte possibili per quel numero di canali
const char* layoutName(const std::string& key);

// Risposta all'impulso caricata (MISURA: un canale per coppia sorgente -> microfono, sorgente per sorgente)
struct IrData {
    std::vector<std::vector<float>> ch;
    double fs = 48000;
    int sources = 1, mics = 1;
    std::string name, path;
    // letture per l'interfaccia (dalla risposta originale)
    double rt = 0;                 // T30 medio 500 Hz-1 kHz (s)
    double rtBand[10] = {};
    double mixMs = 80;             // passaggio stimato fra prime riflessioni e coda (dal suono diretto)
    double onsetMs = 0;            // arrivo del suono diretto dentro il file
    // canali del file (vedi irChannelKeys): come sono stati letti e se la scelta e' esplicita
    int fileChannels = 0;
    std::string routing;           // "ts", "ambix", "fuma", "quad" (solo file a 4 canali), altrimenti vuoto
    bool routingChosen = false;    // scelto dall'utente (non dal nome): un file Ambisonics si decodifica sugli altri formati
    bool ambisonic = false;        // stanza della libreria calcolata in Ambisonics di 3o ordine
    unsigned long long serial = 0; // diverso per ogni risposta caricata (l'indirizzo di memoria si puo' ripetere)
    // luogo: tutte le posizioni della stessa cartella (o della stessa misura) condividono livello e inizio
    struct Place {
        int count = 0;             // risposte trovate (0: non ancora cercate)
        double loud = 0;           // energia pesata della piu' forte (media sui canali, riferita a 48 kHz)
        double start = 0;          // s, arrivo piu' precoce del luogo
        double lead = 0;           // s, istante del primo campione di questo file (misure dell'app: taglio gia' fatto)
        double undoDb = 0;         // dB, guadagno dato dall'app al file, da togliere
        double ownDb = 0;          // dB, questa risposta rispetto alla piu' forte del luogo
    } place;
};
// Scelte per un file a 4 canali: auto, ts, ambix, fuma, quad
const std::vector<std::string>& irChannelKeys();
// Cerca le altre posizioni dello stesso luogo e riempie ir.place (legge i file: fuori dal thread audio). Se 'known' ha gia'
// loud e start (salvati nel progetto) usa quelli: il livello di un progetto non cambia se poi si aggiungono file.
void findPlace(IrData& ir, const IrData::Place* known = nullptr);
// passaggio fra prime riflessioni e coda (ms dal diretto) dalla densita' degli echi (Abel e Huang, 2006)
double mixingTimeMs(const std::vector<float>& h, size_t onset, double fs);
// posizione del diretto e del passaggio nella risposta modellata, in ms (per l'indicatore del display)
struct IrMarks { double direct = 0, split = 0; };
IrMarks irMarks(const RevParams& p, const IrData& ir);
// Interpreta i canali di un file (report.json accanto, se c'e', per sorgenti e microfoni)
// channels: per i file a 4 canali, "auto" (dal nome) o una scelta di irChannelKeys(). ambisonic: le stanze della libreria
// escono in Ambisonics di 3o ordine (16 canali, AmbiX)
std::shared_ptr<IrData> loadIr(const std::string& wavPath, std::string& err, const std::string& channels = "auto", bool ambisonic = false);
std::shared_ptr<IrData> irFromChannels(std::vector<std::vector<float>> ch, double fs, int sources, int mics, const std::string& name);

struct RevMeters {
    double inPeakDb = -240, outPeakDb = -240, wetPeakDb = -240;
    double duckDb = 0;
    bool convActive = false;
};

class Algo;
class InputEq;
class Echo;
class Spectral;

class Reverb {
public:
    Reverb();
    ~Reverb();
    // fuori dal thread audio
    void prepare(double fs, const Layout& lay, int maxBlock);
    // nel thread audio, senza allocazioni
    void setParams(const RevParams& p);
    void reset();
    void process(float* const* ch, int n);   // sul posto, ch[0..channels-1]
    void setBypass(bool on) { bypass_ = on; }
    void setTempo(double bpm) { if (bpm > 20 && bpm < 999) bpm_ = bpm; }   // per l'eco a tempo
    int latency() const { return 0; }
    const Layout& layout() const { return lay_; }
    RevMeters meters() const { return m_; }

    // ---- convolutore (fuori dal thread audio): serve per IR, NON-LIN e REVERSE
    // true se con questi parametri serve una risposta per il convolutore, e quale (chiave per sapere se ricostruire)
    static bool needsConvolver(const RevParams& p);
    static std::string buildKey(const RevParams& p, const IrData* ir, double fs, const Layout& lay);
    // costruisce il convolutore (puo' durare qualche centinaio di ms); nullptr se non serve
    static std::unique_ptr<Convolver> build(const RevParams& p, const IrData* ir, double fs, const Layout& lay, bool threaded);
    // la risposta modellata (per il disegno e per le prove): [ingresso][uscita]
    static std::vector<std::vector<std::vector<float>>> shapedIr(const RevParams& p, const IrData* ir, double fs, const Layout& lay);
    // consegna al thread audio (false: ne sta gia' arrivando uno, riprovare)
    bool offer(std::unique_ptr<Convolver> c);
    // render offline: sostituisce quello in attesa, se c'e' (solo dal thread che chiama process)
    void replacePending(std::unique_ptr<Convolver> c);
    bool canSwap() const { return !old_ && retired_.load() == nullptr; }   // process puo' prendere subito un convolutore nuovo
    void dropConvolver();                    // il thread audio sfuma via quello attuale
    void collect();                          // libera quelli dismessi (fuori dal thread audio)
    bool convolverPending() const { return pending_.load() != nullptr; }

private:
    void design();
    void settle();      // niente ancora suonato: i parametri nuovi valgono subito, senza dissolvenze
    Layout lay_;
    RevParams p_;
    double fs_ = 48000;
    int maxBlock_ = 512;
    std::unique_ptr<Algo> algo_;
    // convolutore: attuale, in arrivo, in uscita (dissolvenza), dismesso
    Convolver* cur_ = nullptr;
    Convolver* old_ = nullptr;
    std::atomic<Convolver*> pending_{nullptr};
    std::atomic<Convolver*> retired_{nullptr};
    std::atomic<bool> dropReq_{false};
    int fadePos_ = 0, fadeLen_ = 2048, xIn_ = 1440, xHold_ = 12000;
    long long processed_ = 0;            // campioni dal prepare (al primo blocco il convolutore entra senza dissolvenza)
    int runEng_ = 0, runType_ = 0;       // motore e tipo che suonano (cambiano solo a uscita muta)
    double blendCur_ = 0.5;   // BLEND di HYBRID, scivola per campione
    double routeCur_ = 0;     // percorso di HYBRID: 0 parallelo, 1 serie (in dissolvenza)
    // lavoro
    std::vector<std::vector<float>> dry_, feed_, wet_, wet2_, convIn_, hyb_, rampIn_, grp_;
    std::vector<float*> pFeed_, pWet_, pWet2_, pConvIn_, pHyb_, pRampIn_, pGrp_;
    // moduli
    std::unique_ptr<InputEq> eq_;
    std::unique_ptr<Echo> echo_;
    std::unique_ptr<Spectral> spec_;
    std::vector<std::vector<float>> fx_, fx2_;
    std::vector<float*> pFx_, pFx2_, pTmp_;
    double bpm_ = 120;
    int nFx_ = 0;
    std::vector<std::pair<int, int>> feedPairs_;   // coppie fra i canali che alimentano lo spazio (eco Ping-Pong)
    // uscita
    struct Out;
    std::unique_ptr<Out> out_;
    bool bypass_ = false, retune_ = false, prepared_ = false;
    RevMeters m_;
};

// Render offline (per la riga di comando e le prove): ch modificati sul posto; il convolutore e' costruito subito
void renderReverb(std::vector<std::vector<float>>& ch, double fs, const RevParams& p, const Layout& lay,
                  const IrData* ir = nullptr, int block = 512, double bpm = 120);

}  // namespace navata
