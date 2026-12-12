// FCP NAVATA - prove del riverbero: FFT, convoluzione a latenza zero (esatta, a qualsiasi blocco, con e senza thread),
// tempi di riverbero degli algoritmi per banda, stabilita' (30 s, freeze), uscite scorrelate, multicanale
// (5.1 con LFE asciutto, ambisonics), risposta misurata (Decay, Treble, Length), Non-Lin, mix e consumo di CPU.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "navata/Acoustics.h"
#include "navata/Convolver.h"
#include "navata/Effects.h"
#include "navata/Fft.h"
#include "navata/Jnd.h"
#include "navata/Measure.h"
#include "navata/Library.h"
#include "navata/Reverb.h"

using namespace navata;

static int fails = 0, passes = 0;
static void check(bool ok, const std::string& what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what.c_str());
    (ok ? passes : fails)++;
}
static std::string f2(double v) { char b[64]; std::snprintf(b, sizeof b, "%.3g", v); return b; }
static const double kFs = 48000;

static std::vector<float> noise(size_t n, unsigned seed, double amp = 0.3) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> g(0, amp);
    std::vector<float> x(n);
    for (auto& v : x) v = float(g(rng));
    return x;
}
static double errDb(const std::vector<float>& a, const std::vector<float>& b, size_t n) {
    double e = 0, s = 0;
    for (size_t i = 0; i < n; ++i) { const double d = double(a[i]) - b[i]; e += d * d; s += double(b[i]) * b[i]; }
    return 10 * std::log10(std::max(1e-30, e) / std::max(1e-30, s));
}

// T60 di una banda della risposta (T30, o T20 se la coda e' corta)
static double rtBand(const std::vector<float>& h, int band) {
    auto b = octaveSplit(h, kFs);
    const size_t t0 = onsetIndex(h);
    Params p = analyze(b[size_t(band)], t0, kFs);
    return p.t30Valid ? p.t30 : p.t20Valid ? p.t20 : 0.0;
}

// risposta all'impulso di un riverbero (mix 100 %, solo coda)
static std::vector<std::vector<float>> impulse(RevParams p, const Layout& lay, double sec, const IrData* ir = nullptr) {
    p[rMix] = 100;
    p[rPreDelay] = 0;
    std::vector<std::vector<float>> ch(size_t(lay.channels), std::vector<float>(size_t(sec * kFs), 0.f));
    for (int f : lay.feeds) ch[size_t(f)][0] = 1.f;
    renderReverb(ch, kFs, p, lay, ir, 256);
    return ch;
}

static void testFft() {
    std::printf("FFT reale\n");
    RealFft f(256);
    auto x = noise(256, 1);
    std::vector<float> re(129), im(129), y(256);
    f.forward(x.data(), re.data(), im.data());
    double e = 0;
    for (int k = 0; k <= 128; k += 7) {
        double dr = 0, di = 0;
        for (int n = 0; n < 256; ++n) { dr += x[size_t(n)] * std::cos(2 * M_PI * k * n / 256); di -= x[size_t(n)] * std::sin(2 * M_PI * k * n / 256); }
        e = std::max(e, std::hypot(dr - re[size_t(k)], di - im[size_t(k)]));
    }
    check(e < 1e-3, "spettro uguale alla DFT diretta (errore " + f2(e) + ")");
    f.inverse(re.data(), im.data(), y.data());
    check(errDb(y, x, 256) < -120, "andata e ritorno (" + f2(errDb(y, x, 256)) + " dB)");
}

static void testConvolver() {
    std::printf("Convoluzione a latenza zero\n");
    // risposta lunga (tutte e quattro le fasce), 2 ingressi x 2 uscite
    const size_t L = 150000;
    std::vector<std::vector<std::vector<float>>> ir(2, std::vector<std::vector<float>>(2));
    for (int i = 0; i < 2; ++i)
        for (int o = 0; o < 2; ++o) {
            ir[size_t(i)][size_t(o)] = noise(L, unsigned(10 + i * 2 + o), 0.1);
            for (size_t k = 0; k < L; ++k) ir[size_t(i)][size_t(o)][k] *= float(std::exp(-double(k) / 30000.0));
        }
    ir[1][0].clear();  // un percorso assente
    const size_t N = 220000;
    auto a = noise(N, 3), b = noise(N, 4);
    std::vector<float> ref0(N, 0.f), ref1(N, 0.f);
    {
        auto c00 = convolve(a, ir[0][0]), c01 = convolve(a, ir[0][1]), c11 = convolve(b, ir[1][1]);
        for (size_t k = 0; k < N; ++k) { ref0[k] = c00[k]; ref1[k] = c01[k] + c11[k]; }
    }
    for (int thr = 0; thr < 2; ++thr)
        for (int blk : {37, 512, 4096}) {
            Convolver cv(ir, 2, 2, thr == 1);
            std::vector<float> y0(N), y1(N);
            for (size_t off = 0; off < N; off += size_t(blk)) {
                const int n = int(std::min<size_t>(size_t(blk), N - off));
                const float* in[2] = {a.data() + off, b.data() + off};
                float* out[2] = {y0.data() + off, y1.data() + off};
                cv.process(in, out, n);
            }
            const double e0 = errDb(y0, ref0, N), e1 = errDb(y1, ref1, N);
            check(e0 < -90 && e1 < -90, std::string(thr ? "con thread" : "senza thread") + ", blocchi da " + std::to_string(blk) +
                                            ": uguale alla convoluzione diretta (" + f2(e0) + " / " + f2(e1) + " dB)");
        }
    // latenza zero: impulso unitario -> uscita identica all'ingresso
    std::vector<std::vector<std::vector<float>>> d(1, std::vector<std::vector<float>>(1, std::vector<float>(3000, 0.f)));
    d[0][0][0] = 1.f;
    Convolver cv(d, 1, 1, false);
    auto x = noise(5000, 9);
    std::vector<float> y(5000);
    const float* in[1] = {x.data()};
    float* out[1] = {y.data()};
    cv.process(in, out, 5000);
    check(errDb(y, x, 5000) < -120, "nessun ritardo (impulso al campione 0)");
}

