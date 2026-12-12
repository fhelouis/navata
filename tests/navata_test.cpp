// FCP NAVATA - prove del motore di misura su una chiesa simulata (tempi di riverbero noti per banda),
// con cassa che distorce, rumore di fondo, un colpo durante una ripetizione e un registratore separato che deriva.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "navata/Acoustics.h"
#include "navata/Fft.h"
#include "navata/Measure.h"

using namespace navata;

static int fails = 0, passes = 0;
static void check(bool ok, const std::string& what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what.c_str());
    (ok ? passes : fails)++;
}

static const double kFs = 48000;
// tempi di riverbero della chiesa simulata, per banda d'ottava (31,5 Hz .. 16 kHz)
static const double kRt[kBands] = {6.0, 6.0, 5.6, 5.2, 4.8, 4.4, 3.8, 2.8, 1.8, 1.0};

// IR simulata: suono diretto, qualche riflessione, coda di rumore che decade con kRt per banda.
static std::vector<float> churchIr(unsigned seed, double directMs, double len) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> g(0, 1);
    const size_t n = size_t(len * kFs);
    std::vector<float> noise(n);
    for (auto& v : noise) v = float(g(rng));
    auto bands = octaveSplit(noise, kFs);
    std::vector<float> h(n, 0.0f);
    const size_t d = size_t(directMs * 1e-3 * kFs), tail0 = d + size_t(0.015 * kFs);
    for (int b = 0; b < kBands; ++b)
        for (size_t i = tail0; i < n; ++i) {
            double t = double(i - tail0) / kFs;
            double ramp = std::min(1.0, t / 0.03);  // la coda cresce nei primi 30 ms
            h[i] += float(0.02 * ramp * bands[b][i] * std::exp(-6.907755 * t / kRt[b]));
        }
    h[d] += 1.0f;
    const double refl[][2] = {{7, 0.5}, {13, -0.35}, {21, 0.3}, {34, 0.25}};
    for (const auto& r : refl) h[d + size_t(r[0] * 1e-3 * kFs)] += float(r[1]);
    return h;
}

static std::vector<float> speaker(const std::vector<float>& x) {  // cassa che distorce un po'
    std::vector<float> y(x.size());
    for (size_t i = 0; i < x.size(); ++i) { double v = 3.0 * x[i]; y[i] = float((v + 0.06 * v * v + 0.04 * v * v * v) / 3.0); }
    return y;
}

static std::vector<float> limitBand(const std::vector<float>& x) {  // bande 63 Hz .. 8 kHz
    auto bands = octaveSplit(x, kFs);
    std::vector<float> y(x.size(), 0.0f);
    for (int b = 1; b <= 8; ++b) for (size_t i = 0; i < x.size(); ++i) y[i] += bands[size_t(b)][i];
    return y;
}

static double errDb(const std::vector<float>& a0, const std::vector<float>& b0, size_t n) {
    const auto a = limitBand(a0), b = limitBand(b0);
    // errore relativo dopo allineamento del picco e normalizzazione dell'energia
    auto pk = [](const std::vector<float>& v) { size_t k = 0; for (size_t i = 0; i < v.size(); ++i) if (std::fabs(v[i]) > std::fabs(v[k])) k = i; return k; };
    size_t pa = pk(a), pb = pk(b);
    double ea = 0, eb = 0, ab = 0;
    for (size_t i = 0; i < n; ++i) {
        if (pa + i >= a.size() || pb + i >= b.size()) break;
        double x = a[pa + i], y = b[pb + i];
        ea += x * x; eb += y * y; ab += x * y;
    }
    double g = ab / eb, e = 0;
    for (size_t i = 0; i < n; ++i) {
        if (pa + i >= a.size() || pb + i >= b.size()) break;
        double d = a[pa + i] - g * b[pb + i];
        e += d * d;
    }
    return 10.0 * std::log10(e / ea + 1e-30);
}

