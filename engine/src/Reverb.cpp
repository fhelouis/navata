// FCP NAVATA - il riverbero (vedi Reverb.h)
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Reverb.h"
#include "navata/Library.h"
#include "navata/Effects.h"
#include "navata/Fft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <sstream>

#include "navata/Acoustics.h"
#include "navata/Json.h"
#include "navata/Measure.h"
#include "navata/Platform.h"
#include "navata/Wav.h"

namespace navata {

namespace {
constexpr double kPi = 3.14159265358979323846;
inline double dbLin(double db) { return db <= -59.9 ? 0.0 : std::pow(10.0, db / 20.0); }
inline double clampd(double v, double a, double b) { return std::min(b, std::max(a, v)); }
inline double coefMs(double ms, double fs) { return ms <= 0 ? 0.0 : std::exp(-1000.0 / (ms * fs)); }
inline int hsign(int r, int i) { return (__builtin_popcount(unsigned(r & i)) & 1) ? -1 : 1; }

// Due poli in cascata (meta' tempo ciascuno): la curva parte e arriva senza spigoli, un salto di livello non
// lascia un click nemmeno su un seno puro
struct Smooth {
    double cur = 0, mid = 0, tgt = 0, k = 0;
    void time(double ms, double fs) { k = coefMs(ms * 0.5, fs); }
    inline double next() { mid = tgt + k * (mid - tgt); cur = mid + k * (cur - mid); return cur; }
    void snap() { cur = mid = tgt; }
};

struct Bq {  // biquad RBJ
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void norm(double B0, double B1, double B2, double A0, double A1, double A2) { b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; }
    void lp(double fs, double f, double q = 0.7071) {
        f = std::min(f, 0.49 * fs);
        const double w = 2 * kPi * f / fs, c = std::cos(w), al = std::sin(w) / (2 * q);
        norm((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void hp(double fs, double f, double q = 0.7071) {
        const double w = 2 * kPi * f / fs, c = std::cos(w), al = std::sin(w) / (2 * q);
        norm((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void ident() { b0 = 1; b1 = b2 = a1 = a2 = 0; }
    inline double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void clear() { z1 = z2 = 0; }
};

// Linea di ritardo con lettura frazionaria
// clear() non scrive la memoria (a 192 kHz e 16 canali sono decine di MB, troppi per un blocco audio): conta i campioni
// scritti da allora (fresh), e quello che e' piu' vecchio si legge come zero
struct Line {
    std::vector<float> b;
    unsigned mask = 0, w = 0, fresh = 0;
    void alloc(size_t need) { size_t n = 16; while (n < need + 4) n <<= 1; b.assign(n, 0.f); mask = unsigned(n - 1); w = 0; fresh = mask + 1; }
    void clear() { fresh = 0; }
    inline void push(float x) { b[w & mask] = x; ++w; if (fresh <= mask) ++fresh; }
    inline float tap(unsigned d) const { return d > fresh ? 0.f : b[(w - d) & mask]; }  // d >= 1: d campioni fa (1 = l'ultimo scritto)
    inline float frac(double d) const {
        const unsigned i = unsigned(d);
        const float f = float(d - double(i));
        const float a = i > fresh ? 0.f : b[(w - i) & mask], c = i + 1 > fresh ? 0.f : b[(w - i - 1) & mask];
        return a + f * (c - a);
    }
};

// Passa-tutto di Schroeder
struct Allpass {
    Line l;
    unsigned d = 1;   // obiettivi: chi cambia Size o Diffusion scrive qui
    float g = 0;
    double dc = -1;   // ritardo e guadagno correnti: scivolano verso d e g (~10 ms), niente salti nella coda
    float gc = 0;
    void snap() { dc = double(d); gc = g; }
    inline float run(float x) {
        if (dc < 0) snap();
        if (gc != g) { gc += 0.002f * (g - gc); if (std::fabs(g - gc) < 1e-6f) gc = g; }
        float z;
        if (dc != double(d)) {
            dc += 0.002 * (double(d) - dc);
            if (std::fabs(double(d) - dc) < 0.002) dc = double(d);
            z = l.frac(std::max(1.0, dc));
        } else z = l.tap(d);
        const float v = x + gc * z;
        l.push(v);
        return z - gc * v;
    }
};

bool isPrime(int n) {
    if (n < 2) return false;
    for (int k = 2; k * k <= n; ++k) if (n % k == 0) return false;
    return true;
}

// ---------------------------------------------------------------- voci dei tipi (originali NAVATA)
struct Voice {
    double dMin, dMax;      // ms, linee della FDN a Size 50 %
    double erStart, erEnd;  // ms, finestra delle riflessioni iniziali
    int erCount;
    double erGain;          // livello delle riflessioni rispetto alla coda
    double diff[4];         // ms, passa-tutto d'ingresso
    double diffMax;         // coefficiente massimo di diffusione
    double trebleBase;      // T60 alti / T60 medi
    double bassBase;        // T60 bassi / T60 medi
    double modHz, modMs;    // modulazione a Chorus 100 %
    double lateCal;         // taratura del livello della coda
};
const Voice kVoices[kNumTypes] = {
    // Hall: sala da concerto, densa e morbida
    {28, 92, 8, 90, 24, 0.55, {4.7, 3.6, 12.7, 9.3}, 0.75, 0.50, 1.20, 0.70, 0.90, 1.35},
    // Plate: lastra, attacco immediato e denso, brillante, senza riflessioni
    {9, 38, 0, 0, 0, 0.0, {1.3, 2.1, 3.7, 5.9}, 0.82, 0.80, 0.90, 1.10, 0.50, 0.85},
    // Room: stanza, riflessioni forti e vicine
    {10, 34, 3, 45, 18, 0.85, {2.3, 1.7, 5.1, 3.9}, 0.70, 0.55, 1.10, 0.50, 0.35, 0.86},
    // Chamber: camera d'eco, chiara e piena
    {15, 52, 4, 60, 20, 0.70, {3.1, 2.3, 7.9, 5.7}, 0.75, 0.70, 1.00, 0.45, 0.40, 0.97},
    // Church: navata in pietra, riflessioni lontane, bassi lunghi
    {45, 150, 15, 180, 30, 0.45, {6.1, 4.3, 17.3, 12.1}, 0.70, 0.45, 1.35, 0.30, 0.70, 1.20},
    // Ambience: solo spazio intorno al suono, coda corta
    {5, 19, 2, 35, 22, 1.10, {1.9, 1.3, 3.7, 2.9}, 0.60, 0.50, 1.00, 0.40, 0.20, 1.00},
    // Spring: molle (algoritmo a parte)
    {9, 38, 0, 0, 0, 0.0, {1.1, 1.7, 2.3, 3.1}, 0.50, 0.70, 1.00, 0.30, 0.10, 1.0},
    // Non-Lin: cancello (risposta generata)
    {12, 40, 0, 0, 0, 0.0, {1.3, 2.1, 3.7, 5.9}, 0.70, 0.80, 1.00, 0.50, 0.20, 1.0},
    // Reverse
    {12, 40, 0, 0, 0, 0.0, {1.3, 2.1, 3.7, 5.9}, 0.70, 0.80, 1.00, 0.50, 0.20, 1.0},
};
// Carattere delle macchine, tarato su misure di risposte all'impulso (EDT, T30 per banda, banda passante,
// tempo del picco, densita' di eco). Moltiplicatori sui tipi: 1 = nessun cambiamento.
struct Machine {
    const char* name;
    double hf, lf;        // T60 alti e bassi rispetto al tipo
    double onsetMs;       // ritardo proprio della macchina (si somma al pre-delay)
    double build;         // attacco minimo (0..1): quanto la coda cresce prima del picco
    double diff, er;      // diffusione d'ingresso (meno = piu' granulosa), livello delle riflessioni
    double modBase, modMs, modHz;  // modulazione sempre presente (0..1 come Chorus), moltiplicatori di profondita' e velocita'
    double bwHz;          // banda passante dell'uscita (0 = piena)
    int bits;             // grana della conversione (0 = nessuna)
    double tScale;        // scala dei tempi della parte iniziale (riflessioni, diffusione, crescita): meno = picco prima
    double erLead;        // anticipo della prima riflessione (1 = come il tipo, meno = parte prima, la fine resta)
};
const Machine kMachines[kNumMachines] = {
#include "Machines.inc"
};
inline const Machine& machineOf(const RevParams& p) { return kMachines[std::max(0, std::min(kNumMachines - 1, int(p[rMachine])))]; }
// HYBRID: livello dell'algoritmo rispetto alla stanza. L'impulso e' normalizzato sull'energia, l'algoritmo cresce col
// decadimento: +2 dB pareggiano stanza e algoritmo attorno ai 2 s (misura sulle stanze della libreria, BLEND 0 e 100,
// con gli impulsi normalizzati sull'intensita' percepita).
constexpr double kHybridAlgoGain = 1.27;
// Quanto pesa all'orecchio un impulso rispetto alla sua energia piatta: musica (rumore rosa, -3 dB/ottava) ascoltata
// con la pesatura K (ITU-R BS.1770: passa-alto a 38 Hz, +4 dB sopra 1,5 kHz). Misurato sui primi 2^18 campioni.
// kLoudRef: il valore di una stanza tipica, cosi' il livello medio della libreria non cambia.
constexpr double kLoudRef = 7.49e-4;
double loudRatio(const std::vector<float>& h, double fs) {
    const size_t len = std::min<size_t>(h.size(), size_t(1) << 18);
    if (len < 8) return kLoudRef;
    const size_t n = nextPow2(std::max<size_t>(len, 4096));
    const auto X = spectrum(h.data(), len, n);
    double e = 0, ew = 0;
    for (size_t k = 1; k <= n / 2; ++k) {
        const double f = double(k) * fs / double(n);
        const double p = std::norm(X[k]);
        const double f2 = f * f, fc = 38.1, hp = f2 * f2 / ((fc * fc - f2) * (fc * fc - f2) + f2 * fc * fc / 0.25);
        const double r = f2 / (1500.0 * 1500.0), sh = (1 + r * 2.512) / (1 + r);
        e += p; ew += p * hp * sh * (1000.0 / std::max(f, 20.0)) / 1000.0;
    }
    return e > 1e-30 ? ew / e : kLoudRef;
}
inline double sizeScale(double sizePct) { return 0.45 + 1.1 * clampd(sizePct, 0, 100) / 100.0; }
}  // namespace

// ---------------------------------------------------------------- parametri
static const RevParamInfo kInfo[kNumRevParams] = {
    {"active", "Active", 0, 1, 1, "", 2, false},
    {"engine", "Engine", 0, 2, 0, "", 3, false},           // Algo, IR, Hybrid
    {"type", "Type", 0, 8, 0, "", 9, false},               // Hall ... Reverse
    {"era", "Era", 0, 2, 0, "", 3, false},                 // Clean, Vintage, Lo-Fi
    {"decay", "Decay", 0.1, 30, 2.2, "s", 0, true},        // T60 dei medi (Non-Lin, Reverse: durata)
    {"preDelay", "Pre-Delay", 0, 500, 12, "ms", 0, false},
    {"size", "Size", 0, 100, 50, "%", 0, false},
    {"attack", "Attack", 0, 100, 0, "%", 0, false},
    {"diffusion", "Diffusion", 0, 100, 80, "%", 0, false},
    {"bass", "Bass", 0.25, 4, 1, "x", 0, true},            // T60 dei bassi rispetto al tipo (IR: rispetto alla misura)
    {"treble", "Treble", 0.1, 2, 1, "x", 0, true},         // T60 degli alti rispetto al tipo (IR: rispetto alla misura)
    {"chorus", "Chorus", 0, 100, 20, "%", 0, false},
    {"early", "Early", -60, 6, 0, "dB", 0, false},
    {"late", "Late", -60, 6, 0, "dB", 0, false},
    {"width", "Width", 0, 200, 100, "%", 0, false},
    {"lowCut", "Low Cut", 20, 1000, 20, "Hz", 0, true},
    {"highCut", "High Cut", 1000, 20000, 20000, "Hz", 0, true},
    {"duck", "Duck", 0, 24, 0, "dB", 0, false},
    {"freeze", "Freeze", 0, 1, 0, "", 2, false},
    {"irDecay", "IR Decay", 0.25, 2, 1, "x", 0, true},
    {"irLength", "IR Length", 5, 100, 100, "%", 0, false},
    {"mix", "Mix", 0, 100, 30, "%", 0, false},
    {"output", "Output", -24, 12, 0, "dB", 0, false},
    // INPUT EQ
    {"eqLowFreq", "EQ Low Freq", 20, 1000, 150, "Hz", 0, true},
    {"eqLowGain", "EQ Low Gain", -18, 18, 0, "dB", 0, false},
    {"eqMidFreq", "EQ Mid Freq", 100, 10000, 1000, "Hz", 0, true},
    {"eqMidGain", "EQ Mid Gain", -18, 18, 0, "dB", 0, false},
    {"eqMidQ", "EQ Mid Q", 0.3, 6, 1, "", 0, true},
    {"eqHighFreq", "EQ High Freq", 1000, 18000, 6000, "Hz", 0, true},
    {"eqHighGain", "EQ High Gain", -18, 18, 0, "dB", 0, false},
    // ECHO
    {"echoOn", "Echo", 0, 1, 0, "", 2, false},
    {"echoRoute", "Echo Route", 0, 2, 0, "", 3, false},          // Parallel, Into Reverb, After Reverb
    {"echoMode", "Echo Mode", 0, 2, 0, "", 3, false},            // Normal, Ping-Pong, Wide
    {"echoTime", "Echo Time", 10, 2000, 375, "ms", 0, true},
    {"echoSync", "Echo Sync", 0, 1, 0, "", 2, false},
    {"echoNote", "Echo Note", 0, 14, 5, "", 15, false},          // 1/32 ... 2/1 (1/8)
    {"echoFeedback", "Echo Feedback", 0, 110, 35, "%", 0, false},
    {"echoLowCut", "Echo Low Cut", 20, 2000, 100, "Hz", 0, true},
    {"echoHighCut", "Echo High Cut", 500, 20000, 7000, "Hz", 0, true},
    {"echoMod", "Echo Mod", 0, 100, 10, "%", 0, false},
    {"echoDrive", "Echo Drive", 0, 100, 15, "%", 0, false},
    {"echoDuck", "Echo Duck", 0, 24, 0, "dB", 0, false},
    {"echoLevel", "Echo Level", -60, 6, -6, "dB", 0, false},
    // SPECTRAL
    {"specOn", "Spectral", 0, 1, 0, "", 2, false},
    {"specPos", "Spec Pos", 0, 1, 1, "", 2, false},     // Before Reverb, After Reverb
    {"specFreeze", "Spec Freeze", 0, 1, 0, "", 2, false},
    {"specTime", "Spec Time", 0, 1500, 250, "ms", 0, false},
    {"specTilt", "Spec Tilt", -100, 100, 0, "%", 0, false},
    {"specSpray", "Spec Spray", 0, 100, 0, "%", 0, false},
    {"specFeedback", "Spec Fdbk", 0, 95, 30, "%", 0, false},
    {"specBlur", "Spec Blur", 0, 100, 0, "%", 0, false},
    {"specShift", "Spec Shift", -24, 24, 0, "st", 0, false},
    {"specLevel", "Spec Level", -60, 6, -6, "dB", 0, false},
    // MACHINE
    {"machine", "Machine", 0, kNumMachines - 1, 0, "", kNumMachines, false},
    // IR e HYBRID
    {"route", "Hybrid Route", 0, 1, 0, "", 2, false},              // Parallel, Serial (la stanza dentro l'algoritmo)
    {"blend", "Hybrid Blend", 0, 100, 50, "%", 0, false},           // 0 solo stanza, 100 solo algoritmo
    {"irSize", "IR Size", 50, 200, 100, "%", 0, true},              // stiramento dell'impulso (come un nastro piu' lento)
    {"irReverse", "IR Reverse", 0, 1, 0, "", 2, false},
    // dalla 1.1: i valori predefiniti sono il comportamento della 1.0
    {"irLevel", "IR Level", 0, 2, 0, "", 3, false},                 // Auto, Place, As Measured
    {"irParts", "IR Parts", 0, 1, 0, "", 2, false},                 // Classic (diretto in Early, 70-90 ms), Split
    {"irDirect", "IR Direct", -60, 6, 0, "dB", 0, false},
    {"irSplit", "IR Split", -100, 100, 0, "ms", 0, false},          // spostamento del passaggio stimato
    {"irEarlyDelay", "IR Early Delay", 0, 200, 0, "ms", 0, false},
    {"irTailDelay", "IR Tail Delay", 0, 200, 0, "ms", 0, false},
    {"erDir", "Ambi Reflections", 0, 1, 0, "", 2, false},           // Diffuse, Directional
};
static_assert(sizeof(kInfo) / sizeof(kInfo[0]) == kNumRevParams, "tabella dei parametri");
const RevParamInfo& revParamInfo(int i) { return kInfo[std::max(0, std::min(kNumRevParams - 1, i))]; }
int revParamIndex(const std::string& id) {
    for (int i = 0; i < kNumRevParams; ++i) if (id == kInfo[i].id) return i;
    return -1;
}
const char* typeName(int t) {
    static const char* n[kNumTypes] = {"Hall", "Plate", "Room", "Chamber", "Church", "Ambience", "Spring", "Non-Lin", "Reverse"};
    return n[std::max(0, std::min(kNumTypes - 1, t))];
}
const char* revSwitchLabel(int i, int v) {
    if (i == rType) return typeName(v);
    if (i == rEngine) { static const char* e[3] = {"Algo", "IR", "Hybrid"}; return e[std::max(0, std::min(2, v))]; }
    if (i == rRoute) return v ? "Serial" : "Parallel";
    if (i == rEra) { static const char* e[3] = {"Clean", "Vintage", "Lo-Fi"}; return e[std::max(0, std::min(2, v))]; }
    if (i == rEchoRoute) { static const char* e[3] = {"Parallel", "Into Reverb", "After Reverb"}; return e[std::max(0, std::min(2, v))]; }
    if (i == rEchoMode) { static const char* e[3] = {"Normal", "Ping-Pong", "Wide"}; return e[std::max(0, std::min(2, v))]; }
    if (i == rEchoNote) return echoNoteName(v);
    if (i == rSpecPos) return v ? "After Reverb" : "Before Reverb";
    if (i == rMachine) return machineName(v);
    if (i == rIrLevel) { static const char* e[3] = {"Auto", "Place", "As Measured"}; return e[std::max(0, std::min(2, v))]; }
    if (i == rIrParts) return v ? "Split" : "Classic";
    if (i == rErDir) return v ? "Directional" : "Diffuse";
    return v ? "On" : "Off";
}
const char* machineName(int m) { return kMachines[std::max(0, std::min(kNumMachines - 1, m))].name; }
RevParams::RevParams() { for (int i = 0; i < kNumRevParams; ++i) v[i] = kInfo[i].def; }
bool RevParams::set(const std::string& id, double value) {
    const int i = revParamIndex(id);
    if (i < 0) return false;
    v[i] = clampd(value, kInfo[i].min, kInfo[i].max);
    if (kInfo[i].steps > 1) v[i] = std::round(v[i]);
    return true;
}

// ---------------------------------------------------------------- formati
static Layout makeLayout(const std::string& key, int n) {
    Layout l;
    l.channels = n;
    l.wetGain.assign(size_t(std::max(1, n)), 1.0);
    auto allFeeds = [&] { l.feeds.clear(); for (int i = 0; i < n; ++i) if (l.wetGain[size_t(i)] > 0 || i != 3) l.feeds.push_back(i); };
    auto consecutivePairs = [&] { for (int i = 0; i + 1 < n; i += 2) l.pairs.push_back({i, i + 1}); };
    if (key == "mono" && n == 1) { l.fmt = Fmt::Mono; l.key = "mono"; l.feeds = {0}; return l; }
    if (key == "stereo" && n == 2) { l.fmt = Fmt::Stereo; l.key = "stereo"; l.feeds = {0, 1}; l.pairs = {{0, 1}}; return l; }
    if (key == "quad" && n == 4) { l.fmt = Fmt::Quad; l.key = "quad"; l.feeds = {0, 1, 2, 3}; l.pairs = {{0, 1}, {2, 3}}; return l; }
    if ((key == "5.1" && n == 6) || (key == "7.1" && n == 8) || (key == "7.1.4" && n == 12)) {
        l.fmt = n == 6 ? Fmt::S51 : n == 8 ? Fmt::S71 : Fmt::S714;
        l.key = n == 6 ? "5.1" : n == 8 ? "7.1" : "7.1.4";
        l.wetGain[3] = 0.0;  // LFE
        l.feeds.clear();
        for (int i = 0; i < n; ++i) if (i != 3) l.feeds.push_back(i);
        l.pairs = {{0, 1}, {4, 5}};
        if (n >= 8) l.pairs.push_back({6, 7});
        if (n == 12) { l.pairs.push_back({8, 9}); l.pairs.push_back({10, 11}); }
        return l;
    }
    if (key == "octo" && n == 8) { l.fmt = Fmt::Octo; l.key = "octo"; for (int i = 0; i < n; ++i) l.feeds.push_back(i); consecutivePairs(); return l; }
    if ((key == "ambi1" && n == 4) || (key == "ambi2" && n == 9) || (key == "ambi3" && n == 16)) {
        l.fmt = n == 4 ? Fmt::Ambi1 : n == 9 ? Fmt::Ambi2 : Fmt::Ambi3;
        l.key = n == 4 ? "ambi1" : n == 9 ? "ambi2" : "ambi3";
        for (int k = 0; k < n; ++k) { const int ord = int(std::floor(std::sqrt(double(k)) + 1e-9)); l.wetGain[size_t(k)] = 1.0 / std::sqrt(2.0 * ord + 1.0); }
        l.feeds = {0};  // il riverbero ascolta solo W
        return l;
    }
    l.fmt = Fmt::Discrete; l.key = "discrete";
    (void)allFeeds;
    for (int i = 0; i < n; ++i) l.feeds.push_back(i);
    consecutivePairs();
    return l;
}
Layout layoutFor(int n) {
    switch (n) {
        case 1: return makeLayout("mono", 1);
        case 2: return makeLayout("stereo", 2);
        case 4: return makeLayout("quad", 4);
        case 6: return makeLayout("5.1", 6);
        case 8: return makeLayout("7.1", 8);
        case 9: return makeLayout("ambi2", 9);
        case 12: return makeLayout("7.1.4", 12);
        case 16: return makeLayout("ambi3", 16);
        default: return makeLayout("discrete", n);
    }
}
Layout layoutFromKey(const std::string& key, int n) {
    Layout l = makeLayout(key, n);
    if (l.fmt == Fmt::Discrete && key != "discrete") return layoutFor(n);
    return l;
}
std::vector<std::string> layoutKeys(int n) {
    std::vector<std::string> k;
    static const std::pair<const char*, int> all[] = {{"mono", 1}, {"stereo", 2}, {"quad", 4}, {"ambi1", 4}, {"5.1", 6}, {"7.1", 8},
                                                      {"octo", 8}, {"ambi2", 9}, {"7.1.4", 12}, {"ambi3", 16}};
    for (auto& a : all) if (a.second == n) k.push_back(a.first);
    k.push_back("discrete");
    return k;
}
const char* layoutName(const std::string& key) {
    static const std::pair<const char*, const char*> names[] = {
        {"mono", "Mono"}, {"stereo", "Stereo"}, {"quad", "Quad"}, {"ambi1", "Ambisonics 1st order (AmbiX)"},
        {"5.1", "5.1"}, {"7.1", "7.1"}, {"octo", "Octophony"}, {"ambi2", "Ambisonics 2nd order (AmbiX)"},
        {"7.1.4", "7.1.4 Atmos bed"}, {"ambi3", "Ambisonics 3rd order (AmbiX)"}, {"discrete", "Discrete / WFS"}};
    for (auto& n : names) if (key == n.first) return n.second;
    return "Discrete / WFS";
}

// ---------------------------------------------------------------- risposte caricate
std::shared_ptr<IrData> irFromChannels(std::vector<std::vector<float>> ch, double fs, int sources, int mics, const std::string& name) {
    auto ir = std::make_shared<IrData>();
    ir->ch = std::move(ch);
    ir->fs = fs;
    const int n = int(ir->ch.size());
    if (sources < 1 || mics < 1 || sources * mics != n) { sources = 1; mics = std::max(1, n); }
    ir->sources = sources; ir->mics = mics;
    ir->name = name;
    if (!ir->ch.empty() && !ir->ch[0].empty()) {
        const std::vector<float>& h = ir->ch[0];
        const size_t t0 = onsetIndex(h);
        auto bands = octaveSplit(h, fs);
        for (int b = 0; b < kBands && b < int(bands.size()); ++b) {
            Params pr = analyze(bands[size_t(b)], t0, fs);
            ir->rtBand[b] = pr.t30Valid ? pr.t30 : pr.t20Valid ? pr.t20 : pr.edtValid ? pr.edt : 0.0;
        }
        const double a = ir->rtBand[4], b = ir->rtBand[5];
        ir->rt = a > 0 && b > 0 ? 0.5 * (a + b) : std::max(a, b);
        if (ir->rt <= 0) { Params pr = analyze(h, t0, fs); ir->rt = pr.t30Valid ? pr.t30 : pr.t20 > 0 ? pr.t20 : pr.edt; }
        ir->mixMs = mixingTimeMs(h, t0, fs);
        size_t first = t0;
        for (const auto& c : ir->ch) if (!c.empty()) first = std::min(first, onsetIndex(c));
        ir->onsetMs = 1000.0 * double(first) / fs;
    }
    static std::atomic<unsigned long long> serial{0};
    ir->serial = ++serial;
    ir->fileChannels = n;
    return ir;
}

// Densita' degli echi normalizzata: in una finestra di 20 ms, la parte dei campioni oltre la deviazione standard divisa per
// quella di un rumore gaussiano (0,3173). Poche riflessioni: vicino a 0; coda diffusa: 1. Il passaggio e' il primo istante a 1.
double mixingTimeMs(const std::vector<float>& h, size_t onset, double fs) {
    const size_t win = size_t(0.02 * fs), hop = std::max<size_t>(1, size_t(0.001 * fs));
    double best = 0, bestT = 80;
    for (size_t t = onset; t + win < h.size() && t < onset + size_t(0.4 * fs); t += hop) {
        double e = 0;
        for (size_t i = 0; i < win; ++i) e += double(h[t + i]) * h[t + i];
        if (e <= 0) break;
        const float sd = float(std::sqrt(e / double(win)));
        size_t out = 0;
        for (size_t i = 0; i < win; ++i) if (std::fabs(h[t + i]) > sd) ++out;
        const double eta = double(out) / double(win) / 0.3173, ms = 1000.0 * (double(t - onset) + 0.5 * double(win)) / fs;
        if (eta >= 1.0) return std::max(10.0, std::min(250.0, ms));
        if (eta > best) { best = eta; bestT = ms; }
    }
    return best > 0.85 ? std::max(10.0, std::min(250.0, bestT)) : 80.0;   // mai diffusa: il valore classico
}

const std::vector<std::string>& irChannelKeys() {
    static const std::vector<std::string> k = {"auto", "ts", "ambix", "fuma", "quad"};
    return k;
}

IrMarks irMarks(const RevParams& p, const IrData& ir) {
    IrMarks m;
    const double sizeK = clampd(p[rIrSize], 50, 200) / 100.0;
    const int lv = int(p[rIrLevel]);
    m.direct = lv == lvMeasured ? ir.onsetMs * sizeK
             : lv == lvPlace && ir.place.count > 0 ? std::max(0.0, (ir.onsetMs + 1000.0 * (ir.place.lead - ir.place.start)) * sizeK) : 0.5;
    m.split = m.direct + (p[rIrParts] > 0.5 ? std::max(5.0, ir.mixMs * sizeK + clampd(p[rIrSplit], -100, 100)) : 80.0);
    return m;
}

// ---------------------------------------------------------------- luogo: livello e inizio comuni a tutte le posizioni
namespace {
struct FileMeta { bool ok = false; int nch = 0; double loud = 0, onset = 0, lead = 0, undoDb = 0; };
// report.json dell'app accanto al file: guadagno dato alla risposta e istante vero del primo campione
void readReport(const std::string& dir, double onset, double& lead, double& undoDb) {
    std::ifstream f(platform::fsPath(dir + "/report.json"));
    if (!f) return;
    std::stringstream ss; ss << f.rdbuf();
    JsonValue v; std::string e;
    if (!JsonValue::parse(ss.str(), v, e) || v.type != JsonValue::Object) return;
    undoDb = v.number("normGainDb", 0);
    double first = 1e9;
    if (const JsonValue* pr = v.get("pairs"); pr && pr->type == JsonValue::Array)
        for (const auto& q : pr->arr) first = std::min(first, q.number("delayMs", 1e9));
    // tempi assoluti solo se la misura ne ha uno (sweep suonato e registrato dalla stessa scheda): fino a mezzo secondo
    if (v.boolean("timeRef", true) && first >= 0 && first < 500) lead = std::max(0.0, first / 1000.0 - onset);
}
double fileLoudness(const std::vector<std::vector<float>>& ch, double fs) {   // media sui canali, riferita a 48 kHz
    double sum = 0, r0 = 1;
    for (size_t c = 0; c < ch.size(); ++c) {
        double e = 0;
        for (float x : ch[c]) e += double(x) * x;
        if (c == 0 || ch.size() <= 4) r0 = loudRatio(ch[c], fs) / kLoudRef;
        sum += e * r0;
    }
    return sum * fs / 48000.0 / double(std::max<size_t>(1, ch.size()));
}
FileMeta metaOf(const std::vector<std::vector<float>>& ch, double fs, const std::string& path, bool measured) {
    FileMeta m;
    size_t on = size_t(-1);
    for (const auto& c : ch) if (!c.empty()) on = std::min(on, onsetIndex(c));
    if (on == size_t(-1)) return m;
    m.ok = true; m.nch = int(ch.size()); m.onset = double(on) / fs; m.loud = fileLoudness(ch, fs);
    if (measured) { readReport(platform::dirOf(path), m.onset, m.lead, m.undoDb); m.loud *= std::pow(10.0, -m.undoDb / 10.0); }
    return m;
}
bool measuredName(const std::string& f) { return f == "ir.wav" || f == "ir-grezza.wav"; }
}  // namespace

void findPlace(IrData& ir, const IrData::Place* known) {
    if (ir.place.count > 0 || ir.ch.empty()) return;
    namespace fs = std::filesystem;
    if (ir.path.empty() || isLibraryPath(ir.path)) return;   // le stanze della libreria sono luoghi diversi: resta Auto
    const fs::path self = platform::fsPath(ir.path);
    std::error_code ec;
    const std::string base = self.filename().u8string();
    const bool measured = measuredName(base) && fs::exists(self.parent_path() / "report.json", ec);
    const FileMeta me = metaOf(ir.ch, ir.fs, ir.path, measured);
    if (!me.ok) return;
    IrData::Place pl;
    pl.lead = me.lead; pl.undoDb = me.undoDb;
    if (known && known->count > 0 && known->loud > 0) { pl.count = known->count; pl.loud = known->loud; pl.start = known->start; pl.ownDb = 10 * std::log10(std::max(1e-30, me.loud) / pl.loud); ir.place = pl; return; }
    std::vector<fs::path> files;
    if (measured) {   // app: luogo / posizione / ir.wav
        for (auto it = fs::directory_iterator(self.parent_path().parent_path(), ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (it->is_directory(ec) && fs::exists(it->path() / base, ec) && fs::exists(it->path() / "report.json", ec)) files.push_back(it->path() / base);
    } else {
        for (auto it = fs::directory_iterator(self.parent_path(), ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (it->is_regular_file(ec) && isAudioPath(it->path().filename().u8string())) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    if (files.size() > 256) files.resize(256);
    // letture gia' fatte (piu' istanze nello stesso progetto guardano lo stesso luogo)
    static std::mutex mx;
    static std::map<std::string, FileMeta> seen;
    pl.count = 1; pl.loud = me.loud; pl.start = me.lead + me.onset;
    for (const auto& f : files) {
        if (f == self) continue;
        const auto size = fs::file_size(f, ec);
        if (ec || size > (uintmax_t(1) << 30)) { ec.clear(); continue; }
        const auto when = fs::last_write_time(f, ec).time_since_epoch().count();
        const std::string path = f.u8string(), key = path + "|" + std::to_string(size) + "|" + std::to_string(static_cast<long long>(when));
        FileMeta m;
        bool have = false;
        { std::lock_guard<std::mutex> g(mx); auto it = seen.find(key); if (it != seen.end()) { m = it->second; have = true; } }
        if (!have) {
            WavData w; std::string e;
            if (readAudio(path, w, e) && !w.ch.empty() && w.frames() >= 16) m = metaOf(w.ch, w.sampleRate, path, measured);
            std::lock_guard<std::mutex> g(mx);
            seen[key] = m;
        }
        if (!m.ok || m.nch != me.nch) continue;   // stesso numero di canali: stessa matrice, stessa misura
        ++pl.count; pl.loud = std::max(pl.loud, m.loud); pl.start = std::min(pl.start, m.lead + m.onset);
    }
    pl.start = std::max(0.0, pl.start - 0.0005);
    pl.ownDb = 10 * std::log10(std::max(1e-30, me.loud) / std::max(1e-30, pl.loud));
    ir.place = pl;
}

std::shared_ptr<IrData> loadIr(const std::string& path, std::string& err, const std::string& channels, bool ambisonic) {
    if (isLibraryPath(path)) return libraryIr(path, err, ambisonic);   // stanze della libreria NAVATA: calcolate, non lette
    WavData w;
    if (!readAudio(path, w, err)) return nullptr;
    if (w.ch.empty() || w.frames() < 16) { err = "empty"; return nullptr; }
    int S = 1, M = int(w.ch.size());
    // report.json di MISURA nella stessa cartella: sorgenti e microfoni
    const size_t sl = path.find_last_of("/\\");
    const std::string dir = sl == std::string::npos ? std::string(".") : path.substr(0, sl);
    std::string base = sl == std::string::npos ? path : path.substr(sl + 1);
    {
        std::ifstream f(dir + "/report.json");
        if (f) {
            std::stringstream ss; ss << f.rdbuf();
            JsonValue v; std::string e2;
            if (JsonValue::parse(ss.str(), v, e2) && v.type == JsonValue::Object) {
                const int s = int(v.number("sources", 0)), m = int(v.number("mics", 0));
                if (s > 0 && m > 0 && s * m == int(w.ch.size())) { S = s; M = m; }
            }
        }
    }
    std::string routing;
    const bool four = S == 1 && M == 4;
    const bool chosen = four && channels != "auto" && std::find(irChannelKeys().begin(), irChannelKeys().end(), channels) != irChannelKeys().end();
    if (chosen) {   // scelta esplicita: vale quella, qualunque sia il nome
        routing = channels;
        if (routing == "ts") { S = 2; M = 2; }
        else if (routing == "fuma") {   // W X Y Z (W a -3 dB) -> AmbiX W Y Z X
            for (auto& x : w.ch[0]) x *= 1.41421356f;
            std::vector<float> x = std::move(w.ch[1]);
            w.ch[1] = std::move(w.ch[2]); w.ch[2] = std::move(w.ch[3]); w.ch[3] = std::move(x);
        }
    } else if (four) {  // 4 canali senza report: true stereo (LL LR RL RR), salvo file ambisonici
        std::string lb = base;
        for (auto& c : lb) c = char(std::tolower((unsigned char)c));
        const bool ambi = lb.find("ambi") != std::string::npos || lb.find("foa") != std::string::npos || lb.find("bformat") != std::string::npos ||
                          lb.find("b-format") != std::string::npos || lb.find("quad") != std::string::npos;
        if (!ambi) { S = 2; M = 2; }
        routing = !ambi ? "ts" : lb.find("quad") != std::string::npos ? "quad" : "ambix";
    }
    std::string name = base;
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) name = name.substr(0, dot);
    if (name == "ir" || name == "ir-grezza") {  // misure di NAVATA: il nome e' la cartella (luogo / posizione)
        const size_t s2 = dir.find_last_of("/\\");
        const std::string pos = s2 == std::string::npos ? dir : dir.substr(s2 + 1);
        const std::string up = s2 == std::string::npos ? std::string() : dir.substr(0, s2);
        const size_t s3 = up.find_last_of("/\\");
        const std::string place = s3 == std::string::npos ? up : up.substr(s3 + 1);
        name = place.empty() ? pos : place + " - " + pos;
    }
    auto ir = irFromChannels(std::move(w.ch), w.sampleRate, S, M, name);
    ir->path = path;
    ir->routing = routing;
    ir->routingChosen = chosen;
    return ir;
}

// ---------------------------------------------------------------- algoritmi
class Algo {
public:
    static constexpr int L = 16;

    void prepare(double fs, int nIn, int nOut, const std::vector<double>& wetGain, bool ambi) {
        ambi_ = ambi; erDir_ = false;
        if (ambi) roomShape();   // calcolata qui una volta sola, non nel thread audio
        fs_ = fs; nIn_ = std::max(1, nIn); nOut_ = std::max(1, nOut);
        inRampLen_ = std::max(1, int(0.03 * fs)); inRamp_ = inRampLen_;
        smK_ = 1.0 - std::exp(-1.0 / (0.02 * fs));
        wetGain_ = wetGain;
        wetGain_.resize(size_t(nOut_), 1.0);
        const size_t maxLine = size_t(0.30 * fs) + 256;
        for (auto& l : line_) l.alloc(maxLine);
        diff_.assign(size_t(nIn_), {});
        for (auto& d : diff_) for (auto& a : d) a.l.alloc(size_t(0.06 * fs) + 8);
        bloom_.assign(size_t(nIn_), {});
        for (auto& d : bloom_) for (auto& a : d) a.l.alloc(size_t(0.32 * fs) + 8);
        spread_.assign(size_t(nIn_), {});
        for (auto& l : spread_) l.alloc(size_t(0.42 * fs) + 8);
        er_.alloc(size_t(0.30 * fs) + 8);
        erTaps_.assign(size_t(nOut_), {});
        erOld_.assign(size_t(nOut_), {});
        for (auto& t : erTaps_) t.reserve(kMaxTaps);
        for (auto& t : erOld_) t.reserve(kMaxTaps);
        erLp_.assign(size_t(nOut_), 0.0);
        springs_[0].prepare(fs); springs_[1].prepare(fs);
        // segni: uscita m legge la riga (m+1) di Hadamard, ingresso c scrive sulla riga (8+3c)
        for (int m = 0; m < 16; ++m)
            for (int i = 0; i < L; ++i) outSign_[m][i] = float(hsign((m + 1) % 16, i)) * 0.25f;
        for (int c = 0; c < 16; ++c)
            for (int i = 0; i < L; ++i) inSign_[c][i] = float(hsign((8 + 3 * c) % 16 == 0 ? 5 : (8 + 3 * c) % 16, i)) * 0.25f;
        for (int i = 0; i < L; ++i) {
            const double ph = 2 * kPi * i / L;
            rotC_[i] = std::cos(ph); rotS_[i] = std::sin(ph);
        }
        type_ = -1;
        machine_ = -1;
        sizeTgt_ = -1;
    }

    void clear() {
        for (auto& l : line_) l.clear();
        for (auto& d : diff_) for (auto& a : d) a.l.clear();
        for (auto& d : bloom_) for (auto& a : d) a.l.clear();
        for (auto& l : spread_) l.clear();
        bloomRamp_ = spreadRamp_ = 0;
        er_.clear();
        for (int i = 0; i < L; ++i) { lowS_[i] = hiS_[i] = 0; }
        std::fill(erLp_.begin(), erLp_.end(), 0.0);
        springs_[0].clear(); springs_[1].clear();
        erXf_ = 0;
    }
    // dopo un cambio di tipo (linee vuote mentre suona): l'ingresso rientra in dissolvenza, un suono gia' in corso
    // non deve entrare di colpo nelle linee (ogni presa farebbe un click)
    void rampIn() { inRamp_ = 0; }

    // nuovi parametri (senza allocazioni). Cambio di tipo: buffer azzerati (la dissolvenza la fa Reverb)
    void update(const RevParams& p, bool snapDelays) {
        const int t = int(p[rType]);
        const Voice& v = kVoices[t];
        const Machine& mc = machineOf(p);
        const double s = sizeScale(p[rSize]);
        const bool typeChanged = t != type_ || int(p[rMachine]) != machine_;
        type_ = t;
        machine_ = int(p[rMachine]);
        // linee: distribuite in modo logaritmico, numeri primi, tutti diversi
        const bool dir = ambi_ && p[rErDir] > 0.5, dirChanged = dir != erDir_;
        erDir_ = dir;
        if (typeChanged || std::fabs(s - sizeTgt_) > 1e-9 || snapDelays || dirChanged) {
            sizeTgt_ = s;
            int prev = 0;
            for (int i = 0; i < L; ++i) {
                const double ms = v.dMin * s * std::pow(v.dMax / v.dMin, double(i) / (L - 1));
                int d = std::max(prev + 2, int(ms * fs_ / 1000.0));
                while (!isPrime(d)) ++d;
                prev = d;
                dTgt_[i] = double(d);
                if (typeChanged || snapDelays) { dCur_[i] = dTgt_[i]; dVel_[i] = 0; }
            }
            // riflessioni iniziali: tempi e guadagni per ogni uscita. Cambio di Size mentre suona: le prese di prima
            // restano per 30 ms in dissolvenza incrociata con le nuove
            if (!(typeChanged || snapDelays)) { for (int m = 0; m < nOut_; ++m) erOld_[size_t(m)] = erTaps_[size_t(m)]; erXfLen_ = std::max(1, int(0.03 * fs_)); erXf_ = erXfLen_; }
            else erXf_ = 0;
            if (dir) directionalTaps(v, mc, s);
            else for (int m = 0; m < nOut_; ++m) {
                auto& taps = erTaps_[size_t(m)];
                taps.clear();
                if (v.erCount <= 0) continue;
                std::mt19937 rng(unsigned(1000 + t * 131 + m * 17));
                std::uniform_real_distribution<double> u(0, 1);
                double e = 0;
                for (int k = 0; k < v.erCount && k < kMaxTaps; ++k) {
                    const double st = v.erStart * mc.erLead;
                    const double tm = std::min(290.0, (st + (v.erEnd - st) * std::sqrt(u(rng))) * s * mc.tScale);
                    const unsigned d = std::max(1u, unsigned(tm * fs_ / 1000.0));
                    const double g = (u(rng) < 0.5 ? -1 : 1) * std::pow((st * s + 2.0) / (tm + 2.0), 0.9) * (0.55 + 0.45 * u(rng));
                    taps.push_back({d, float(g)});
                    e += g * g;
                }
                const double norm = v.erGain * mc.er / std::sqrt(std::max(1e-9, e));
                for (auto& tp : taps) tp.g = float(tp.g * norm);
            }
            // diffusione
            for (auto& d : diff_)
                for (int k = 0; k < 4; ++k) d[size_t(k)].d = std::max(1u, unsigned(std::min(55.0, v.diff[k] * (0.7 + 0.6 * (s - 0.45) / 1.1) * mc.tScale) * fs_ / 1000.0));
            const double bl[3] = {31, 53, 89};
            for (auto& d : bloom_)
                for (int k = 0; k < 3; ++k) d[size_t(k)].d = std::max(1u, unsigned(std::min(310.0, bl[k] * s * mc.tScale) * fs_ / 1000.0));
            springs_[0].design(fs_, 37.0 * s, 0); springs_[1].design(fs_, 47.0 * s, 1);
            if (typeChanged || snapDelays) {
                for (auto& d : diff_) for (auto& a : d) a.snap();
                for (auto& d : bloom_) for (auto& a : d) a.snap();
                springs_[0].Dc = springs_[0].D; springs_[1].Dc = springs_[1].D;
            }
        }
        // diffusione e attack
        const float g = float(std::min(0.86, v.diffMax * mc.diff) * clampd(p[rDiffusion], 0, 100) / 100.0);
        for (auto& d : diff_) { d[0].g = g; d[1].g = g; d[2].g = g * 0.83f; d[3].g = g * 0.83f; }
        if (typeChanged || snapDelays) for (auto& d : diff_) for (auto& a : d) a.gc = a.g;
        attackT_ = std::max(std::min(0.4, mc.build), clampd(p[rAttack], 0, 100) / 100.0);   // attack_ scivola verso qui
        if (typeChanged || snapDelays) attack_ = attackT_;
        for (auto& d : bloom_) for (auto& a : d) a.g = float(0.62 * attackT_);
        // crescita lenta: oltre meta' ATTACK l'ingresso della coda si sparge su prese che salgono (fino a ~400 ms)
        {
            const double sp = clampd((attackT_ - 0.3) / 0.7, 0, 1);
            spreadMixT_ = float(sp);
            if (typeChanged || snapDelays) { spreadMix_ = spreadMixT_; spXf_ = 0; }
            else {   // prese nuove: quelle di prima restano 30 ms in dissolvenza
                std::copy(spreadD_, spreadD_ + kSpread, spreadDo_); std::copy(spreadG_, spreadG_ + kSpread, spreadGo_);
                spXfLen_ = std::max(1, int(0.03 * fs_)); spXf_ = spXfLen_;
            }
            const double len = std::min(400.0, 40.0 + 360.0 * sp * sp * std::min(1.4, sizeScale(p[rSize])) * std::max(0.6, mc.tScale)) * fs_ / 1000.0;
            std::mt19937 rng(4242);
            std::uniform_real_distribution<double> u(-0.35, 0.35);
            double e = 0;
            for (int k = 0; k < kSpread; ++k) {
                const double x = (k + 0.5 + u(rng)) / kSpread;
                spreadD_[k] = std::max(1u, unsigned(x * len));
                spreadG_[k] = float(std::pow(x, 1.6) * (k % 2 ? -1 : 1));
                e += double(spreadG_[k]) * spreadG_[k];
            }
            for (int k = 0; k < kSpread; ++k) spreadG_[k] = float(spreadG_[k] / std::sqrt(e));
        }
        // decadimento per bande
        rt_ = clampd(p[rDecay], 0.1, 30);
        freeze_ = p[rFreeze] > 0.5;
        if (typeChanged || snapDelays) frzIn_ = freeze_ ? 0.0 : 1.0;
        const double rtL = clampd(rt_ * v.bassBase * mc.lf * p[rBass], 0.05, 90);
        const double rtH = clampd(std::min(rt_ * 3.0, rt_ * v.trebleBase * mc.hf * p[rTreble]), 0.03, 90);
        lowK_ = 1.0 - std::exp(-2 * kPi * 300.0 / fs_);
        for (int i = 0; i < L; ++i) {
            const double d = dTgt_[i];
            if (freeze_) { gMt_[i] = gLt_[i] = gHt_[i] = 1.0; continue; }
            gMt_[i] = std::pow(10.0, -3.0 * d / (fs_ * rt_));
            gLt_[i] = std::pow(10.0, -3.0 * d / (fs_ * rtL));
            gHt_[i] = std::pow(10.0, -3.0 * d / (fs_ * rtH));
        }
        // i guadagni delle linee scivolano in ~20 ms (un salto di Decay non fa un gradino nella coda);
        // al cambio di tipo o di macchina (linee vuote) vanno subito al loro posto
        if (typeChanged || snapDelays) { for (int i = 0; i < L; ++i) { gM_[i] = gMm_[i] = gMt_[i]; gL_[i] = gLm_[i] = gLt_[i]; gH_[i] = gHm_[i] = gHt_[i]; } gRamp_ = 0; }
        else gRamp_ = int(0.15 * fs_);
        gK_ = 1.0 - std::exp(-1.0 / (0.01 * fs_));   // due poli da 10 ms: nessuno spigolo all'inizio della scivolata
        hiK_ = 1.0 - std::exp(-2 * kPi * 3500.0 / fs_);
        // modulazione
        const double ch = clampd(clampd(p[rChorus], 0, 100) / 100.0 + mc.modBase, 0, 1);
        modDepthT_ = ch * v.modMs * mc.modMs * fs_ / 1000.0;   // la profondita' scivola (un salto sposterebbe di colpo le prese)
        if (typeChanged || snapDelays) modDepth_ = modDepthT_;
        const double hz = v.modHz * mc.modHz * (0.6 + 0.8 * ch);
        for (int i = 0; i < L; ++i) {
            const double w = 2 * kPi * hz * (0.75 + 0.5 * i / (L - 1)) / fs_;
            stepC_[i] = std::cos(w); stepS_[i] = std::sin(w);
        }
        lateCal_ = v.lateCal;
        // tono delle riflessioni
        const double fc = clampd(9000.0 * std::sqrt(v.trebleBase * mc.hf * p[rTreble]), 1800, mc.bwHz > 0 ? mc.bwHz : 18000);
        erK_ = 1.0 - std::exp(-2 * kPi * fc / fs_);   // il coefficiente usato (erKc_) scivola: un salto cambia di colpo la pendenza
        if (typeChanged || snapDelays) erKc_ = erK_;
        springG_[0] = std::pow(10.0, -3.0 * springs_[0].D / (fs_ * clampd(rt_, 0.2, 12)));
        springG_[1] = std::pow(10.0, -3.0 * springs_[1].D / (fs_ * clampd(rt_, 0.2, 12)));
        springs_[0].tone(fs_, p[rTreble]); springs_[1].tone(fs_, p[rTreble]);
    }

    // in: nIn_ canali gia' ritardati (pre-delay); out: nOut_ canali (sovrascritti)
    void process(const float* const* in, float* const* out, int n, bool fdn, bool er, bool spring, Smooth& early, Smooth& late) {
        const int nI = nIn_, nO = nOut_;
        float xd[16];
        for (int t = 0; t < n; ++t) {
            const double eg = early.next(), lg = late.next();
            double mono = 0;
            float ramp = 1.f;
            if (inRamp_ < inRampLen_) { ramp = float(0.5 - 0.5 * std::cos(kPi * double(inRamp_) / inRampLen_)); ++inRamp_; }
            // ATTACK, Spread e Freeze scivolano (~20 ms): un salto entrerebbe nelle linee come un gradino che gira
            if (attack_ != attackT_) { attack_ += smK_ * (attackT_ - attack_); if (std::fabs(attackT_ - attack_) < 1e-5) attack_ = attackT_; }
            if (spreadMix_ != spreadMixT_) { spreadMix_ += float(smK_) * (spreadMixT_ - spreadMix_); if (std::fabs(spreadMixT_ - spreadMix_) < 1e-5f) spreadMix_ = spreadMixT_; }
            { const double ft = freeze_ ? 0.0 : 1.0; if (frzIn_ != ft) { frzIn_ += smK_ * (ft - frzIn_); if (std::fabs(ft - frzIn_) < 1e-5) frzIn_ = ft; } }
            const double spA = spXf_ > 0 ? 0.5 - 0.5 * std::cos(kPi * double(spXfLen_ - spXf_) / spXfLen_) : 1.0;
            if (spXf_ > 0) --spXf_;
            // Bloom e Spread ripartiti da vuoti: l'ingresso entra in dissolvenza (un seno che arriva di colpo in una
            // linea vuota farebbe un gradino all'uscita della presa)
            float rB = 1.f, rS = 1.f;
            if (bloomRamp_ < inRampLen_) { if (attack_ > 0.001 || attackT_ > 0.001) { rB = float(0.5 - 0.5 * std::cos(kPi * double(bloomRamp_) / inRampLen_)); ++bloomRamp_; } }
            if (spreadRamp_ < inRampLen_) { if (spreadMix_ > 0.001f || spreadMixT_ > 0.001f) { rS = float(0.5 - 0.5 * std::cos(kPi * double(spreadRamp_) / inRampLen_)); ++spreadRamp_; } }
            if (erKc_ != erK_) { erKc_ += smK_ * (erK_ - erKc_); if (std::fabs(erK_ - erKc_) < 1e-7) erKc_ = erK_; }
            for (int c = 0; c < nI; ++c) {
                float x = in[c][t] * ramp;
                mono += x;
                auto& d = diff_[size_t(c)];
                x = d[0].run(x); x = d[1].run(x); x = d[2].run(x); x = d[3].run(x);
                if (attack_ > 0.001 || attackT_ > 0.001) {
                    auto& b = bloom_[size_t(c)];
                    const float y = b[2].run(b[1].run(b[0].run(x * rB)));
                    x = float((1 - attack_) * x + attack_ * y);
                    bloomDirty_ = true;
                } else if (bloomDirty_ && c == nI - 1) { for (auto& d : bloom_) for (auto& a : d) a.l.clear(); bloomDirty_ = false; bloomRamp_ = 0; }
                if (spreadMix_ > 0.001f || spreadMixT_ > 0.001f) {
                    auto& l = spread_[size_t(c)];
                    l.push(x * rS);
                    float y = 0;
                    for (int k = 0; k < kSpread; ++k) y += spreadG_[k] * l.tap(spreadD_[k]);
                    if (spA < 1.0) {
                        float yo = 0;
                        for (int k = 0; k < kSpread; ++k) yo += spreadGo_[k] * l.tap(spreadDo_[k]);
                        y = float(spA * y + (1 - spA) * yo);
                    }
                    x = (1 - spreadMix_) * x + spreadMix_ * y * 1.4f;
                    spreadDirty_ = true;
                } else if (spreadDirty_ && c == nI - 1) { for (auto& l : spread_) l.clear(); spreadDirty_ = false; spreadRamp_ = 0; }
                xd[c] = float(x * frzIn_);
            }
            mono /= nI;
            for (int m = 0; m < nO; ++m) out[m][t] = 0.f;
            if (fdn) {
                // modulazione (rotatori), lunghezze che scivolano verso l'obiettivo (Size)
                float s[L];
                for (int i = 0; i < L; ++i) {
                    const double c = rotC_[i] * stepC_[i] - rotS_[i] * stepS_[i];
                    rotS_[i] = rotS_[i] * stepC_[i] + rotC_[i] * stepS_[i];
                    rotC_[i] = c;
                    // lunghezza che scivola come un sistema del secondo ordine smorzato critico, con velocita' massima
                    // del 4 % (meno di due terzi di semitono): la coda cambia stanza senza salti d'intonazione
                    if (dCur_[i] != dTgt_[i] || dVel_[i] != 0) {
                        const double want = clampd(0.0005 * (dTgt_[i] - dCur_[i]), -0.04, 0.04);
                        dVel_[i] += 0.002 * (want - dVel_[i]);
                        dCur_[i] += dVel_[i];
                        if (std::fabs(dTgt_[i] - dCur_[i]) < 1e-4 && std::fabs(dVel_[i]) < 1e-7) { dCur_[i] = dTgt_[i]; dVel_[i] = 0; }
                    }
                    const double d = std::max(2.0, dCur_[i] - modDepth_ * (1.0 + rotS_[i]));
                    const double r = line_[i].frac(d);
                    lowS_[i] += lowK_ * (r - lowS_[i]);    // sotto 300 Hz
                    hiS_[i] += hiK_ * (r - hiS_[i]);       // sotto 3,5 kHz (il resto sono gli alti)
                    const double hi = r - hiS_[i], mid = hiS_[i] - lowS_[i];
                    s[i] = float(gL_[i] * lowS_[i] + gM_[i] * mid + gH_[i] * hi);
                }
                if (modDepth_ != modDepthT_) { modDepth_ += 0.0005 * (modDepthT_ - modDepth_); if (std::fabs(modDepthT_ - modDepth_) < 1e-4) modDepth_ = modDepthT_; }
                if (gRamp_ > 0) {
                    --gRamp_;
                    for (int i = 0; i < L; ++i) {
                        gMm_[i] += gK_ * (gMt_[i] - gMm_[i]); gLm_[i] += gK_ * (gLt_[i] - gLm_[i]); gHm_[i] += gK_ * (gHt_[i] - gHm_[i]);
                        gM_[i] += gK_ * (gMm_[i] - gM_[i]); gL_[i] += gK_ * (gLm_[i] - gL_[i]); gH_[i] += gK_ * (gHm_[i] - gH_[i]);
                    }
                    if (gRamp_ == 0) for (int i = 0; i < L; ++i) { gM_[i] = gMm_[i] = gMt_[i]; gL_[i] = gLm_[i] = gLt_[i]; gH_[i] = gHm_[i] = gHt_[i]; }
                }
                if ((++renorm_ & 4095) == 0)
                    for (int i = 0; i < L; ++i) { const double k = 1.0 / std::sqrt(rotC_[i] * rotC_[i] + rotS_[i] * rotS_[i]); rotC_[i] *= k; rotS_[i] *= k; }
                const float lgc = float(lg * lateCal_);
                for (int m = 0; m < nO; ++m) {
                    const float* sg = outSign_[m & 15];
                    float acc = 0;
                    for (int i = 0; i < L; ++i) acc += sg[i] * s[i];
                    out[m][t] += acc * lgc * float(wetGain_[size_t(m)]);
                }
                // matrice di Hadamard (4 passaggi a farfalla), normalizzata
                for (int h = 1; h < L; h <<= 1)
                    for (int i = 0; i < L; i += h << 1)
                        for (int j = i; j < i + h; ++j) { const float a = s[j], b = s[j + h]; s[j] = a + b; s[j + h] = a - b; }
                dn_ = -dn_;
                for (int i = 0; i < L; ++i) {
                    float inj = 0;
                    for (int c = 0; c < nI; ++c) inj += inSign_[c & 15][i] * xd[c];
                    line_[i].push(0.25f * s[i] + inj + dn_);
                }
            }
            if (spring) {
                const float x = float(mono * frzIn_);
                const float a = springs_[0].run(x, float(springG_[0])), b = springs_[1].run(x, float(springG_[1]));
                for (int m = 0; m < nO; ++m) out[m][t] += float(lg) * ((m & 1) ? b : a) * float(wetGain_[size_t(m)]) * ((m & 2) ? -1.f : 1.f);
            }
            if (er) {
                er_.push(float(mono));
                const double xa = erXf_ > 0 ? 0.5 - 0.5 * std::cos(kPi * double(erXfLen_ - erXf_) / erXfLen_) : 1.0;
                for (int m = 0; m < nO; ++m) {
                    float acc = 0;
                    for (const auto& tp : erTaps_[size_t(m)]) acc += tp.g * er_.tap(tp.d);
                    if (erXf_ > 0) {
                        float ao = 0;
                        for (const auto& tp : erOld_[size_t(m)]) ao += tp.g * er_.tap(tp.d);
                        acc = float(xa * acc + (1 - xa) * ao);
                    }
                    erLp_[size_t(m)] += erKc_ * (acc - erLp_[size_t(m)]);
                    out[m][t] += float(eg * erLp_[size_t(m)] * wetGain_[size_t(m)]);
                }
                if (erXf_ > 0) --erXf_;
            }
        }
    }

private:
    int machine_ = -1;
    static constexpr int kMaxTaps = 40;
    struct Tap { unsigned d; float g; };
    // Ambisonics: ogni riflessione e' una sola, con la direzione che ha in una stanza a parallelepipedo della grandezza data
    // da Size, e arriva su tutti i canali con le armoniche sferiche di quella direzione. Tempi nella stessa finestra e
    // stessa energia delle riflessioni diffuse: passando da un modo all'altro cambia lo spazio, non il livello.
    static const std::vector<Reflection>& roomShape() {   // proporzioni di una sala
        static const std::vector<Reflection> r = shoeboxReflections(1.0, 0.67, 0.41, kMaxTaps);
        return r;
    }
    void directionalTaps(const Voice& v, const Machine& mc, double s) {
        for (auto& t : erTaps_) t.clear();
        const int n = std::min(v.erCount, kMaxTaps);
        if (n <= 0) return;
        const auto& shape = roomShape();
        const double st = v.erStart * mc.erLead * s * mc.tScale, en = v.erEnd * s * mc.tScale;
        const double x0 = shape[0].extra, x1 = shape[size_t(n - 1)].extra;
        double g[kMaxTaps], e = 0;
        for (int k = 0; k < n; ++k) { g[k] = std::pow(0.88, shape[size_t(k)].walls) / shape[size_t(k)].dist * ((shape[size_t(k)].walls & 1) ? -1 : 1); e += g[k] * g[k]; }
        const double norm = v.erGain * mc.er / std::sqrt(std::max(1e-9, e));
        for (int k = 0; k < n; ++k) {
            const Reflection& r = shape[size_t(k)];
            const double tm = std::min(290.0, st + (en - st) * (r.extra - x0) / std::max(1e-9, x1 - x0));
            const unsigned d = std::max(1u, unsigned(tm * fs_ / 1000.0));
            double Y[16];
            ambiGains(r.x, r.y, r.z, Y);
            for (int m = 0; m < nOut_ && m < 16; ++m) erTaps_[size_t(m)].push_back({d, float(g[k] * norm * Y[m] / std::max(1e-6, wetGain_[size_t(m)]))});
        }
    }
    bool ambi_ = false, erDir_ = false;
    struct Spring {
        Line l;
        double D = 1000, Dc = -1;   // lunghezza obiettivo e corrente (scivola: Size non fa saltare la molla)
        float ap[32] = {}, apA = 0.58f;
        float lp = 0, hp = 0, lpK = 0.5f, hpK = 0.01f;
        void prepare(double fs) { l.alloc(size_t(0.09 * fs) + 8); }
        void clear() { l.clear(); std::fill(ap, ap + 32, 0.f); lp = hp = 0; }
        void design(double fs, double ms, int k) { D = std::max(8.0, ms * fs / 1000.0); apA = k ? 0.61f : 0.56f; hpK = float(1.0 - std::exp(-2 * kPi * 90.0 / fs)); }
        void tone(double fs, double treble) { lpK = float(1.0 - std::exp(-2 * kPi * clampd(4200.0 * treble, 1500, 9000) / fs)); }
        inline float run(float x, float g) {
            if (Dc < 0) Dc = D;
            if (Dc != D) { Dc += 0.002 * (D - Dc); if (std::fabs(D - Dc) < 0.002) Dc = D; }
            const float y = l.frac(Dc);
            float v = x + g * y;
            for (int k = 0; k < 32; ++k) { const float o = apA * v + ap[k]; ap[k] = v - apA * o; v = o; }
            lp += lpK * (v - lp);
            hp += hpK * (lp - hp);
            const float w = lp - hp;
            l.push(w / (1.f + 0.05f * std::fabs(w)));
            return y;
        }
    };

    double fs_ = 48000;
    int nIn_ = 1, nOut_ = 2, type_ = -1;
    std::vector<double> wetGain_;
    Line line_[L];
    double dTgt_[L] = {}, dCur_[L] = {}, gM_[L] = {}, gL_[L] = {}, gH_[L] = {}, lowS_[L] = {}, hiS_[L] = {};
    double dVel_[L] = {};
    double gMt_[L] = {}, gLt_[L] = {}, gHt_[L] = {}, gMm_[L] = {}, gLm_[L] = {}, gHm_[L] = {}, gK_ = 0.001;
    int gRamp_ = 0;
    double rotC_[L] = {}, rotS_[L] = {}, stepC_[L] = {}, stepS_[L] = {};
    double modDepthT_ = 0;
    std::vector<std::vector<Tap>> erOld_;
    int erXf_ = 0, erXfLen_ = 1, inRamp_ = 1 << 30, inRampLen_ = 1;
    double lowK_ = 0.04, hiK_ = 0.4, modDepth_ = 0, rt_ = 2, attack_ = 0, sizeTgt_ = -1, lateCal_ = 1, erK_ = 0.5;
    float outSign_[16][L] = {}, inSign_[16][L] = {};
    std::vector<std::array<Allpass, 4>> diff_;
    std::vector<std::array<Allpass, 3>> bloom_;
    static constexpr int kSpread = 24;
    std::vector<Line> spread_;
    unsigned spreadD_[kSpread] = {};
    unsigned spreadDo_[kSpread] = {};
    float spreadGo_[kSpread] = {}, spreadMixT_ = 0;
    int spXf_ = 0, spXfLen_ = 1;
    double attackT_ = 0, frzIn_ = 1, smK_ = 0.001, erKc_ = 0.5;
    bool bloomDirty_ = false, spreadDirty_ = false;
    int bloomRamp_ = 0, spreadRamp_ = 0;
    float spreadG_[kSpread] = {};
    float spreadMix_ = 0;
    Line er_;
    std::vector<std::vector<Tap>> erTaps_;
    std::vector<double> erLp_;
    Spring springs_[2];
    double springG_[2] = {0.5, 0.5};
    bool freeze_ = false;
    unsigned renorm_ = 0;
    float dn_ = 1e-20f;
};

// ---------------------------------------------------------------- uscita (era, EQ, width, duck, mix)
struct Reverb::Out {
    struct Stage {   // filtri d'uscita di un canale (era, macchina, low/high cut)
        Bq hp, lp, eraA, eraB, machA, machB;
        float hold = 0;
        int holdN = 0;
    };
    struct Ch : Stage {
        Stage old;   // la catena di prima, durante la dissolvenza incrociata
        Line pre;    // pre-delay
    };
    struct Flags { int era = 0, holdLen = 3; bool machBw = false, lowCut = false, highCut = false; double machQ = 0;
                   double sig[6] = {}; };   // sig: cio' che decide i coefficienti (per sapere se sono cambiati)
    std::vector<Ch> ch;
    Smooth mix, out, early, late, conv, wetMute, width, duckG, act;
    double env = 0, envA = 0, envR = 0;
    double duckDb = 0;
    int era = 0, holdLen = 3;
    bool machBw = false;
    double machQ = 0;   // passo della grana (0 = nessuna)
    double machOnset = 0;
    double preD = 0, preTgt = 0;
    bool lowCut = false, highCut = false;
    Flags cur, old;          // catena attuale e quella di prima
    int xf = 0, xfLen = 1;   // dissolvenza incrociata in corso (campioni che restano) e durata
    double preOld = 0;       // pre-delay: testa di prima durante la dissolvenza
    int preXf = 0, preXfLen = 1;
};

Reverb::Reverb()
    : algo_(std::make_unique<Algo>()), eq_(std::make_unique<InputEq>()), echo_(std::make_unique<Echo>()),
      spec_(std::make_unique<Spectral>()), out_(std::make_unique<Out>()) {}
Reverb::~Reverb() {
    delete cur_;
    delete old_;
    delete pending_.exchange(nullptr);
    delete retired_.exchange(nullptr);
}

void Reverb::prepare(double fs, const Layout& lay, int maxBlock) {
    fs_ = fs > 0 ? fs : 48000;
    lay_ = lay;
    maxBlock_ = std::max(16, maxBlock);
    const int nO = lay_.channels, nF = int(lay_.feeds.size());
    algo_->prepare(fs_, nF, nO, lay_.wetGain, lay_.fmt == Fmt::Ambi1 || lay_.fmt == Fmt::Ambi2 || lay_.fmt == Fmt::Ambi3);
    auto mk = [&](std::vector<std::vector<float>>& v, std::vector<float*>& p, int n) {
        v.assign(size_t(n), std::vector<float>(size_t(maxBlock_), 0.f));
        p.assign(size_t(n), nullptr);
        for (int i = 0; i < n; ++i) p[size_t(i)] = v[size_t(i)].data();
    };
    std::vector<float*> dummy;
    mk(dry_, dummy, nO);
    mk(feed_, pFeed_, nF);
    mk(wet_, pWet_, nO);
    mk(wet2_, pWet2_, nO);
    mk(convIn_, pConvIn_, nF);
    mk(hyb_, pHyb_, nO);
    nFx_ = std::max(nO, nF);
    mk(fx_, pFx_, nFx_);
    mk(fx2_, pFx2_, nFx_);
    pTmp_.assign(size_t(nFx_), nullptr);
    eq_->prepare(fs_, nF);
    echo_->prepare(fs_, nFx_, maxBlock_);
    spec_->prepare(fs_, std::min(nFx_, 16));
    feedPairs_.clear();
    for (auto& pr : lay_.pairs) {
        int a = -1, b = -1;
        for (int f = 0; f < nF; ++f) { if (lay_.feeds[size_t(f)] == pr.first) a = f; if (lay_.feeds[size_t(f)] == pr.second) b = f; }
        if (a >= 0 && b >= 0) feedPairs_.push_back({a, b});
    }
    eq_->set(p_); echo_->set(p_, bpm_); spec_->set(p_);
    echo_->snap(); spec_->snap();   // all'avvio niente dissolvenze: si parte gia' come chiesto
    Out& o = *out_;
    o.ch.assign(size_t(nO), Out::Ch());
    for (int f = 0; f < nF; ++f) {
        if (size_t(f) >= o.ch.size()) break;
        o.ch[size_t(f)].pre.alloc(size_t(0.56 * fs_) + 8);
    }
    for (auto* s : {&o.mix, &o.out, &o.early, &o.late, &o.conv, &o.wetMute, &o.width, &o.duckG, &o.act}) s->time(20, fs_);
    o.envA = coefMs(8, fs_);
    o.envR = coefMs(250, fs_);
    fadeLen_ = int(0.05 * fs_);
    xIn_ = std::max(1, int(0.03 * fs_));
    xHold_ = int(0.25 * fs_);
    mk(rampIn_, pRampIn_, nF);
    mk(grp_, pGrp_, nF);
    processed_ = 0;
    settle();
}

// Tutto al posto giusto senza dissolvenze: all'inizio, e quando lo stato del progetto arriva dopo prepare() ma prima del
// primo blocco (REAPER e altri). Prima della 1.1 in quel caso si sentiva il passaggio da ALGORITHMS a IR nei primi 0,1-0,5 s.
void Reverb::settle() {
    Out& o = *out_;
    echo_->snap(); spec_->snap();
    runEng_ = int(p_[rEngine]); runType_ = int(p_[rType]);
    routeCur_ = int(p_[rRoute]) == routeSerial ? 1.0 : 0.0;
    blendCur_ = clampd(p_[rBlend], 0, 100) / 100.0;
    o.xf = 0; o.preXf = 0;
    std::fill(o.cur.sig, o.cur.sig + 6, -1.0);   // design() ridisegna tutti i filtri
    prepared_ = false;
    design();
    o.duckG.tgt = 1;   // il Duck parte aperto: altrimenti il riverbero entrerebbe in dissolvenza (20 ms) a ogni prepare
    o.mix.snap(); o.out.snap(); o.early.snap(); o.late.snap(); o.width.snap(); o.duckG.snap(); o.act.snap();
    o.preD = o.preTgt;
    o.wetMute.tgt = 1; o.wetMute.snap();
    o.conv.tgt = 1; o.conv.snap();
    algo_->update(p_, true);
    algo_->clear();
    retune_ = false;
    prepared_ = true;
}

void Reverb::setParams(const RevParams& p) {
    const bool typeChange = int(p[rType]) != int(p_[rType]) || int(p[rEngine]) != int(p_[rEngine]) || int(p[rMachine]) != int(p_[rMachine]);
    p_ = p;
    eq_->set(p_);
    echo_->set(p_, bpm_);
    spec_->set(p_);
    if (!prepared_) { design(); return; }
    // Con la convoluzione l'inizio deve essere gia' quello giusto (il convolutore arriva da un altro thread: nella 1.0 i primi
    // istanti di un render cambiavano da una volta all'altra). Gli algoritmi (e l'algoritmo di HYBRID) restano come nella 1.0, che li' era ripetibile:
    // ripartire da capo sposterebbe la fase del Chorus e i mix gia' fatti non si rifarebbero uguali al bit.
    if (processed_ == 0 && needsConvolver(p_) && int(p_[rEngine]) != kHybrid) { settle(); return; }
    if (typeChange) { out_->wetMute.tgt = 0; retune_ = true; }
    else algo_->update(p_, false);
    design();
}

void Reverb::design() {
    Out& o = *out_;
    const double mix = clampd(p_[rMix], 0, 100) / 100.0;
    o.mix.tgt = mix;
    o.out.tgt = dbLin(p_[rOutput]);
    o.early.tgt = dbLin(p_[rEarly]);
    o.late.tgt = dbLin(p_[rLate]);
    o.width.tgt = clampd(p_[rWidth], 0, 200) / 100.0;
    o.act.tgt = (!bypass_ && p_[rActive] > 0.5) ? 1.0 : 0.0;
    const Machine& mc = machineOf(p_);
    const bool algoEng = int(p_[rEngine]) != kIr;   // ALGO e HYBRID
    o.preTgt = (clampd(p_[rPreDelay], 0, 500) + (algoEng ? mc.onsetMs : 0.0)) * fs_ / 1000.0;
    o.machBw = algoEng && mc.bwHz > 0 && mc.bwHz < 0.45 * fs_;
    o.machQ = algoEng && mc.bits > 0 ? std::pow(2.0, -(mc.bits - 1)) : 0.0;
    o.duckDb = clampd(p_[rDuck], 0, 24);
    o.era = int(p_[rEra]);
    o.lowCut = p_[rLowCut] > 20.5;
    o.highCut = p_[rHighCut] < 19900;
    Out::Flags nf;
    nf.era = o.era; nf.machBw = o.machBw; nf.machQ = o.machQ; nf.lowCut = o.lowCut; nf.highCut = o.highCut;
    nf.holdLen = std::max(1, int(std::round(fs_ / 16000.0)));
    const double sg[6] = {double(o.era), o.machBw ? mc.bwHz : 0.0, o.machQ, o.lowCut ? p_[rLowCut] : 0.0, o.highCut ? p_[rHighCut] : 0.0, fs_};
    std::copy(sg, sg + 6, nf.sig);
    const bool changed = !std::equal(sg, sg + 6, o.cur.sig);
    if (changed && prepared_) {   // la catena cambia mentre suona: quella di prima resta per 30 ms, in dissolvenza
        o.old = o.cur;
        for (auto& c : o.ch) c.old = static_cast<const Out::Stage&>(c);
        o.xfLen = std::max(1, int(0.03 * fs_)); o.xf = o.xfLen;
    }
    o.cur = nf;
    if (!changed && prepared_) { o.holdLen = nf.holdLen; return; }   // stessi coefficienti: niente da rifare
    for (auto& c : o.ch) {
        if (o.lowCut) c.hp.hp(fs_, p_[rLowCut]); else c.hp.ident();
        if (o.highCut) c.lp.lp(fs_, p_[rHighCut]); else c.lp.ident();
        if (o.machBw) { c.machA.lp(fs_, mc.bwHz, 0.5412); c.machB.lp(fs_, mc.bwHz, 1.3066); } else { c.machA.ident(); c.machB.ident(); }
        if (o.era == eVintage) { c.eraA.lp(fs_, 9500, 0.6); c.eraB.ident(); }
        else if (o.era == eLoFi) { c.eraA.lp(fs_, 6000, 0.7); c.eraB.lp(fs_, 6000, 0.7); }
        else { c.eraA.ident(); c.eraB.ident(); }
    }
    o.holdLen = std::max(1, int(std::round(fs_ / 16000.0)));
}

void Reverb::reset() {
    algo_->clear();
    if (cur_) cur_->reset();
    for (auto& c : out_->ch) { c.hp.clear(); c.lp.clear(); c.eraA.clear(); c.eraB.clear(); c.machA.clear(); c.machB.clear(); if (!c.pre.b.empty()) c.pre.clear(); }
    out_->env = 0;
    eq_->clear(); echo_->clear(); spec_->clear();
}

bool Reverb::needsConvolver(const RevParams& p) {
    if (int(p[rEngine]) != kAlgo) return true;
    const int t = int(p[rType]);
    return t == tNonLin || t == tReverse;
}

std::string Reverb::buildKey(const RevParams& p, const IrData* ir, double fs, const Layout& lay) {
    if (!needsConvolver(p)) return std::string();
    char b[400];
    if (int(p[rEngine]) != kAlgo) {
        if (!ir) return "ir:none";
        std::snprintf(b, sizeof b, "ir:%llu|%.4g|%.4g|%.3g|%.3g|%.3g|%.3g|%.3g|%.4g|%d|%.0f|%s", ir->serial, p[rIrDecay], p[rIrLength], p[rAttack],
                      p[rEarly], p[rLate], p[rBass], p[rTreble], p[rIrSize], int(p[rIrReverse] > 0.5), fs, lay.key);
        std::string k = b;
        if (int(p[rIrLevel]) != lvAuto) { std::snprintf(b, sizeof b, "|lv%d,%d,%.4g,%.4g", int(p[rIrLevel]), ir->place.count, ir->place.loud, ir->place.start); k += b; }
        if (p[rIrParts] > 0.5) { std::snprintf(b, sizeof b, "|parts%.3g,%.4g,%.4g,%.4g", p[rIrDirect], p[rIrSplit], p[rIrEarlyDelay], p[rIrTailDelay]); k += b; }
        return k;
    } else {
        std::snprintf(b, sizeof b, "gen:%d|%.3g|%.3g|%.3g|%.3g|%.3g|%.0f|%s|%d", int(p[rType]), p[rDecay], p[rSize], p[rTreble], p[rAttack],
                      p[rDiffusion], fs, lay.key, lay.channels);
    }
    return b;
}

namespace {
// Rumore "velvet": impulsi +-1 sparsi (uno per intervallo), poi due passa-tutto e un passa-basso
std::vector<float> velvet(double fs, double lenSec, unsigned seed, int type, double attackPct, double treble, double diffusion) {
    const size_t n = size_t(std::max(0.02, lenSec) * fs);
    std::vector<float> h(n, 0.f);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0, 1);
    const double Td = fs / 2200.0;
    for (double t0 = 0; t0 < double(n); t0 += Td) {
        const size_t k = size_t(t0 + u(rng) * Td);
        if (k < n) h[k] = u(rng) < 0.5 ? -1.f : 1.f;
    }
    const double T = double(n) / fs;
    const double rise = std::max(0.002, attackPct / 100.0 * 0.25 * T);
    for (size_t k = 0; k < n; ++k) {
        const double t = double(k) / fs;
        double e;
        if (type == tReverse) e = std::exp((t - T) / (T / 3.5));
        else e = 1.0 - 0.45 * t / T;
        if (type != tReverse) e *= std::min(1.0, t / rise);
        const double tail = std::min(1.0, (T - t) / 0.008);
        h[k] *= float(e * std::max(0.0, tail));
    }
    // diffusione (passa-tutto) e tono
    Allpass a1, a2;
    a1.l.alloc(size_t(0.01 * fs) + 4); a2.l.alloc(size_t(0.01 * fs) + 4);
    a1.d = unsigned(0.0031 * fs); a2.d = unsigned(0.0047 * fs);
    a1.g = a2.g = float(0.6 * diffusion / 100.0);
    const double k = 1.0 - std::exp(-2 * kPi * clampd(7500.0 * treble, 1500, 18000) / fs);
    double lp = 0;
    for (auto& x : h) { x = a2.run(a1.run(x)); lp += k * (x - lp); x = float(lp); }
    double e = 0;
    for (float x : h) e += double(x) * x;
    const float g = float(1.0 / std::sqrt(std::max(1e-12, e)));
    for (auto& x : h) x *= g;
    return h;
}

// direzione (azimut da davanti verso sinistra, elevazione; rad) dell'altoparlante o, per decodificare una IR Ambisonics
void speakerDir(Fmt f, int o, int n, double& az, double& el) {
    static const double st[] = {45, -45}, qd[] = {45, -45, 135, -135}, s51[] = {30, -30, 0, 0, 110, -110},
                        s71[] = {30, -30, 0, 0, 90, -90, 150, -150, 45, -45, 135, -135},
                        oc[] = {22.5, -22.5, 67.5, -67.5, 112.5, -112.5, 157.5, -157.5};
    double a = 0;
    el = 0;
    switch (f) {
        case Fmt::Stereo: a = st[o & 1]; break;
        case Fmt::Quad: a = qd[o & 3]; break;
        case Fmt::S51: a = s51[std::min(o, 5)]; break;
        case Fmt::S71: case Fmt::S714: a = s71[std::min(o, 11)]; if (o >= 8) el = kPi / 4; break;
        case Fmt::Octo: a = oc[o & 7]; break;
        case Fmt::Discrete: a = n > 1 ? 90.0 - 180.0 * o / (n - 1) : 0; break;   // schiera: da sinistra a destra
        default: break;
    }
    az = a * kPi / 180.0;
}

// Diretto, prime riflessioni e coda: tre parti con un livello ciascuna, le ultime due con un ritardo.
//  - diretto: dall'arrivo a 2,5 ms dopo il suo picco (la finestra del rapporto diretto/riverberato), sfumato in 1 ms;
//  - passaggio fra riflessioni e coda: stimato dalla IR (IrData::mixMs), spostato da IR Split, rampa lineare di 20 ms.
// Diretto spento: la risposta si riallinea sulla prima riflessione (non con "As Measured", dove il tempo e' assoluto).
void splitParts(std::vector<std::vector<std::vector<float>>>& m, const RevParams& p, const IrData& ir, double fs, size_t lead, double sizeK,
                bool ambi, bool realign) {
    const double dG = dbLin(p[rIrDirect]), eG = dbLin(p[rEarly]), lG = dbLin(p[rLate]);
    const size_t eD = size_t(clampd(p[rIrEarlyDelay], 0, 200) * fs / 1000.0), tD = size_t(clampd(p[rIrTailDelay], 0, 200) * fs / 1000.0);
    const double split = std::max(5.0, ir.mixMs * sizeK + clampd(p[rIrSplit], -100, 100)) * fs / 1000.0;
    const double hw = std::min(0.01 * fs, 0.5 * split);
    const size_t fade = size_t(0.001 * fs), after = size_t(0.0025 * fs), near = size_t(0.015 * fs);
    for (auto& row : m) {
        size_t first = size_t(-1);
        for (auto& h : row) if (!h.empty()) { const size_t on = onsetIndex(h); first = ambi ? (first == size_t(-1) ? on : first) : std::min(first, on); }
        for (auto& h : row) {
            if (h.empty()) continue;
            // arrivo su questo microfono; in Ambisonics (un punto solo) vale quello di W per tutti i canali
            size_t on = ambi ? first : onsetIndex(h);
            if (on > first + near) on = first;
            size_t pk = on;
            for (size_t i = on; i < std::min(h.size(), on + size_t(0.0015 * fs)); ++i) if (std::fabs(h[i]) > std::fabs(h[pk])) pk = i;
            const size_t end = pk + after;
            const double c = double(lead) + 0.0005 * fs + split;
            std::vector<float> y(h.size() + std::max(eD, tD), 0.f);
            for (size_t i = 0; i < h.size(); ++i) {
                const double wD = i < end ? 1.0 : i < end + fade ? 0.5 + 0.5 * std::cos(kPi * double(i - end) / double(fade)) : 0.0;
                const double wT = clampd((double(i) - (c - hw)) / (2 * hw), 0, 1);
                y[i] += float(h[i] * wD * dG);
                if (wD < 1) {
                    y[i + eD] += float(h[i] * (1 - wD) * (1 - wT) * eG);
                    y[i + tD] += float(h[i] * (1 - wD) * wT * lG);
                }
            }
            h = std::move(y);
        }
    }
    if (dG > 0 || !realign) return;
    size_t first = size_t(-1);
    for (auto& row : m) for (auto& h : row) {
        float pk = 0;
        for (float x : h) pk = std::max(pk, std::fabs(x));
        if (pk > 1e-9f) first = std::min(first, onsetIndex(h));
    }
    const size_t keep = size_t(0.0005 * fs) + lead;
    if (first == size_t(-1) || first <= keep) return;
    for (auto& row : m) for (auto& h : row) if (h.size() > first - keep) h.erase(h.begin(), h.begin() + long(first - keep));
}
}  // namespace

std::vector<std::vector<std::vector<float>>> Reverb::shapedIr(const RevParams& p, const IrData* ir, double fs, const Layout& lay) {
    const int nF = int(lay.feeds.size()), nO = lay.channels;
    std::vector<std::vector<std::vector<float>>> m(static_cast<size_t>(nF), std::vector<std::vector<float>>(static_cast<size_t>(nO)));
    if (nF <= 0) return m;
    if (int(p[rEngine]) == kAlgo) {
        const int t = int(p[rType]);
        if (t != tNonLin && t != tReverse) return m;
        const double len = clampd(p[rDecay], 0.05, 2.0) * (0.7 + 0.6 * clampd(p[rSize], 0, 100) / 100.0);
        // al massimo due gruppi di ingressi (pari e dispari): con 16 canali 2 x 16 percorsi invece di 16 x 16
        const int G = std::min(nF, 2);
        m.resize(size_t(G));
        for (int f = 0; f < G; ++f)
            for (int o = 0; o < nO; ++o) {
                if (lay.wetGain[size_t(o)] <= 0) continue;
                auto h = velvet(fs, len, unsigned(77 + 1000 * t + 31 * f + o), t, p[rAttack], p[rTreble], p[rDiffusion]);
                const float g = float(lay.wetGain[size_t(o)] / std::sqrt(double(nF)));
                for (auto& x : h) x *= g;
                m[size_t(f)][size_t(o)] = std::move(h);
            }
        return m;
    }
    if (!ir || ir->ch.empty()) return m;
    // 1. ricampionamento
    std::vector<std::vector<float>> chs;
    chs.reserve(ir->ch.size());
    // SIZE: l'impulso si allunga o si accorcia (e scende o sale di tono, come un nastro)
    const double sizeK = clampd(p[rIrSize], 50, 200) / 100.0;
    const double ratio = ir->fs / fs / sizeK;
    for (const auto& c : ir->ch) chs.push_back(std::fabs(ratio - 1) < 1e-6 ? c : resample(c, ratio));
    const int S = ir->sources;
    int M = ir->mics;
    // 2. percorsi: sorgente s -> ingresso s % nF; microfono per l'uscita o
    const bool ambi = lay.fmt == Fmt::Ambi1 || lay.fmt == Fmt::Ambi2 || lay.fmt == Fmt::Ambi3;
    std::vector<int> outs;
    for (int o = 0; o < nO; ++o) if (lay.wetGain[size_t(o)] > 0) outs.push_back(o);
    if (ir->routingChosen && (ir->routing == "ambix" || ir->routing == "fuma") && !ambi && S == 1 && M == 4) {
        // file dichiarato B-format su un'uscita ad altoparlanti: un microfono cardioide virtuale verso ogni altoparlante
        std::vector<std::vector<float>> dec;
        for (int o : outs) {
            double az, el;
            speakerDir(lay.fmt, o, nO, az, el);
            const float gx = float(0.5 * std::cos(az) * std::cos(el)), gy = float(0.5 * std::sin(az) * std::cos(el)), gz = float(0.5 * std::sin(el));
            std::vector<float> h(chs[0].size());
            for (size_t i = 0; i < h.size(); ++i) h[i] = 0.5f * chs[0][i] + gy * chs[1][i] + gz * chs[2][i] + gx * chs[3][i];
            dec.push_back(std::move(h));
        }
        chs = std::move(dec);
        M = int(chs.size());
    }
    for (int s = 0; s < S; ++s) {
        const int f = s % nF;
        for (size_t oi = 0; oi < outs.size(); ++oi) {
            const int o = outs[oi];
            const int mic = M == int(outs.size()) ? int(oi) : M == nO ? o : int(oi) % M;
            const auto& src = chs[size_t(s * M + mic)];
            auto& dst = m[size_t(f)][size_t(o)];
            if (dst.size() < src.size()) dst.resize(src.size(), 0.f);
            for (size_t k = 0; k < src.size(); ++k) dst[k] += src[k];
        }
    }
    // stessa sorgente su piu' ingressi (IR mono-sorgente con ingresso stereo): ogni ingresso la sente. Gli ingressi con
    // la stessa risposta (f % S) si sommano prima della convoluzione: una sola convoluzione per gruppo, risultato
    // identico (16 ingressi su una IR a una sorgente: 16 percorsi invece di 256, e 16 volte meno memoria)
    const int G = S < nF ? S : nF;
    if (G < nF) m.resize(size_t(G));
    auto feedsIn = [&](int g) { return nF / G + (g < nF % G ? 1 : 0); };   // ingressi che finiscono nel gruppo g
    const double feedScale = 1.0 / std::sqrt(double(std::max(1, nF / std::max(1, std::min(S, nF)))));
    // 3. normalizzazione sull'energia originale (media sulle uscite)
    // sull'energia pesata come la sente l'orecchio: un impulso pieno di bassi non suona piu' forte degli altri
    double E = 0; int nE = 0;
    for (int o : outs) {
        double e = 0;
        for (int f = 0; f < G; ++f) {
            const auto& h = m[size_t(f)][size_t(o)];
            double eh = 0;
            for (float x : h) eh += double(x) * x;
            if (eh > 0) e += feedsIn(f) * eh * loudRatio(h, fs) / kLoudRef;
        }
        E += e; ++nE;
    }
    double norm = feedScale / std::sqrt(std::max(1e-12, E / std::max(1, nE)));
    // 4. inizio comune (taglia il silenzio prima del suono diretto, conserva i tempi fra i canali)
    size_t onset = size_t(-1);
    for (auto& row : m) for (auto& h : row) if (!h.empty()) onset = std::min(onset, onsetIndex(h));
    if (onset == size_t(-1)) return m;
    size_t cut = onset > size_t(0.0005 * fs) ? onset - size_t(0.0005 * fs) : 0;
    // livello e inizio non automatici: il diretto non e' piu' all'inizio della risposta ma 'lead' campioni dopo
    size_t pad = 0, lead = 0;
    const int level = int(p[rIrLevel]);
    const bool asMeasured = level == lvMeasured;
    if (asMeasured || (level == lvPlace && ir->place.count > 0)) {
        const double feeds = double(nF) / std::max(1, std::min(S, nF));      // ingressi che alimentano ogni sorgente
        const double rateK = ir->fs / fs / std::sqrt(sizeK);                 // stesso guadagno del filtro a un'altra frequenza
        if (asMeasured) {   // guadagno unitario: un segnale uguale su tutti gli ingressi esce convoluto con la IR com'e'
            norm = rateK / feeds;
            lead = cut; cut = 0;
        } else {            // un guadagno solo per il luogo: la posizione piu' forte suona come in Auto, le altre restano sotto
            const auto& pl = ir->place;
            norm = rateK * std::pow(10.0, -pl.undoDb / 20.0) / std::sqrt(std::max(1e-18, feeds * feeds * S * pl.loud * 48000.0 / fs));
            const long from = std::lround((pl.start - pl.lead) * sizeK * fs), was = long(cut);
            if (from >= 0) cut = std::min(size_t(from), cut); else { cut = 0; pad = size_t(std::min<long>(-from, long(fs))); }
            lead = size_t(was - long(cut)) + pad;
        }
    }
    // 5. forma: decadimento per banda, lunghezza, attack, early/late
    const double irDecay = clampd(p[rIrDecay], 0.25, 2.0), bass = clampd(p[rBass], 0.25, 4), treble = clampd(p[rTreble], 0.1, 2);
    const double lenPct = clampd(p[rIrLength], 5, 100) / 100.0;
    const double attack = clampd(p[rAttack], 0, 100) / 100.0;
    const double eG = dbLin(p[rEarly]), lG = dbLin(p[rLate]);
    const bool reshape = std::fabs(irDecay - 1) > 1e-3 || std::fabs(bass - 1) > 1e-3 || std::fabs(treble - 1) > 1e-3;
    double rtB[kBands];
    for (int b = 0; b < kBands; ++b) rtB[b] = sizeK * (ir->rtBand[b] > 0.05 ? ir->rtBand[b] : (ir->rt > 0.05 ? ir->rt : 1.0));
    auto bandMult = [&](int b) {
        // bassi fino a 250 Hz, alti da 4 kHz; 500 Hz e 2 kHz a meta' strada
        static const double wl[kBands] = {1, 1, 1, 1, 0.5, 0, 0, 0, 0, 0};
        static const double wh[kBands] = {0, 0, 0, 0, 0, 0, 0.5, 1, 1, 1};
        return irDecay * std::pow(bass, wl[b]) * std::pow(treble, wh[b]);
    };
    for (auto& row : m)
        for (auto& h : row) {
            if (h.empty()) continue;
            h.erase(h.begin(), h.begin() + long(std::min(cut, h.size())));
            for (auto& x : h) x = float(x * norm);
            if (pad) h.insert(h.begin(), pad, 0.f);
            if (reshape) {
                auto bands = octaveSplit(h, fs);
                std::fill(h.begin(), h.end(), 0.f);
                for (int b = 0; b < kBands && b < int(bands.size()); ++b) {
                    const double k = bandMult(b);
                    const double rate = 6.907755 / rtB[b] * (1.0 / k - 1.0);  // ln(1000)/RT * (1/k - 1)
                    const auto& bb = bands[size_t(b)];
                    for (size_t i = 0; i < h.size(); ++i) {
                        const double t = std::max(0.0, (double(i) - double(lead)) / fs - 0.005);
                        const double g = std::exp(std::min(-rate * t, 6.9));  // al massimo +60 dB
                        h[i] += float(bb[i] * g);
                    }
                }
            }
            // lunghezza (dissolvenza finale del 10 %, al massimo 300 ms)
            const bool whole = asMeasured && lenPct > 0.9999;   // come misurata: nessuna dissolvenza finale, neppure un campione in meno
            const size_t body = h.size() - std::min(lead, h.size());
            size_t L = std::max<size_t>(size_t(0.02 * fs), size_t(double(body) * lenPct)) + lead;
            L = std::min(L, h.size());
            // coda inutile oltre -110 dB del picco
            if (!whole) {
                float pk = 0; for (float x : h) pk = std::max(pk, std::fabs(x));
                const float thr = pk * 3e-6f;
                size_t e = L;
                while (e > size_t(0.05 * fs) + lead && std::fabs(h[e - 1]) < thr) --e;
                L = std::min(L, e + size_t(0.01 * fs));
                L = std::min(L, h.size());
            }
            h.resize(L);
            const size_t fade = std::min<size_t>(size_t(0.3 * fs), std::max<size_t>(16, (L - std::min(lead, L)) / 10));
            if (!whole) for (size_t i = 0; i < fade && i < L; ++i) h[L - 1 - i] *= float(0.5 - 0.5 * std::cos(kPi * double(i) / double(fade)));
            // early (fino a 70 ms) / late (da 90 ms); con IR Parts su Split ci pensa splitParts, qui sotto
            if (p[rIrParts] < 0.5 && (std::fabs(eG - 1) > 1e-6 || std::fabs(lG - 1) > 1e-6)) {
                const size_t a = size_t(0.07 * fs) + lead, b = size_t(0.09 * fs) + lead;
                for (size_t i = 0; i < L; ++i) {
                    const double w = i <= a ? 0.0 : i >= b ? 1.0 : double(i - a) / double(b - a);
                    h[i] *= float(eG * (1 - w) + lG * w);
                }
            }
        }
    if (p[rIrParts] > 0.5) splitParts(m, p, *ir, fs, lead, sizeK, ambi, !asMeasured);
    for (auto& row : m)
        for (auto& h : row) {
            if (h.empty()) continue;
            const size_t L = h.size();
            // REVERSE: la coda cresce verso il suono diretto; 3 ms di dissolvenza sul picco finale (niente clic)
            if (p[rIrReverse] > 0.5) {
                std::reverse(h.begin(), h.end());
                const size_t f2 = std::min<size_t>(L, size_t(0.003 * fs));
                for (size_t i = 0; i < f2; ++i) h[L - 1 - i] *= float(double(i) / double(f2));
            }
            // attack: dissolvenza d'ingresso fino a 300 ms (anche sull'impulso al contrario)
            if (attack > 0.001) {
                const size_t ta = size_t(attack * 0.3 * fs), l0 = p[rIrReverse] > 0.5 ? 0 : lead;   // dall'arrivo del diretto
                for (size_t i = 0; i < ta && i + l0 < L; ++i) h[i + l0] *= float(std::pow(double(i) / double(ta), 1.5));
            }
        }
    // LFE e canali spenti restano vuoti
    for (auto& row : m)
        for (int o = 0; o < nO; ++o)
            if (lay.wetGain[size_t(o)] <= 0) row[size_t(o)].clear();
    (void)ambi;
    return m;
}

std::unique_ptr<Convolver> Reverb::build(const RevParams& p, const IrData* ir, double fs, const Layout& lay, bool threaded) {
    if (!needsConvolver(p)) return nullptr;
    auto m = shapedIr(p, ir, fs, lay);
    bool any = false;
    for (auto& row : m) for (auto& h : row) if (!h.empty()) any = true;
    if (!any) return nullptr;
    return std::make_unique<Convolver>(m, int(m.size()), lay.channels, threaded);   // un ingresso per gruppo
}

bool Reverb::offer(std::unique_ptr<Convolver> c) {
    Convolver* expected = nullptr;
    Convolver* raw = c.get();
    if (!pending_.compare_exchange_strong(expected, raw)) return false;
    c.release();
    return true;
}

void Reverb::replacePending(std::unique_ptr<Convolver> c) { delete pending_.exchange(c.release()); }

void Reverb::dropConvolver() { dropReq_.store(true); }

void Reverb::collect() {
    delete retired_.exchange(nullptr);
}

void Reverb::process(float* const* ch, int n) {
    Out& o = *out_;
    const int nO = lay_.channels, nF = int(lay_.feeds.size());
    o.act.tgt = (!bypass_ && p_[rActive] > 0.5) ? 1.0 : 0.0;
    for (int done = 0; done < n;) {
        const int len = std::min(n - done, maxBlock_);
        // convolutore in arrivo o da togliere
        if (!old_ && retired_.load() == nullptr) {
            if (Convolver* nc = pending_.exchange(nullptr)) {
                if (processed_ == 0) {   // niente ancora suonato: il nuovo entra intero e quello di prima si toglie
                    if (cur_) retired_.store(cur_);
                    cur_ = nc; fadePos_ = xIn_;
                } else { old_ = cur_; cur_ = nc; fadePos_ = 0; }
            } else if (dropReq_.exchange(false) && cur_) {
                old_ = cur_; cur_ = nullptr; fadePos_ = 0;
            }
        }
        double ipk = 0;
        for (int c = 0; c < nO; ++c) {
            std::memcpy(dry_[size_t(c)].data(), ch[c] + done, size_t(len) * sizeof(float));
            for (int i = 0; i < len; ++i) ipk = std::max(ipk, double(std::fabs(ch[c][done + i])));
        }
        // segnale che entra nello spazio: INPUT EQ, eco (parallelo o dentro), spectral (prima)
        for (int f = 0; f < nF; ++f) std::memcpy(feed_[size_t(f)].data(), ch[lay_.feeds[size_t(f)]] + done, size_t(len) * sizeof(float));
        eq_->process(pFeed_.data(), nF, len);
        echo_->set(p_, bpm_);   // il tempo della DAW puo' cambiare anche senza parametri nuovi
        const bool echoPre = echo_->on() && echo_->route() != echoAfterReverb && nF > 0;
        if (echoPre) {
            echo_->process(pFeed_.data(), pFx_.data(), nF, len, feedPairs_);
            if (echo_->route() == echoIntoReverb)
                for (int f = 0; f < nF; ++f) {
                    float* y = feed_[size_t(f)].data();
                    const float* e = fx_[size_t(f)].data();
                    for (int i = 0; i < len; ++i) y[i] += e[i];
                }
        }
        if (spec_->on() && spec_->position() == specBefore && nF > 0) {
            spec_->process(pFeed_.data(), pFx2_.data(), nF, len);
            for (int f = 0; f < nF; ++f) {
                float* y = feed_[size_t(f)].data();
                const float* e = fx2_[size_t(f)].data();
                for (int i = 0; i < len; ++i) y[i] += e[i];
            }
        }
        // pre-delay sui canali che alimentano il riverbero
        // salto grande (oltre 3 ms, anche dal cambio di macchina): dissolvenza di 30 ms tra la testa di prima e quella
        // nuova, invece di una scivolata che farebbe salire e scendere l'intonazione; i passi piccoli scivolano
        if (o.preXf == 0 && std::fabs(o.preTgt - o.preD) > 0.003 * fs_) {
            o.preOld = o.preD; o.preD = o.preTgt;
            o.preXfLen = std::max(1, int(0.03 * fs_)); o.preXf = o.preXfLen;
        }
        const int pxf0 = o.preXf;
        for (int f = 0; f < nF; ++f) {
            float* y = feed_[size_t(f)].data();
            Line& pl = o.ch[size_t(f)].pre;
            double pd = o.preD;
            int pxf = pxf0;
            for (int i = 0; i < len; ++i) {
                if (pxf == 0) pd += 0.001 * (o.preTgt - pd);
                const float x = y[i];
                pl.push(x);
                double v = pd < 1.0 ? x : pl.frac(pd + 1.0);
                if (pxf > 0) {
                    const double a = 0.5 - 0.5 * std::cos(kPi * double(o.preXfLen - pxf) / o.preXfLen);
                    v = a * v + (1 - a) * (o.preOld < 1.0 ? x : pl.frac(o.preOld + 1.0));
                    --pxf;
                }
                y[i] = float(v);
            }
            if (f == nF - 1) o.preD = pd;
        }
        o.preXf = std::max(0, pxf0 - len);
        if (nF == 0) o.preD = o.preTgt;
        // cambio di tipo: la coda si spegne in 20 ms, poi si riparte puliti
        if (retune_ && o.wetMute.cur < 0.002) {
            algo_->update(p_, true);
            algo_->clear();
            algo_->rampIn();
            o.wetMute.tgt = 1;
            retune_ = false;
        }
        // tipo e motore che suonano: durante la dissolvenza di un cambio restano quelli di prima (un percorso che
        // cambia mentre l'uscita e' ancora aperta fa click), poi diventano i nuovi
        if (!retune_) { runEng_ = int(p_[rEngine]); runType_ = int(p_[rType]); }
        const int eng = runEng_, type = runType_;
        const bool hybrid = eng == kHybrid;
        // in HYBRID la stanza e' gia' la convoluzione: Non-Lin e Reverse dell'algoritmo diventano Hall
        const int atype = hybrid && (type == tNonLin || type == tReverse) ? int(tHall) : type;
        const bool algoOn = eng != kIr;
        const bool fdn = algoOn && atype <= tAmbience;
        const bool er = algoOn && atype != tPlate && atype != tSpring && atype != tNonLin && atype != tReverse;
        const bool spring = algoOn && atype == tSpring;
        // convolutore (stanza in IR e HYBRID, Non-Lin e Reverse negli algoritmi): uscita in hyb_
        const bool useConv = eng != kAlgo || type == tNonLin || type == tReverse;
        for (auto& w : hyb_) std::fill(w.begin(), w.begin() + len, 0.f);
        m_.convActive = cur_ != nullptr;
        if (cur_ || old_) {
            // Cambio di convolutore senza click e senza buchi: l'INGRESSO passa dal vecchio al nuovo in 30 ms (il nuovo
            // si riempie da solo, il vecchio smette di ricevere), la coda del vecchio continua a suonare per 250 ms e
            // poi sfuma in 50 ms. Mai un convolutore che parte con un suono gia' in corso.
            auto run = [&](Convolver* c, float* const* in, double g0, double g1) {
                if (!c) return;
                const int G = c->inputs();
                if (G < 1 || G > nF || c->outputs() != nO) return;
                if (G < nF) {   // ingressi con la stessa risposta: sommati per gruppo (f % G)
                    for (int g = 0; g < G; ++g) std::memcpy(grp_[size_t(g)].data(), in[g], size_t(len) * sizeof(float));
                    for (int f = G; f < nF; ++f) { float* d = grp_[size_t(f % G)].data(); const float* x = in[f]; for (int i = 0; i < len; ++i) d[i] += x[i]; }
                    c->process(pGrp_.data(), pWet2_.data(), len);
                } else c->process(in, pWet2_.data(), len);
                if (!useConv) return;
                for (int k = 0; k < nO; ++k) {
                    float* w = hyb_[size_t(k)].data();
                    const float* v = wet2_[size_t(k)].data();
                    if (g0 == 1 && g1 == 1) for (int i = 0; i < len; ++i) w[i] += v[i];
                    else for (int i = 0; i < len; ++i) w[i] += float(v[i] * (g0 + (g1 - g0) * double(i) / len));
                }
            };
            const int inX = xIn_, hold = xHold_, outX = fadeLen_;
            if (old_ || fadePos_ < inX) {
                for (int f = 0; f < nF; ++f) {
                    const float* x = feed_[size_t(f)].data();
                    float* a = rampIn_[size_t(f)].data();
                    float* b = convIn_[size_t(f)].data();
                    for (int i = 0; i < len; ++i) {
                        const int t = fadePos_ + i;
                        const double r = t >= inX ? 1.0 : 0.5 - 0.5 * std::cos(kPi * double(t) / inX);
                        a[i] = float(x[i] * r);
                        b[i] = float(x[i] * (1.0 - r));
                    }
                }
                run(cur_, pRampIn_.data(), 1, 1);
                if (old_) {
                    auto og = [&](int t) { return t < inX + hold ? 1.0 : std::max(0.0, 1.0 - double(t - inX - hold) / outX); };
                    run(old_, pConvIn_.data(), og(fadePos_), og(fadePos_ + len));
                }
                fadePos_ += len;
                if (old_ && fadePos_ >= inX + hold + outX) {
                    Convolver* expected = nullptr;
                    if (retired_.compare_exchange_strong(expected, old_)) old_ = nullptr;
                }
            } else {
                run(cur_, pFeed_.data(), 1, 1);
            }
        }
        if (hybrid) {
            // stanza e algoritmo: in parallelo sullo stesso ingresso, o la stanza dentro l'algoritmo (serie);
            // BLEND a potenza costante, 0 solo stanza, 100 solo algoritmo
            // cambio di percorso: l'ingresso dell'algoritmo passa da uno all'altro in 30 ms (la coda continua)
            const double rT = int(p_[rRoute]) == routeSerial ? 1.0 : 0.0, r0 = routeCur_, rStep = 1.0 / (0.03 * fs_);
            double rEnd = r0 < rT ? std::min(rT, r0 + rStep * len) : std::max(rT, r0 - rStep * len);
            if (r0 == 0 && rT == 0) {
                algo_->process(pFeed_.data(), pWet_.data(), len, fdn, er, spring, o.early, o.late);
            } else {
                for (int f = 0; f < nF; ++f) {
                    const float* a = feed_[size_t(f)].data();
                    const float* h = hyb_[size_t(lay_.feeds[size_t(f)])].data();
                    float* y = convIn_[size_t(f)].data();
                    double r = r0;
                    for (int i = 0; i < len; ++i) {
                        r = r < rT ? std::min(rT, r + rStep) : std::max(rT, r - rStep);
                        const double e = r * r * (3 - 2 * r);
                        y[i] = float(a[i] * (1 - e) + h[i] * e);
                    }
                }
                algo_->process(pConvIn_.data(), pWet_.data(), len, fdn, er, spring, o.early, o.late);
            }
            routeCur_ = rEnd;
            // BLEND scivola (~20 ms)
            const double b1 = clampd(p_[rBlend], 0, 100) / 100.0, bK = 1.0 - std::exp(-1.0 / (0.02 * fs_));
            double bEnd = blendCur_;
            for (int k = 0; k < nO; ++k) {
                float* w = wet_[size_t(k)].data();
                const float* v = hyb_[size_t(k)].data();
                double b = blendCur_;
                for (int i = 0; i < len; ++i) {
                    b += bK * (b1 - b);
                    w[i] = float(w[i] * std::sin(0.5 * kPi * b) * kHybridAlgoGain + v[i] * std::cos(0.5 * kPi * b));
                }
                bEnd = b;
            }
            blendCur_ = std::fabs(bEnd - b1) < 1e-5 ? b1 : bEnd;
        } else {
            if (algoOn) algo_->process(pFeed_.data(), pWet_.data(), len, fdn, er, spring, o.early, o.late);
            else {
                for (auto& w : wet_) std::fill(w.begin(), w.begin() + len, 0.f);
                for (int i = 0; i < len; ++i) { o.early.next(); o.late.next(); }
            }
            if (useConv && (cur_ || old_)) {
                const double cg = eng == kIr ? 1.0 : o.late.tgt;
                for (int k = 0; k < nO; ++k) {
                    float* w = wet_[size_t(k)].data();
                    const float* v = hyb_[size_t(k)].data();
                    for (int i = 0; i < len; ++i) w[i] += float(v[i] * cg);
                }
            }
            blendCur_ = clampd(p_[rBlend], 0, 100) / 100.0;
        }
        // eco in parallelo o dentro: le ripetizioni si sentono anche da sole
        if (echoPre)
            for (int f = 0; f < nF; ++f) {
                float* w = wet_[size_t(lay_.feeds[size_t(f)])].data();
                const float* e = fx_[size_t(f)].data();
                for (int i = 0; i < len; ++i) w[i] += e[i];
            }
        // eco dopo il riverbero, poi spectral dopo il riverbero
        if (echo_->on() && echo_->route() == echoAfterReverb) {
            echo_->process(pWet_.data(), pFx_.data(), nO, len, lay_.pairs);
            for (int c = 0; c < nO; ++c) {
                float* w = wet_[size_t(c)].data();
                const float* e = fx_[size_t(c)].data();
                for (int i = 0; i < len; ++i) w[i] += e[i];
            }
        }
        if (spec_->on() && spec_->position() == specAfter) {
            const int ns = std::min(nO, 16);
            spec_->process(pWet_.data(), pFx2_.data(), ns, len);
            for (int c = 0; c < ns; ++c) {
                float* w = wet_[size_t(c)].data();
                const float* e = fx2_[size_t(c)].data();
                for (int i = 0; i < len; ++i) w[i] += e[i];
            }
        }
        // uscita: era, EQ, width, duck, mix
        double wpk = 0, opk = 0;
        for (int i = 0; i < len; ++i) {
            // inviluppo d'ingresso per il duck
            double x = 0;
            for (int f = 0; f < nF; ++f) x = std::max(x, double(std::fabs(ch[lay_.feeds[size_t(f)]][done + i])));
            o.env = x > o.env ? x + o.envA * (o.env - x) : x + o.envR * (o.env - x);
        }
        double duckTarget = 1.0;
        if (o.duckDb > 0.01) {
            const double envDb = o.env > 1e-9 ? 20 * std::log10(o.env) : -180;
            const double amt = clampd((envDb + 40.0) / 30.0, 0, 1);  // da -40 a -10 dBFS sale tutta l'attenuazione
            duckTarget = std::pow(10.0, -o.duckDb * amt / 20.0);
        }
        o.duckG.tgt = duckTarget;
        m_.duckDb = 20 * std::log10(std::max(1e-6, o.duckG.cur));
        auto stage = [](Out::Stage& st, const Out::Flags& f, double v) {
            if (f.machBw) v = st.machB.run(st.machA.run(v));
            if (f.machQ > 0) v = std::round(v / f.machQ) * f.machQ;   // conversione d'epoca: la coda finisce a gradini
            if (f.era == eVintage) { v = st.eraA.run(v); v = std::tanh(v * 1.2) / 1.2; }
            else if (f.era == eLoFi) {
                v = st.eraA.run(v);
                if (++st.holdN >= f.holdLen) { st.holdN = 0; st.hold = float(std::round(v * 2048.0) / 2048.0); }
                v = st.eraB.run(st.hold);
            }
            if (f.lowCut) v = st.hp.run(v);
            if (f.highCut) v = st.lp.run(v);
            return v;
        };
        const int xf0 = o.xf;
        for (int c = 0; c < nO; ++c) {
            Out::Ch& oc = o.ch[size_t(c)];
            float* w = wet_[size_t(c)].data();
            int xf = xf0;
            for (int i = 0; i < len; ++i) {
                double v = stage(oc, o.cur, w[i]);
                if (xf > 0) {   // dissolvenza in ampiezza a coseno rialzato: le due catene sono coerenti
                    const double a = 0.5 - 0.5 * std::cos(kPi * double(o.xfLen - xf) / o.xfLen);
                    v = a * v + (1 - a) * stage(oc.old, o.old, w[i]);
                    --xf;
                }
                w[i] = float(v);
            }
        }
        o.xf = std::max(0, xf0 - len);
        // width: coppie (M/S) o ambisonics (ordini alti)
        const bool ambi = lay_.fmt == Fmt::Ambi1 || lay_.fmt == Fmt::Ambi2 || lay_.fmt == Fmt::Ambi3;
        for (int i = 0; i < len; ++i) {
            const double wd = o.width.next(), wm = o.wetMute.next(), dg = o.duckG.next();
            const double mix = o.mix.next(), og = o.out.next(), act = o.act.next();
            if (ambi) {
                for (int c = 1; c < nO; ++c) wet_[size_t(c)][size_t(i)] *= float(std::min(1.0, wd));
            } else {
                for (auto& pr : lay_.pairs) {
                    float& l = wet_[size_t(pr.first)][size_t(i)];
                    float& r = wet_[size_t(pr.second)][size_t(i)];
                    const double mm = 0.5 * (l + r), ss = 0.5 * (l - r) * wd;
                    l = float(mm + ss); r = float(mm - ss);
                }
            }
            const double dryG = std::min(1.0, 2.0 * (1.0 - mix)), wetG = std::min(1.0, 2.0 * mix) * wm * dg;
            for (int c = 0; c < nO; ++c) {
                const double d = dry_[size_t(c)][size_t(i)];
                const double wv = wet_[size_t(c)][size_t(i)] * wetG;
                wpk = std::max(wpk, std::fabs(wv));
                const double y = (lay_.wetGain[size_t(c)] > 0 ? d * dryG + wv : d) * og;
                const double out = act * y + (1 - act) * d;
                ch[c][done + i] = float(out);
                opk = std::max(opk, std::fabs(out));
            }
        }
        m_.inPeakDb = ipk > 1e-12 ? 20 * std::log10(ipk) : -240;
        m_.outPeakDb = opk > 1e-12 ? 20 * std::log10(opk) : -240;
        m_.wetPeakDb = wpk > 1e-12 ? 20 * std::log10(wpk) : -240;
        done += len;
        processed_ += len;
    }
}

void renderReverb(std::vector<std::vector<float>>& ch, double fs, const RevParams& p, const Layout& lay, const IrData* ir, int block, double bpm) {
    Reverb r;
    r.setTempo(bpm);
    r.setParams(p);
    r.prepare(fs, lay, block);
    if (auto c = Reverb::build(p, ir, fs, lay, false)) {
        r.offer(std::move(c));
    }
    std::vector<float*> ptr(ch.size());
    const size_t n = ch.empty() ? 0 : ch[0].size();
    for (size_t off = 0; off < n; off += size_t(block)) {
        const int len = int(std::min<size_t>(size_t(block), n - off));
        for (size_t c = 0; c < ch.size(); ++c) ptr[c] = ch[c].data() + off;
        r.process(ptr.data(), len);
        r.collect();
    }
}

}  // namespace navata