static void testAlgo() {
    std::printf("Algoritmi\n");
    const Layout st = layoutFor(2);
    for (int t : {tHall, tPlate, tRoom, tChamber, tChurch, tAmbience}) {
        RevParams p;
        p[rType] = t;
        p[rDecay] = t == tAmbience ? 1.0 : t == tChurch ? 5.0 : 2.2;
        p[rChorus] = 0;
        const double sec = p[rDecay] * 2.2 + 0.5;
        auto ir = impulse(p, st, sec);
        const double r1k = rtBand(ir[0], 5);
        check(std::fabs(r1k / p[rDecay] - 1) < 0.15, std::string(typeName(t)) + ": T60 a 1 kHz " + f2(r1k) + " s (Decay " + f2(p[rDecay]) + " s)");
        double eL = 0, eR = 0, lr = 0;
        const size_t a = size_t(0.1 * kFs);
        for (size_t k = a; k < ir[0].size(); ++k) { eL += double(ir[0][k]) * ir[0][k]; eR += double(ir[1][k]) * ir[1][k]; lr += double(ir[0][k]) * ir[1][k]; }
        const double rho = lr / std::sqrt(eL * eR + 1e-30);
        check(std::fabs(rho) < 0.3, std::string(typeName(t)) + ": sinistra e destra scorrelate (" + f2(rho) + ")");
        double E = 0;
        for (auto& c : ir) for (float v : c) E += double(v) * v;
        std::printf("        energia della risposta (per canale) %.2f dB\n", 10 * std::log10(E / 2));
    }
    // bassi e alti per banda
    {
        RevParams p;
        p[rType] = tHall; p[rDecay] = 3; p[rBass] = 1.5; p[rTreble] = 0.5; p[rChorus] = 0;
        auto ir = impulse(p, st, 8);
        const double r125 = rtBand(ir[0], 2), r1k = rtBand(ir[0], 5), r8k = rtBand(ir[0], 8);
        check(r125 > r1k * 1.35, "Bass 1,5x: i bassi durano di piu' (" + f2(r125) + " s contro " + f2(r1k) + " s)");
        check(r8k < r1k * 0.5, "Treble 0,5x: gli alti si spengono prima (" + f2(r8k) + " s)");
    }
    // stabilita': Decay 30 s, Size e Chorus al massimo, poi Freeze
    {
        RevParams p;
        p[rType] = tChurch; p[rDecay] = 30; p[rSize] = 100; p[rChorus] = 100; p[rMix] = 100;
        const Layout lay = layoutFor(2);
        Reverb r;
        r.setParams(p);
        r.prepare(kFs, lay, 512);
        auto x = noise(size_t(kFs * 2), 5, 0.2);
        std::vector<float> L(512), R(512);
        double pk = 0;
        bool finite = true;
        for (int blk = 0; blk < int(kFs * 40 / 512); ++blk) {
            for (int i = 0; i < 512; ++i) { const size_t k = size_t(blk * 512 + i); L[size_t(i)] = R[size_t(i)] = k < x.size() ? x[k] : 0.f; }
            if (blk == int(kFs * 10 / 512)) { p[rFreeze] = 1; r.setParams(p); }
            float* ch[2] = {L.data(), R.data()};
            r.process(ch, 512);
            for (int i = 0; i < 512; ++i) { if (!std::isfinite(L[size_t(i)])) finite = false; pk = std::max(pk, double(std::fabs(L[size_t(i)]))); }
        }
        check(finite && pk < 8, "Decay 30 s e Freeze per 30 s: stabile (picco " + f2(pk) + ")");
    }
    // Spring e Non-Lin
    {
        RevParams p;
        p[rType] = tSpring; p[rDecay] = 2;
        auto ir = impulse(p, st, 3);
        double e = 0; bool fin = true;
        for (float v : ir[0]) { e += double(v) * v; fin = fin && std::isfinite(v); }
        check(fin && e > 1e-3 && e < 1e3, "Spring: suona ed e' stabile (energia " + f2(e) + ")");
        p[rType] = tNonLin; p[rDecay] = 0.4; p[rSize] = 50;
        ir = impulse(p, st, 1.5);
        double in = 0, after = 0;
        for (size_t k = 0; k < ir[0].size(); ++k) (k < size_t(0.4 * kFs) ? in : after) += double(ir[0][k]) * ir[0][k];
        check(in > 0.1 && after < in * 1e-4, "Non-Lin: la coda si chiude di colpo (dopo il cancello " + f2(10 * std::log10(after / in + 1e-30)) + " dB)");
        p[rType] = tReverse;
        ir = impulse(p, st, 1.5);
        double first = 0, second = 0;
        for (size_t k = 0; k < size_t(0.4 * kFs); ++k) (k < size_t(0.2 * kFs) ? first : second) += double(ir[0][k]) * ir[0][k];
        check(second > first * 3, "Reverse: la coda cresce");
    }
    // Era Lo-Fi, Vintage
    for (int era : {eVintage, eLoFi}) {
        RevParams p;
        p[rEra] = era;
        auto ir = impulse(p, st, 2);
        double e = 0; bool fin = true;
        for (float v : ir[0]) { e += double(v) * v; fin = fin && std::isfinite(v); }
        check(fin && e > 1e-3, std::string(era == eLoFi ? "Lo-Fi" : "Vintage") + ": suona");
    }
}