int main() {
    auto t0 = std::chrono::steady_clock::now();
    std::printf("FCP NAVATA - prove del motore\n");

    // --- FFT e convoluzione
    {
        std::vector<float> a = {1, 2, 3}, b = {0, 1, 0.5f};
        auto c = convolve(a, b);
        check(c.size() == 5 && std::fabs(c[1] - 1) < 1e-5 && std::fabs(c[2] - 2.5f) < 1e-5 && std::fabs(c[4] - 1.5f) < 1e-5, "convoluzione esatta");
        std::vector<float> x(10000);
        std::mt19937 rng(1);
        std::normal_distribution<double> g(0, 1);
        for (auto& v : x) v = float(g(rng));
        auto bands = octaveSplit(x, kFs);
        double e = 0;
        for (size_t i = 0; i < x.size(); ++i) { double s = 0; for (auto& bb : bands) s += bb[i]; e = std::max(e, std::fabs(s - x[i])); }
        check(e < 1e-4, "le bande d'ottava sommate ridanno il segnale (scarto " + std::to_string(e) + ")");
    }

    // --- sweep
    SweepParams p;
    p.fs = kFs; p.T = 10; p.gap = 9; p.reps = 3; p.preroll = 2; p.levelDb = -12;
    {
        auto sw = makeSweep(p);
        float pk = 0;
        for (float v : sw) pk = std::max(pk, std::fabs(v));
        check(std::fabs(20 * std::log10(pk) + 12) < 0.1, "picco dello sweep a -12 dBFS");
        check(std::fabs(double(sw.size()) / kFs - 10.0) < 0.2, "durata dello sweep " + std::to_string(double(sw.size()) / kFs) + " s");
        // sweep -> sweep inverso = impulso
        std::vector<float> rec(p.totalLen(), 0.0f);
        for (int r = 0; r < p.reps; ++r) for (size_t i = 0; i < sw.size(); ++i) rec[p.start(0, r) + i] = sw[i];
        MeasureResult r = analyzeRecording({rec}, p);
        const auto& h = r.irRaw[0];
        const size_t n = nextPow2(h.size());
        auto H = spectrum(h.data(), h.size(), n);
        double lo = 1e9, hi = -1e9;
        for (size_t i = 1; i < n / 2; ++i) {
            double f = double(i) * kFs / double(n);
            if (f < 40 || f > 18000) continue;
            double d = 20 * std::log10(std::abs(H[i]));
            lo = std::min(lo, d); hi = std::max(hi, d);
        }
        check(hi - lo < 0.2, "senza stanza la risposta è piatta da 40 Hz a 18 kHz (scarto " + std::to_string(hi - lo) + " dB)");
    }

    // --- chiesa simulata, due microfoni, cassa che distorce, rumore, un colpo nella seconda ripetizione
    const auto ir0 = churchIr(11, 12.0, 9.0), ir1 = churchIr(12, 14.5, 9.0);
    auto play = speaker(makeTestSignal(p, 0));
    for (auto& v : play) v *= 0.25f;  // volume della cassa: niente clip
    auto rec0 = convolve(play, ir0), rec1 = convolve(play, ir1);
    rec0.resize(p.totalLen()); rec1.resize(p.totalLen());
    {
        std::mt19937 rng(7);
        std::normal_distribution<double> g(0, 1);
        const double nAmp = std::pow(10.0, -80.0 / 20.0);
        for (auto* r : {&rec0, &rec1}) for (auto& v : *r) v += float(nAmp * g(rng));
        // colpo (una porta) nel silenzio della ripetizione 2, solo sul microfono 0
        size_t at = p.start(0, 1) + p.sweepLen() + size_t(2.0 * kFs);
        for (size_t i = 0; i < size_t(0.05 * kFs); ++i) rec0[at + i] += float(0.05 * g(rng) * std::exp(-double(i) / (0.01 * kFs)));
    }
    MeasureResult r = analyzeRecording({rec0, rec1}, p);
    std::printf("  verdetto %d, RT max %.2f s, consigli: sweep %.0f s, silenzio %.0f s, %d ripetizioni\n", r.verdict, r.rtMax,
                r.suggestT, r.suggestGap, r.suggestReps);
    check(r.pairs.size() == 2, "due coppie cassa-microfono");
    for (int m = 0; m < 2; ++m) {
        const auto& pr = r.pairs[size_t(m)];
        const auto& truth = m == 0 ? ir0 : ir1;
        double e = errDb(r.irRaw[size_t(m)], truth, size_t(1.0 * kFs));
        check(e < -30, "mic " + std::to_string(m) + ": IR ritrovata (errore sul primo secondo " + std::to_string(e) + " dB)");
        std::string line = "mic " + std::to_string(m) + " T30:";
        bool allOk = true;
        for (int b = 2; b <= 8; ++b) {
            const Params& q = pr.bands[size_t(b)];
            double err = q.t30Valid ? std::fabs(q.t30 / kRt[b] - 1.0) : 1.0;
            if (b == 8) err *= 0.5;  // 8 kHz: la banda raccoglie un po' della coda più lunga dei 4 kHz (10%)
            char buf[64];
            std::snprintf(buf, sizeof buf, " %s %.2f(%.1f)", bandName(b), q.t30, kRt[b]);
            line += buf;
            if (err > 0.05) allOk = false;
        }
        check(allOk, line + "  [entro 5%, 8k 10%]");
        check(pr.h2Db > -60 && pr.h2Db < -20, "mic " + std::to_string(m) + ": distorsione della cassa vista (H2 " + std::to_string(pr.h2Db) + " dB, H3 " + std::to_string(pr.h3Db) + " dB)");
        double inr = pr.bands[5].fit.inr;
        check(inr > 50, "mic " + std::to_string(m) + ": INR a 1 kHz " + std::to_string(inr) + " dB");
        check(std::fabs(pr.noiseDb + 80) < 1.5, "mic " + std::to_string(m) + ": rumore di fondo " + std::to_string(pr.noiseDb) + " dBFS (vero -80)");
    }
    check(r.pairs[0].repsRejected.size() == 1 && r.pairs[0].repsRejected[0] == 1, "la ripetizione col colpo è scartata (mic 0)");
    check(r.pairs[1].repsRejected.empty(), "mic 1: nessuna ripetizione scartata");
    // JND: le ripetizioni tenute coincidono (il colpo e' gia' scartato), numeri unici nel rapporto
    for (int m = 0; m < 2; ++m)
        check(r.pairs[size_t(m)].repJnd >= 0 && r.pairs[size_t(m)].repJnd < 1.0, "mic " + std::to_string(m) + ": ripetizioni uguali all'orecchio (" +
                                                                         std::to_string(r.pairs[size_t(m)].repJnd) + " JND)");
    check(r.pairs[0].single.ok[jT] && std::fabs(r.pairs[0].single.v[jT] / (0.5 * (kRt[4] + kRt[5])) - 1) < 0.05, "numero unico T (500 Hz-1 kHz) " +
                                                                         std::to_string(r.pairs[0].single.v[jT]) + " s");
    {
        // due ripetizioni, la seconda in una stanza con la coda piu' lunga del 10 % circa (aria o temperatura cambiate)
        SweepParams p2 = p;
        p2.reps = 2;
        auto play2 = speaker(makeTestSignal(p2, 0));
        for (auto& v : play2) v *= 0.25f;
        auto irLong = ir0;
        for (size_t i = 0; i < irLong.size(); ++i) irLong[i] *= float(std::exp(0.15 * double(i) / kFs));
        auto a = convolve(play2, ir0), b = convolve(play2, irLong);
        a.resize(p2.totalLen()); b.resize(p2.totalLen());
        for (size_t i = p2.start(0, 1); i < a.size(); ++i) a[i] = b[i];
        std::mt19937 rng(9);
        std::normal_distribution<double> g(0, 1e-4);
        for (auto& v : a) v += float(g(rng));
        MeasureResult rr = analyzeRecording({a}, p2);
        bool flagged = false;
        for (const auto& c : rr.checks) if (c.code == "reps-jnd" && c.severity == 1) flagged = true;
        check(rr.pairs[0].repJnd > 1.0 && flagged, "ripetizioni diverse oltre la JND: segnalato (" + std::to_string(rr.pairs[0].repJnd) + " JND, " +
                                                       jndKey(rr.pairs[0].repJndParam) + ")");
    }
    check(std::fabs(r.pairs[1].delayMs - r.pairs[0].delayMs - 2.5) < 0.1, "differenza di arrivo fra i microfoni 2,5 ms (" + std::to_string(r.pairs[1].delayMs - r.pairs[0].delayMs) + ")");
    {
        // coda ricostruita: IR con rumore forte, la coda pulita deve seguire la vera sotto il rumore (1 kHz)
        std::vector<float> noisy = ir0;
        std::mt19937 rng(9);
        std::normal_distribution<double> g(0, 1);
        for (auto& v : noisy) v += float(2e-4 * g(rng));
        Rebuilt rb = rebuildTail(noisy, onsetIndex(noisy), kFs);
        auto lev = [&](const std::vector<float>& v, double a, double b) {
            auto band = octaveSplit(v, kFs)[5];
            double e = 0; size_t n = 0;
            for (size_t i = size_t(a * kFs); i < size_t(b * kFs) && i < band.size(); ++i, ++n) e += double(band[i]) * band[i];
            return 10 * std::log10(e / std::max<size_t>(1, n) + 1e-30);
        };
        double lt = lev(ir0, 4.0, 4.5), ln = lev(noisy, 4.0, 4.5), lc = lev(rb.h, 4.0, 4.5);
        check(ln > lt + 10 && std::fabs(lc - lt) < 3, "coda ricostruita a 4 s (1 kHz): vera " + std::to_string(lt) + " dB, col rumore " + std::to_string(ln) + ", pulita " + std::to_string(lc));
        check(rb.lengthSec < 9.0 && rb.lengthSec > 4.0, "lunghezza utile dell'IR pulita " + std::to_string(rb.lengthSec) + " s");
    }
    for (const auto& c : r.checks) if (c.severity > 0) std::printf("    controllo %s (gravità %d) cassa %d mic %d rip %d valore %.1f\n", c.code.c_str(), c.severity, c.source, c.mic, c.rep, c.value);

    // --- registratore separato: deriva di +40 ppm, partenza 1,3 s prima
    {
        std::vector<std::vector<float>> ext(2);
        const double ratio = 1.0 / (1.0 + 40e-6);  // il registratore va più veloce: più campioni
        for (int m = 0; m < 2; ++m) {
            const auto& src = m == 0 ? rec1 : rec0;
            auto rs = resample(src, ratio);
            std::vector<float> pad(size_t(1.3 * kFs), 0.0f);
            std::mt19937 rng(3 + m);
            std::normal_distribution<double> g(0, 1);
            for (auto& v : pad) v = float(1e-4 * g(rng));
            pad.insert(pad.end(), rs.begin(), rs.end());
            ext[size_t(m)] = pad;
        }
        double ppm = 0;
        MeasureResult re = analyzeExternal(ext, p, MeasureOptions(), &ppm);
        check(std::fabs(ppm - 40) < 3, "deriva del registratore stimata " + std::to_string(ppm) + " ppm (vera 40)");
        // il registratore separato non è allineato al campione: si confronta col ritardo frazionario migliore
        double e = 0;
        {
            const auto& h = re.irRaw[0];
            const size_t n = nextPow2(ir1.size() + 64);
            auto X = spectrum(ir1.data(), ir1.size(), n);
            e = 1e9;
            for (int k = -10; k <= 10; ++k) {
                double d = k * 0.05;
                std::vector<cplx> Y(X);
                for (size_t i = 0; i < n; ++i) {
                    double w = 2 * M_PI * double(i <= n / 2 ? long(i) : long(i) - long(n)) / double(n);
                    Y[i] *= std::polar(1.0, -w * d);
                }
                if (n % 2 == 0) Y[n / 2] = std::real(Y[n / 2]);
                fft(Y, true);
                std::vector<float> sh(ir1.size());
                for (size_t i = 0; i < sh.size(); ++i) sh[i] = float(Y[i].real());
                e = std::min(e, errDb(h, sh, size_t(1.0 * kFs)));
            }
        }
        check(e < -30, "IR dal registratore separato (errore " + std::to_string(e) + " dB)");
        const Params& q = re.pairs[0].bands[5];
        check(q.t30Valid && std::fabs(q.t30 / kRt[5] - 1) < 0.05, "T30 a 1 kHz dal registratore separato " + std::to_string(q.t30));
    }

    // --- palloncino: impulso singolo nella registrazione
    {
        std::vector<float> rec(size_t(12 * kFs), 0.0f);
        std::mt19937 rng(5);
        std::normal_distribution<double> g(0, 1);
        for (auto& v : rec) v = float(3e-4 * g(rng));
        for (size_t i = 0; i < ir0.size() && i + size_t(kFs) < rec.size(); ++i) rec[i + size_t(kFs)] += 0.6f * ir0[i];
        MeasureResult ri = analyzeImpulses({rec}, kFs, MeasureOptions());
        const Params& q = ri.pairs[0].bands[5];
        double v = q.t30Valid ? q.t30 : q.t20;
        check(v > 0 && std::fabs(v / kRt[5] - 1) < 0.1, "palloncino: T a 1 kHz " + std::to_string(v) + " s (INR " + std::to_string(q.fit.inr) + " dB)");
    }

    // --- IR già pronta
    {
        MeasureResult ra = analyzeIr({ir0}, kFs);
        const Params& q = ra.pairs[0].bands[4];
        check(q.t30Valid && std::fabs(q.t30 / kRt[4] - 1) < 0.05, "IR pronta: T30 a 500 Hz " + std::to_string(q.t30));
        check(q.c80 < 0 && q.c80 > -15, "IR pronta: C80 a 500 Hz " + std::to_string(q.c80) + " dB");
    }

    // --- due casse a turno (true stereo: matrice casse x microfoni) e clip
    {
        SweepParams p2 = p;
        p2.sources = 2; p2.reps = 2; p2.T = 6; p2.gap = 9;
        const auto irA = churchIr(21, 10.0, 8.0), irB = churchIr(22, 16.0, 8.0);
        auto a = convolve(makeTestSignal(p2, 0), irA), b = convolve(makeTestSignal(p2, 1), irB);
        std::vector<float> rec(p2.totalLen());
        for (size_t i = 0; i < rec.size(); ++i) rec[i] = 0.25f * (a[i] + b[i]);
        MeasureResult rm = analyzeRecording({rec}, p2);
        check(rm.pairs.size() == 2 && rm.pairs[1].source == 1, "due casse: due risposte (cassa 0 e cassa 1)");
        check(errDb(rm.irRaw[0], irA, size_t(kFs)) < -30 && errDb(rm.irRaw[1], irB, size_t(kFs)) < -30, "ogni cassa ha la sua risposta");
        check(std::fabs(rm.pairs[1].delayMs - rm.pairs[0].delayMs - 6.0) < 0.1, "la differenza di arrivo fra le casse resta (6 ms)");
        for (auto& v : rec) v *= 8.0f;
        for (auto& v : rec) v = std::clamp(v, -1.0f, 1.0f);
        MeasureResult rc = analyzeRecording({rec}, p2);
        bool clip = false;
        for (const auto& c : rc.checks) if (c.code == "clip") clip = true;
        check(clip && rc.verdict == 3, "registrazione in clip: da rifare");
    }

    // --- rapporto JSON
    {
        std::string js = resultJson(r);
        check(js.find("\"verdict\"") != std::string::npos && js.find("rep-rejected") != std::string::npos, "rapporto JSON con verdetto e controlli");
    }

    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%d ok, %d falliti (%.1f s)\n", passes, fails, sec);
    return fails ? 1 : 0;
}