static void testFormats() {
    std::printf("Formati\n");
    // 5.1: l'LFE resta asciutto
    {
        const Layout l = layoutFor(6);
        RevParams p;
        p[rMix] = 100;
        std::vector<std::vector<float>> ch(6, std::vector<float>(48000, 0.f));
        ch[0][0] = 1.f;
        renderReverb(ch, kFs, p, l);
        double lfe = 0, ls = 0;
        for (float v : ch[3]) lfe += double(v) * v;
        for (float v : ch[4]) ls += double(v) * v;
        check(lfe == 0 && ls > 1e-4, "5.1: riverbero su L R C Ls Rs, niente nell'LFE");
    }
    // ambisonics 3o ordine: ascolta W, ordini piu' alti con peso 1/sqrt(2l+1), canali scorrelati
    {
        const Layout l = layoutFromKey("ambi3", 16);
        RevParams p;
        p[rChorus] = 0;
        auto ir = impulse(p, l, 3);
        double e[16] = {};
        for (int c = 0; c < 16; ++c) for (size_t k = size_t(0.1 * kFs); k < ir[size_t(c)].size(); ++k) e[c] += double(ir[size_t(c)][k]) * ir[size_t(c)][k];
        const double r1 = e[1] / e[0], r3 = (e[9] + e[10]) / (2 * e[0]);
        check(std::fabs(r1 - 1.0 / 3) < 0.12 && std::fabs(r3 - 1.0 / 7) < 0.06, "AmbiX 3o ordine: campo diffuso SN3D (1o ordine " + f2(r1) + ", 3o " + f2(r3) + ")");
        double maxRho = 0;
        for (int a = 0; a < 16; ++a)
            for (int b = a + 1; b < 16; ++b) {
                double ab = 0;
                for (size_t k = size_t(0.1 * kFs); k < ir[0].size(); ++k) ab += double(ir[size_t(a)][k]) * ir[size_t(b)][k];
                maxRho = std::max(maxRho, std::fabs(ab) / std::sqrt(e[a] * e[b]));
            }
        check(maxRho < 0.35, "16 canali scorrelati fra loro (massimo " + f2(maxRho) + ")");
    }
    // ottofonia e scelte per 8 canali
    {
        auto k = layoutKeys(8);
        check(k.size() == 3 && k[0] == "7.1" && k[1] == "octo", "8 canali: 7.1, ottofonia o discreti");
    }
}

static void testIr() {
    std::printf("Risposte misurate\n");
    // chiesa simulata, stereo (1 sorgente x 2 microfoni), RT noto per banda
    const double rt[kBands] = {6.0, 6.0, 5.6, 5.2, 4.8, 4.4, 3.8, 2.8, 1.8, 1.0};
    std::vector<std::vector<float>> ch;
    for (int m = 0; m < 2; ++m) {
        auto n = noise(size_t(9 * kFs), unsigned(40 + m), 1.0);
        auto bands = octaveSplit(n, kFs);
        std::vector<float> h(n.size(), 0.f);
        for (int b = 0; b < kBands; ++b)
            for (size_t i = 0; i < h.size(); ++i) h[i] += float(0.02 * bands[size_t(b)][i] * std::exp(-6.907755 * (double(i) / kFs) / rt[b]));
        h[0] += 1.f;
        ch.push_back(h);
    }
    auto ir = irFromChannels(ch, kFs, 1, 2, "prova");
    check(std::fabs(ir->rt - 4.6) < 0.4, "lettura del T60 medio (" + f2(ir->rt) + " s)");
    const Layout st = layoutFor(2);
    RevParams p;
    p[rEngine] = kIr;
    auto m = Reverb::shapedIr(p, ir.get(), kFs, st);
    check(m.size() == 1 && !m[0][0].empty() && !m[0][1].empty(), "stereo in, stereo out con una sorgente: i due ingressi si sommano in un solo percorso per uscita");
    p[rIrDecay] = 0.5;
    m = Reverb::shapedIr(p, ir.get(), kFs, st);
    const double r1k = rtBand(m[0][0], 5);
    check(std::fabs(r1k / (0.5 * 4.4) - 1) < 0.12, "IR Decay 0,5x: T60 a 1 kHz " + f2(r1k) + " s (atteso 2,2)");
    p[rIrDecay] = 1; p[rTreble] = 0.5;
    m = Reverb::shapedIr(p, ir.get(), kFs, st);
    const double r4k = rtBand(m[0][0], 7), r500 = rtBand(m[0][0], 4);
    check(std::fabs(r4k / 1.4 - 1) < 0.15 && std::fabs(r500 / 4.8 - 1) < 0.12, "Treble 0,5x: 4 kHz " + f2(r4k) + " s (atteso 1,4), 500 Hz " + f2(r500) + " s");
    p[rTreble] = 1; p[rIrLength] = 30;
    m = Reverb::shapedIr(p, ir.get(), kFs, st);
    check(std::fabs(double(m[0][0].size()) / kFs - 2.7) < 0.1, "IR Length 30 %: " + f2(double(m[0][0].size()) / kFs) + " s");
    // true stereo (2 sorgenti x 2 microfoni) su bus stereo: 4 percorsi
    std::vector<std::vector<float>> ts = {ch[0], ch[1], ch[1], ch[0]};
    auto ir4 = irFromChannels(ts, kFs, 2, 2, "ts");
    p[rIrLength] = 100;
    m = Reverb::shapedIr(p, ir4.get(), kFs, st);
    check(!m[0][0].empty() && !m[0][1].empty() && !m[1][0].empty() && !m[1][1].empty(), "true stereo: 4 percorsi");
    // ricampionamento: IR a 44,1 kHz in un progetto a 48 kHz
    auto ir44 = irFromChannels({std::vector<float>(44100, 0.f)}, 44100, 1, 1, "r");
    ir44->ch[0][0] = 1.f;
    for (size_t i = 1; i < 44100; ++i) ir44->ch[0][i] = float(0.01 * std::exp(-double(i) / 8000.0) * ((i * 7919) % 13 - 6) / 6.0);
    m = Reverb::shapedIr(p, ir44.get(), kFs, st);
    check(std::fabs(double(m[0][0].size()) - 48000) < 1500, "IR a 44,1 kHz ricampionata a 48 kHz");
    // render: IR mode e Mix 0 = ingresso identico
    {
        std::vector<std::vector<float>> x = {noise(48000, 50), noise(48000, 51)};
        auto y = x;
        RevParams q;
        q[rEngine] = kIr; q[rMix] = 0;
        renderReverb(y, kFs, q, st, ir.get());
        check(errDb(y[0], x[0], 48000) < -140, "Mix 0 %: esce l'originale");
        y = x;
        q[rMix] = 100;
        renderReverb(y, kFs, q, st, ir.get());
        double e = 0, ex = 0;
        for (size_t i = 0; i < 48000; ++i) { e += double(y[0][i]) * y[0][i]; ex += double(x[0][i]) * x[0][i]; }
        check(std::fabs(10 * std::log10(e / ex)) < 4, "IR normalizzata: livello del riverbero vicino a quello d'ingresso (" + f2(10 * std::log10(e / ex)) + " dB)");
    }
}

static void testCpu() {
    std::printf("CPU (un core, 48 kHz, blocchi da 256)\n");
    auto run = [&](const RevParams& p, const Layout& lay, const IrData* ir, const char* what) {
        Reverb r;
        r.setParams(p);
        r.prepare(kFs, lay, 256);
        if (auto c = Reverb::build(p, ir, kFs, lay, true)) r.offer(std::move(c));
        std::vector<std::vector<float>> ch(size_t(lay.channels), noise(256, 3));
        std::vector<float*> ptr(ch.size());
        for (size_t c = 0; c < ch.size(); ++c) ptr[c] = ch[c].data();
        const int blocks = int(10 * kFs / 256);
        auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) { for (auto& c : ch) for (auto& v : c) v *= 0.5f; r.process(ptr.data(), 256); }
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("        %-44s %5.2f %% di un core\n", what, 100 * s / 10.0);
        return s / 10.0;
    };
    RevParams p;
    double worst = run(p, layoutFor(2), nullptr, "Hall stereo");
    worst = std::max(worst, run(p, layoutFor(12), nullptr, "Hall 7.1.4"));
    worst = std::max(worst, run(p, layoutFromKey("ambi3", 16), nullptr, "Hall ambisonics 3o ordine"));
    std::vector<std::vector<float>> ch;
    for (int k = 0; k < 4; ++k) { auto n = noise(size_t(8 * kFs), unsigned(70 + k), 0.05); for (size_t i = 0; i < n.size(); ++i) n[i] *= float(std::exp(-double(i) / (1.5 * kFs))); ch.push_back(n); }
    auto ir = irFromChannels(ch, kFs, 2, 2, "lunga");
    RevParams q;
    q[rEngine] = kIr;
    worst = std::max(worst, run(q, layoutFor(2), ir.get(), "IR true stereo da 8 s"));
    RevParams fx;
    fx[rEchoOn] = 1; fx[rEchoMode] = echoPingPong; fx[rSpecOn] = 1; fx[rSpecShift] = 12; fx[rSpecBlur] = 40; fx[rEqLowGain] = -6;
    worst = std::max(worst, run(fx, layoutFor(2), nullptr, "Hall stereo + EQ + ECHO + SPECTRAL"));
    worst = std::max(worst, run(fx, layoutFromKey("ambi3", 16), nullptr, "ambisonics 3o ordine + ECHO + SPECTRAL"));
    check(worst < 0.25, "sempre sotto il 25 % di un core");
}

// ---------------------------------------------------------------- INPUT EQ, ECHO, SPECTRAL
static RevParams quietSpace() {  // il riverbero muto: si sente solo il modulo provato
    RevParams p;
    p[rMix] = 100; p[rPreDelay] = 0; p[rEarly] = -60; p[rLate] = -60;
    return p;
}
static std::vector<std::vector<float>> renderWith(const RevParams& p, std::vector<std::vector<float>> ch, double bpm = 120) {
    Reverb r;
    r.setTempo(bpm);
    r.setParams(p);
    r.prepare(kFs, layoutFor(int(ch.size())), 256);
    std::vector<float*> ptr(ch.size());
    for (size_t off = 0; off < ch[0].size(); off += 256) {
        const int len = int(std::min<size_t>(256, ch[0].size() - off));
        for (size_t c = 0; c < ch.size(); ++c) ptr[c] = ch[c].data() + off;
        r.process(ptr.data(), len);
    }
    return ch;
}
static double energy(const std::vector<float>& x, double t0, double t1) {
    double e = 0;
    for (size_t i = size_t(std::max(0.0, t0) * kFs); i < std::min(x.size(), size_t(t1 * kFs)); ++i) e += double(x[i]) * x[i];
    return e;
}
static size_t argmaxIn(const std::vector<float>& x, double t0, double t1) {
    size_t b = size_t(t0 * kFs);
    for (size_t i = b; i < std::min(x.size(), size_t(t1 * kFs)); ++i) if (std::fabs(x[i]) > std::fabs(x[b])) b = i;
    return b;
}
static double goertzel(const std::vector<float>& x, size_t a, size_t b, double f) {
    const double w = 2 * 3.14159265358979 * f / kFs, cw = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (size_t i = a; i < b && i < x.size(); ++i) { const double s0 = x[i] + cw * s1 - s2; s2 = s1; s1 = s0; }
    return s1 * s1 + s2 * s2 - cw * s1 * s2;
}

static void testEq() {
    std::printf("INPUT EQ\n");
    RevParams p;
    p[rEqLowGain] = 6; p[rEqLowFreq] = 150; p[rEqMidGain] = 9; p[rEqMidFreq] = 1000; p[rEqMidQ] = 1;
    const double r30 = InputEq::responseDb(p, kFs, 30), r1k = InputEq::responseDb(p, kFs, 1000), r12k = InputEq::responseDb(p, kFs, 12000);
    check(std::fabs(r30 - 6) < 0.5 && std::fabs(r1k - 9.1) < 0.6 && std::fabs(r12k) < 0.3,
          "risposta: Low +6 dB a 30 Hz (" + f2(r30) + "), Mid +9 dB a 1 kHz (" + f2(r1k) + "), 12 kHz piatto (" + f2(r12k) + ")");
    InputEq eq;
    eq.prepare(kFs, 1);
    eq.set(p);
    std::vector<float> x(static_cast<size_t>(kFs));
    for (size_t i = 0; i < x.size(); ++i) x[i] = float(0.3 * std::sin(2 * 3.14159265358979 * 1000 * double(i) / kFs));
    std::vector<float> y = x;
    float* py = y.data();
    eq.process(&py, 1, int(y.size()));
    const double g = 10 * std::log10(energy(y, 0.5, 1) / energy(x, 0.5, 1));
    check(std::fabs(g - r1k) < 0.3, "nel segnale: 1 kHz cresce di " + f2(g) + " dB come la risposta");
    RevParams flat;
    InputEq e2;
    e2.prepare(kFs, 1); e2.set(flat);
    check(!e2.active(), "tutto a 0 dB: spento (nessun calcolo)");
}

static void testEcho() {
    std::printf("ECHO\n");
    RevParams p = quietSpace();
    p[rEchoOn] = 1; p[rEchoTime] = 300; p[rEchoFeedback] = 50; p[rEchoLevel] = 0;
    p[rEchoLowCut] = 20; p[rEchoHighCut] = 20000; p[rEchoDrive] = 0; p[rEchoMod] = 0;
    std::vector<std::vector<float>> in(2, std::vector<float>(size_t(2 * kFs), 0.f));
    in[0][0] = in[1][0] = 0.1f;
    auto y = renderWith(p, in);
    const double t1 = double(argmaxIn(y[0], 0.2, 0.4)) / kFs, t2 = double(argmaxIn(y[0], 0.5, 0.7)) / kFs;
    const double e1 = energy(y[0], 0.29, 0.31), e2 = energy(y[0], 0.59, 0.61);
    const double ratio = 10 * std::log10(e2 / e1);
    check(std::fabs(t1 - 0.3) < 0.001 && std::fabs(t2 - 0.6) < 0.001, "ripetizioni a " + f2(t1) + " e " + f2(t2) + " s (Time 300 ms)");
    check(std::fabs(ratio + 6.02) < 0.6, "Feedback 50 %: ogni ripetizione " + f2(ratio) + " dB (attesi -6)");
    check(energy(y[0], 0, 0.25) < 1e-12, "prima della ripetizione: silenzio (l'asciutto non si tocca, mix 100 %)");
    // Ping-Pong
    p[rEchoMode] = echoPingPong;
    y = renderWith(p, in);
    const double l1 = energy(y[0], 0.29, 0.31), r1 = energy(y[1], 0.29, 0.31), l2 = energy(y[0], 0.59, 0.61), r2 = energy(y[1], 0.59, 0.61);
    check(l1 > 100 * r1 && r2 > 100 * l2, "Ping-Pong: prima a sinistra, poi a destra");
    // a tempo della DAW
    p[rEchoMode] = echoNormal; p[rEchoSync] = 1; p[rEchoNote] = 8;   // 1/4
    y = renderWith(p, in, 120);
    const double ts = double(argmaxIn(y[0], 0.3, 0.7)) / kFs;
    check(std::fabs(ts - 0.5) < 0.001, "Sync 1/4 a 120 BPM: " + f2(ts) + " s");
    // feedback oltre il 100 %: si autoalimenta ma resta limitato
    p[rEchoSync] = 0; p[rEchoFeedback] = 110; p[rEchoTime] = 120; p[rEchoDrive] = 40;
    std::vector<std::vector<float>> nz(2, noise(size_t(20 * kFs), 9, 0.3));
    for (auto& c : nz) for (size_t i = size_t(kFs); i < c.size(); ++i) c[i] = 0;
    y = renderWith(p, nz);
    double pk = 0; bool fin = true;
    for (auto& c : y) for (float v : c) { fin = fin && std::isfinite(v); pk = std::max(pk, double(std::fabs(v))); }
    check(fin && pk < 2.5, "Feedback 110 % per 20 s: limitato (picco " + f2(pk) + ")");
    check(std::fabs(fxTailSeconds([] { RevParams q; q[rEchoOn] = 1; q[rEchoTime] = 500; q[rEchoFeedback] = 50; return q; }(), 120) - 6.35) < 0.2,
          "coda dichiarata alla DAW per eco 500 ms al 50 %: circa 6,4 s");
}

static void testSpectral() {
    std::printf("SPECTRAL\n");
    RevParams p;
    p[rSpecOn] = 1; p[rSpecTime] = 0; p[rSpecFeedback] = 0; p[rSpecBlur] = 0; p[rSpecShift] = 0; p[rSpecLevel] = 0;
    auto run = [&](const RevParams& q, const std::vector<float>& x, std::vector<float>& y) {
        Spectral s;
        s.prepare(kFs, 1);
        s.set(q);
        y.assign(x.size(), 0.f);
        for (size_t off = 0; off < x.size(); off += 256) {
            const float* pi = x.data() + off;
            float* po = y.data() + off;
            s.process(&pi, &po, 1, int(std::min<size_t>(256, x.size() - off)));
        }
        return s.latency();
    };
    std::vector<float> x = noise(size_t(3 * kFs), 21, 0.2), y;
    const int L = run(p, x, y);
    std::vector<float> xd(x.size(), 0.f);
    for (size_t i = size_t(L); i < x.size(); ++i) xd[i] = x[i - size_t(L)];
    std::vector<float> a(y.begin() + size_t(kFs), y.end()), b(xd.begin() + size_t(kFs), xd.end());
    const double e = errDb(a, b, a.size());
    check(e < -60, "tutto a zero: ricostruisce l'ingresso (errore " + f2(e) + " dB, ritardo " + std::to_string(L) + " campioni)");
    // delay 500 ms
    std::vector<float> imp(size_t(2 * kFs), 0.f);
    imp[1000] = 1.f;
    RevParams q = p;
    q[rSpecTime] = 500;
    run(q, imp, y);
    const double tp = (double(argmaxIn(y, 0.1, 1.9)) - 1000 - L) / kFs;
    check(std::fabs(tp - 0.5) < 0.012, "Time 500 ms: arriva dopo " + f2(tp) + " s");
    // freeze: il suono resta dopo che l'ingresso finisce
    q = p;
    std::vector<float> nz = noise(size_t(5 * kFs), 22, 0.2);
    for (size_t i = size_t(kFs); i < nz.size(); ++i) nz[i] = 0;
    {
        Spectral s;
        s.prepare(kFs, 1);
        y.assign(nz.size(), 0.f);
        for (size_t off = 0; off < nz.size(); off += 256) {
            q[rSpecFreeze] = off > size_t(0.6 * kFs) && off < size_t(3.5 * kFs) ? 1 : 0;
            s.set(q);
            const float* pi = nz.data() + off;
            float* po = y.data() + off;
            s.process(&pi, &po, 1, int(std::min<size_t>(256, nz.size() - off)));
        }
    }
    const double held = 10 * std::log10(energy(y, 2, 3) / energy(nz, 0, 1));
    const double gone = 10 * std::log10(energy(y, 4.2, 5) / energy(nz, 0, 1) + 1e-30);
    check(held > -6, "Freeze: 2 s dopo la fine dell'ingresso suona ancora (" + f2(held) + " dB)");
    check(gone < -80, "Freeze tolto: il suono si spegne (" + f2(gone) + " dB)");
    // shift +12: un La 440 diventa 880
    q = p;
    q[rSpecShift] = 12;
    std::vector<float> sn(size_t(2 * kFs));
    for (size_t i = 0; i < sn.size(); ++i) sn[i] = float(0.3 * std::sin(2 * 3.14159265358979 * 440 * double(i) / kFs));
    run(q, sn, y);
    const double g880 = goertzel(y, size_t(0.5 * kFs), size_t(1.5 * kFs), 880), g440 = goertzel(y, size_t(0.5 * kFs), size_t(1.5 * kFs), 440);
    check(g880 > 30 * g440, "Shift +12: 440 Hz diventa 880 Hz (" + f2(10 * std::log10(g880 / g440)) + " dB sopra)");
    // blur: una coda dove non c'era
    q = p;
    q[rSpecBlur] = 60;
    run(q, imp, y);
    const double tail = energy(y, 0.6, 1.2);
    run(p, imp, xd);
    check(tail > 1e-4 && energy(xd, 0.6, 1.2) < 1e-12, "Blur 60 %: l'impulso diventa una coda (" + f2(10 * std::log10(tail)) + " dB)");
    // stabilita' con tutto al massimo
    q = p;
    q[rSpecFeedback] = 95; q[rSpecBlur] = 100; q[rSpecShift] = 12; q[rSpecTime] = 200; q[rSpecSpray] = 100; q[rSpecTilt] = 100;
    std::vector<float> nz2 = noise(size_t(20 * kFs), 23, 0.3);
    for (size_t i = size_t(kFs); i < nz2.size(); ++i) nz2[i] = 0;
    run(q, nz2, y);
    double pk = 0; bool fin = true;
    for (float v : y) { fin = fin && std::isfinite(v); pk = std::max(pk, double(std::fabs(v))); }
    check(fin && pk < 6, "Feedback 95 %, Blur 100 %, Shift +12 per 20 s: stabile (picco " + f2(pk) + ")");
    // dentro il riverbero: dopo lo spazio, sul ramo riverberato
    RevParams r;
    r[rMix] = 100; r[rSpecOn] = 1; r[rSpecFreeze] = 0; r[rSpecTime] = 300; r[rSpecLevel] = 0;
    std::vector<std::vector<float>> st(2, noise(size_t(2 * kFs), 24, 0.1));
    auto o = renderWith(r, st);
    bool fin2 = true;
    for (auto& c : o) for (float v : c) fin2 = fin2 && std::isfinite(v);
    check(fin2, "nel riverbero (dopo lo spazio), stereo: suona");
}

// libreria NAVATA (stanze calcolate) e HYBRID
static void testLibrary() {
    std::printf("\nlibreria NAVATA e HYBRID\n");
    int rooms = 0, good = 0;
    std::string worst;
    double worstErr = 0;
    for (const auto& it : libraryItems()) {
        std::string e;
        auto ir = loadIr("navata:" + it.id, e);
        if (!ir) { check(false, it.id + ": non calcolata (" + e + ")"); continue; }
        bool finite = true;
        for (auto& c : ir->ch) for (float x : c) if (!std::isfinite(x)) finite = false;
        if (!finite || ir->ch.size() != 2) { check(false, it.id + ": canali non validi"); continue; }
        if (it.rtPredicted > 0.2) {
            ++rooms;
            const double err = std::fabs(ir->rt / it.rtPredicted - 1);
            if (err < 0.1) ++good;
            if (err > worstErr) { worstErr = err; worst = it.id; }
        }
    }
    check(libraryItems().size() >= 30, "libreria: " + std::to_string(libraryItems().size()) + " stanze, piastre, molle e texture");
    check(good == rooms, "stanze: T30 misurato entro il 10 % di quello previsto da Eyring (" + std::to_string(good) + "/" + std::to_string(rooms) +
                             ", peggiore " + worst + " " + f2(worstErr * 100) + " %)");
    std::string e;
    check(!loadIr("navata:non-esiste", e), "id sconosciuto: nessuna stanza");
    // HYBRID: stanza e algoritmo, BLEND, SERIAL, SIZE, REVERSE
    auto hall = loadIr("navata:concert-hall", e);
    const Layout st = layoutFor(2);
    auto energyAfter = [](const std::vector<float>& h, double t0, double t1) {
        double s = 0; for (size_t i = size_t(t0 * kFs); i < std::min(h.size(), size_t(t1 * kFs)); ++i) s += double(h[i]) * h[i]; return s; };
    RevParams p; p[rEngine] = kHybrid; p[rDecay] = 6; p[rBlend] = 0;
    auto h0 = impulse(p, st, 9, hall.get());
    p[rBlend] = 100; auto h1 = impulse(p, st, 9, hall.get());
    const double late0 = energyAfter(h0[0], 4, 8), late1 = energyAfter(h1[0], 4, 8);
    check(late1 > late0 * 100, "BLEND: 0 la stanza (2,1 s), 100 l'algoritmo (6 s) che dura di piu' (" + f2(10 * std::log10(late1 / std::max(1e-30, late0))) + " dB in piu' dopo 4 s)");
    p[rBlend] = 50; p[rRoute] = routeSerial; auto hs = impulse(p, st, 9, hall.get());
    bool fin = true; for (auto& c : hs) for (float x : c) if (!std::isfinite(x)) fin = false;
    check(fin && energyAfter(hs[0], 0, 9) > 1e-6, "SERIAL: la stanza entra nell'algoritmo, uscita valida");
    RevParams q; q[rEngine] = kIr;
    auto a = impulse(q, st, 8, hall.get());
    q[rIrSize] = 200; auto b2 = impulse(q, st, 8, hall.get());
    const double ra = rtBand(a[0], 5), rb = rtBand(b2[0], 4);   // 1 kHz, e a 500 Hz dopo lo stiramento (un'ottava sotto)
    check(std::fabs(rb / ra - 2) < 0.3, "SIZE 200 %: impulso lungo il doppio (" + f2(ra) + " s -> " + f2(rb) + " s)");
    q[rIrSize] = 100; q[rIrReverse] = 1; auto r = impulse(q, st, 8, hall.get());
    double first = energyAfter(r[0], 0, 0.5), last = 0; size_t pk = 0; float pv = 0;
    for (size_t i = 0; i < r[0].size(); ++i) if (std::fabs(r[0][i]) > pv) { pv = std::fabs(r[0][i]); pk = i; }
    last = energyAfter(r[0], double(pk) / kFs - 0.5, double(pk) / kFs);
    check(last > first * 30 && pk > size_t(1.5 * kFs), "REVERSE: la coda cresce e finisce sul picco (" + f2(double(pk) / kFs) + " s)");
}

// JND: la libreria e le MACHINES contate in differenze udibili (vedi engine/src/Jnd.cpp e docs/JND.md)
static Single singleOf(const std::vector<float>& h) {
    MeasureResult r = analyzeIr({h}, kFs);
    return r.pairs.empty() ? Single() : r.pairs[0].single;
}
static void testJnd() {
    std::printf("\nJND (la piu' piccola differenza udibile)\n");
    // valori della norma e delle ricerche
    check(std::fabs(jndOf(jT, 2.0) - 0.1) < 1e-9 && jndOf(jC80, -3) == 1.0 && jndOf(jD50, 40) == 5.0, "JND: T 5 %, C80 1 dB, D50 5 punti");
    check(jndOf(jTs, 60) == 10.0 && std::fabs(jndOf(jTs, 300) - 25.5) < 1e-9, "JND di Ts: 10 ms, 8,5 % negli spazi grandi (300 ms -> 25,5 ms)");
    check(jndOf(jDrr, 0) == 2.0 && jndOf(jDrr, 20) == 6.0 && jndOf(jDrr, -10) == 6.0 && std::fabs(jndOf(jDrr, 15) - 4.0) < 1e-9, "JND del DRR: 2 dB fra 0 e +10, 6 dB a -10 e +20");
    // libreria: la stanza calcolata contro quella prevista, e le stanze fra loro
    struct One { std::string id, cat; Single s; double pred; };
    std::vector<One> lib;
    double worstPred = 0;
    std::string worstPredId;
    for (const auto& it : libraryItems()) {
        std::string e;
        auto ir = loadIr("navata:" + it.id, e);
        if (!ir || ir->ch.empty()) continue;
        One o{it.id, it.cat, singleOf(ir->ch[0]), it.rtPredicted};
        if (o.pred > 0.2 && o.s.ok[jT]) {
            const double n = std::fabs(o.s.v[jT] - o.pred) / jndOf(jT, o.pred);
            if (n > worstPred) { worstPred = n; worstPredId = it.id; }
        }
        lib.push_back(o);
    }
    check(worstPred < 1.0, "stanze: il T calcolato sta entro 1 JND da quello previsto da Eyring (peggiore " + worstPredId + " " + f2(worstPred) + " JND)");
    int same = 0, pairs = 0;
    double closest = 1e9;
    std::string closestPair;
    for (size_t i = 0; i < lib.size(); ++i)
        for (size_t j = i + 1; j < lib.size(); ++j) {
            ++pairs;
            int w = -1;
            const double d = jndDistance(lib[i].s, lib[j].s, &w);
            if (d < 1.0) { ++same; std::printf("      uguali all'orecchio: %s / %s (%.2f JND)\n", lib[i].id.c_str(), lib[j].id.c_str(), d); }
            if (d < closest) { closest = d; closestPair = lib[i].id + " / " + lib[j].id + " (" + jndKey(w) + ")"; }
        }
    check(same == 0, "libreria: ogni coppia di risposte differisce di almeno 1 JND (" + std::to_string(pairs) + " coppie, le piu' vicine " +
                         closestPair + " " + f2(closest) + " JND)");
    // MACHINES: due macchine sono "la stessa" solo se non si distinguono su nessun tipo (stesso Decay). Su un tipo
    // solo possono essere vicine quanto lo sono le macchine vere a cui sono tarate: lo si stampa come informazione
    // (restano diverse per modulazione e grana, che questi parametri non misurano).
    const Layout st = layoutFor(2);
    const int types[] = {tHall, tPlate, tRoom, tChamber, tChurch};
    std::vector<std::vector<Single>> ms;
    for (int t : types) {
        ms.emplace_back();
        for (int m = 0; m < kNumMachines; ++m) {
            RevParams p;
            p[rEngine] = kAlgo; p[rType] = t; p[rMachine] = m;
            ms.back().push_back(singleOf(impulse(p, st, 8)[0]));
        }
    }
    int mPairs = 0, close = 0;
    double weakest = 1e9;
    std::string weakestPair;
    for (int a = 0; a < kNumMachines; ++a)
        for (int b = a + 1; b < kNumMachines; ++b) {
            ++mPairs;
            double best = 0;
            std::string where;
            for (size_t ti = 0; ti < ms.size(); ++ti) {
                int w = -1;
                const double d = jndDistance(ms[ti][size_t(a)], ms[ti][size_t(b)], &w);
                if (d < 1.0) { ++close; std::printf("      vicine su %s: %s / %s (%.2f JND)\n", typeName(types[ti]), machineName(a), machineName(b), d); }
                if (d > best) { best = d; where = std::string(typeName(types[ti])) + ", " + jndKey(w); }
            }
            if (best < weakest) { weakest = best; weakestPair = std::string(machineName(a)) + " / " + machineName(b) + " (" + where + ")"; }
        }
    check(weakest >= 1.0, "MACHINES: ogni coppia si distingue di almeno 1 JND su almeno un tipo (" + std::to_string(mPairs) + " coppie, la piu' debole " +
                              weakestPair + " " + f2(weakest) + " JND; " + std::to_string(close) + " casi vicini su un tipo solo)");
}

int main() {
    testFft();
    testConvolver();
    testAlgo();
    testFormats();
    testIr();
    testLibrary();
    testJnd();
    testEq();
    testEcho();
    testSpectral();
    testCpu();
    std::printf("\n%d ok, %d falliti\n", passes, fails);
    return fails ? 1 : 0;
}
