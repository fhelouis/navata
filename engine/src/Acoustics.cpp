// FCP NAVATA - analisi acustica ISO 3382-1 e ricostruzione della coda.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Acoustics.h"

#include <algorithm>
#include <cmath>

#include "navata/Fft.h"

namespace navata {

namespace {

constexpr double kTiny = 1e-30;
double toDb(double e) { return 10.0 * std::log10(std::max(e, kTiny)); }

struct Line { double slope = 0, icpt = 0, r = 0; bool ok = false; };
Line linreg(const std::vector<double>& x, const std::vector<double>& y) {
    Line l;
    const size_t n = x.size();
    if (n < 2) return l;
    double sx = 0, sy = 0, sxx = 0, sxy = 0, syy = 0;
    for (size_t i = 0; i < n; ++i) { sx += x[i]; sy += y[i]; sxx += x[i] * x[i]; sxy += x[i] * y[i]; syy += y[i] * y[i]; }
    const double dx = n * sxx - sx * sx, dy = n * syy - sy * sy;
    if (dx <= 0) return l;
    l.slope = (n * sxy - sx * sy) / dx;
    l.icpt = (sy - l.slope * sx) / n;
    l.r = dy > 0 ? (n * sxy - sx * sy) / std::sqrt(dx * dy) : 1.0;
    l.ok = true;
    return l;
}

// Media dell'energia a blocchi di 'win' campioni: livelli in dB e istanti (s) al centro dei blocchi.
void envelope(const std::vector<double>& e, size_t win, double fs, std::vector<double>& t, std::vector<double>& db) {
    t.clear(); db.clear();
    for (size_t i = 0; i + win <= e.size(); i += win) {
        double s = 0;
        for (size_t j = i; j < i + win; ++j) s += e[j];
        t.push_back((double(i) + 0.5 * double(win)) / fs);
        db.push_back(toDb(s / double(win)));
    }
}

double meanFrom(const std::vector<double>& e, size_t from) {
    if (from >= e.size()) from = e.size() > 0 ? e.size() - 1 : 0;
    double s = 0;
    for (size_t i = from; i < e.size(); ++i) s += e[i];
    return e.size() > from ? s / double(e.size() - from) : 0.0;
}

// Fase zero, complementari: peso della banda b alla frequenza f.
double smoothStep(double x, double edge, double halfWidth) {
    if (x <= edge - halfWidth) return 0;
    if (x >= edge + halfWidth) return 1;
    double s = std::sin(0.5 * M_PI * (x - edge + halfWidth) / (2.0 * halfWidth));
    return s * s;
}
double bandWeight(int b, double f) {
    const double x = f > 0 ? std::log2(f / 1000.0) : -1e9, k = double(b - 5), hw = 0.25;
    double lo = b == 0 ? 1.0 : smoothStep(x, k - 0.5, hw);
    double hi = b == kBands - 1 ? 0.0 : smoothStep(x, k + 0.5, hw);
    return lo - hi;
}

// Regressione su una curva in dB fra due livelli (prima volta che scende sotto hi, poi sotto lo).
Line fitBetween(const std::vector<double>& db, double fs, double hi, double lo, size_t step) {
    size_t a = db.size(), z = db.size();
    for (size_t i = 0; i < db.size(); ++i) if (db[i] <= hi) { a = i; break; }
    for (size_t i = a; i < db.size(); ++i) if (db[i] <= lo) { z = i; break; }
    std::vector<double> x, y;
    if (a >= db.size() || z >= db.size() || z <= a) return Line();
    for (size_t i = a; i <= z; i += step) { x.push_back(double(i) / fs); y.push_back(db[i]); }
    return linreg(x, y);
}

}  // namespace

double bandCenter(int b) {
    static const double c[kBands] = {31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    return c[std::clamp(b, 0, kBands - 1)];
}
const char* bandName(int b) {
    static const char* n[kBands] = {"31.5", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"};
    return n[std::clamp(b, 0, kBands - 1)];
}

std::vector<std::vector<float>> octaveSplit(const std::vector<float>& x, double fs) {
    std::vector<std::vector<float>> out(kBands, std::vector<float>(x.size(), 0.0f));
    if (x.empty()) return out;
    const size_t n = nextPow2(x.size() + size_t(0.1 * fs));
    std::vector<cplx> X = spectrum(x.data(), x.size(), n), B(n);
    for (int b = 0; b < kBands; ++b) {
        for (size_t i = 0; i <= n / 2; ++i) {
            double w = bandWeight(b, double(i) * fs / double(n));
            B[i] = X[i] * w;
            if (i > 0 && i < n / 2) B[n - i] = X[n - i] * w;
        }
        fft(B, true);
        for (size_t i = 0; i < x.size(); ++i) out[b][i] = float(B[i].real());
    }
    return out;
}

DecayFit lundeby(const std::vector<double>& e, double fs) {
    DecayFit f;
    const size_t N = e.size();
    if (N < size_t(0.05 * fs)) return f;
    std::vector<double> t, db;
    // 1-2: inviluppo a 10 ms, rumore dall'ultimo 10%
    size_t win = std::max<size_t>(1, size_t(0.01 * fs));
    envelope(e, win, fs, t, db);
    if (db.size() < 4) return f;
    double noiseDb = toDb(meanFrom(e, size_t(0.9 * double(N))));
    size_t ipk = size_t(std::max_element(db.begin(), db.end()) - db.begin());
    // 3: retta dal picco fino a 10 dB sopra il rumore
    size_t iend = ipk + 1;
    while (iend < db.size() && db[iend] > noiseDb + 10) ++iend;
    if (iend - ipk < 2) return f;
    Line l = linreg(std::vector<double>(t.begin() + long(ipk), t.begin() + long(iend)),
                    std::vector<double>(db.begin() + long(ipk), db.begin() + long(iend)));
    if (!l.ok || l.slope >= 0) return f;
    // 4: primo punto d'incrocio
    double tc = std::clamp((noiseDb - l.icpt) / l.slope, 0.0, double(N) / fs);
    // 5-9: iterazioni
    for (int it = 0; it < 6; ++it) {
        double dt = (10.0 / -l.slope) / 5.0;  // 5 blocchi ogni 10 dB
        win = std::clamp<size_t>(size_t(dt * fs), 1, std::max<size_t>(1, N / 10));
        envelope(e, win, fs, t, db);
        if (db.size() < 3) break;
        size_t nIdx = std::min(size_t((tc + 7.5 / -l.slope) * fs), size_t(0.9 * double(N)));
        noiseDb = toDb(meanFrom(e, nIdx));
        ipk = size_t(std::max_element(db.begin(), db.end()) - db.begin());
        const double top = std::min(db[ipk], noiseDb + 25.0), bottom = noiseDb + 5.0;
        std::vector<double> xs, ys;
        size_t i = ipk;
        while (i < db.size() && db[i] > top) ++i;
        for (; i < db.size() && db[i] >= bottom; ++i) { xs.push_back(t[i]); ys.push_back(db[i]); }
        if (xs.size() < 2) break;
        Line nl = linreg(xs, ys);
        if (!nl.ok || nl.slope >= 0) break;
        l = nl;
        double tcNew = std::clamp((noiseDb - l.icpt) / l.slope, 0.0, double(N) / fs);
        bool done = std::fabs(tcNew - tc) < 0.001;
        tc = tcNew;
        if (done) break;
    }
    f.ok = true;
    f.slope = l.slope;
    f.icpt = l.icpt;
    f.noiseDb = noiseDb;
    f.cross = tc;
    f.inr = l.icpt - noiseDb;
    const double k = l.slope * std::log(10.0) / 10.0;  // 1/s, negativo
    f.tail = std::pow(10.0, (l.slope * tc + l.icpt) / 10.0) * fs / -k;
    return f;
}

size_t onsetIndex(const std::vector<float>& h) {
    if (h.empty()) return 0;
    size_t pk = 0;
    float m = 0;
    for (size_t i = 0; i < h.size(); ++i) if (std::fabs(h[i]) > m) { m = std::fabs(h[i]); pk = i; }
    const float thr = m * 0.1f;  // -20 dB
    for (size_t i = 0; i <= pk; ++i) if (std::fabs(h[i]) >= thr) return i;
    return pk;
}

Params analyze(const std::vector<float>& h, size_t t0, double fs) {
    Params p;
    if (t0 >= h.size()) return p;
    std::vector<double> e(h.size() - t0);
    for (size_t i = 0; i < e.size(); ++i) e[i] = double(h[t0 + i]) * double(h[t0 + i]);
    p.fit = lundeby(e, fs);
    if (!p.fit.ok) return p;
    const size_t ic = std::min(e.size(), size_t(p.fit.cross * fs));
    if (ic < 2) return p;
    // Schroeder con compensazione
    std::vector<double> edc(ic);
    double acc = p.fit.tail;
    for (size_t i = ic; i-- > 0;) { acc += e[i]; edc[i] = acc; }
    const double total = edc[0];
    for (auto& v : edc) v = toDb(v / total);
    const size_t step = std::max<size_t>(1, size_t(fs / 2000));
    Line le = fitBetween(edc, fs, 0.0, -10.0, step), l20 = fitBetween(edc, fs, -5.0, -25.0, step),
         l30 = fitBetween(edc, fs, -5.0, -35.0, step);
    if (le.ok && le.slope < 0) p.edt = -60.0 / le.slope;
    if (l20.ok && l20.slope < 0) { p.t20 = -60.0 / l20.slope; p.r20 = -l20.r; }
    if (l30.ok && l30.slope < 0) { p.t30 = -60.0 / l30.slope; p.r30 = -l30.r; }
    p.edtValid = p.edt > 0 && p.fit.inr >= 20;
    p.t20Valid = p.t20 > 0 && p.fit.inr >= 35;
    p.t30Valid = p.t30 > 0 && p.fit.inr >= 45;
    if (p.t20 > 0 && p.t30 > 0) p.curvature = 100.0 * (p.t30 / p.t20 - 1.0);
    // energie
    const size_t i50 = std::min(ic, size_t(0.05 * fs)), i80 = std::min(ic, size_t(0.08 * fs));
    double e50 = 0, e80 = 0, et = 0, tm = 0;
    for (size_t i = 0; i < ic; ++i) {
        if (i < i50) e50 += e[i];
        if (i < i80) e80 += e[i];
        et += e[i];
        tm += e[i] * double(i) / fs;
    }
    const double k = p.fit.slope * std::log(10.0) / 10.0, tc = double(ic) / fs;
    const double e0 = std::pow(10.0, (p.fit.slope * tc + p.fit.icpt) / 10.0) * fs;
    et += p.fit.tail;
    tm += e0 * (tc / -k + 1.0 / (k * k));
    p.c50 = toDb(e50 / std::max(et - e50, kTiny));
    p.c80 = toDb(e80 / std::max(et - e80, kTiny));
    p.d50 = 100.0 * e50 / std::max(et, kTiny);
    p.ts = 1000.0 * tm / std::max(et, kTiny);
    p.ok = true;
    return p;
}

Rebuilt rebuildTail(const std::vector<float>& h, size_t t0, double fs, double depthDb) {
    Rebuilt r;
    r.h.assign(h.size(), 0.0f);
    if (h.empty() || t0 >= h.size()) { r.h = h; r.lengthSec = double(h.size()) / fs; return r; }
    auto bands = octaveSplit(h, fs);
    std::vector<DecayFit> fits(kBands);
    std::vector<std::vector<double>> energy(kBands);
    for (int b = 0; b < kBands; ++b) {
        auto& e = energy[b];
        e.resize(h.size() - t0);
        for (size_t i = 0; i < e.size(); ++i) e[i] = double(bands[b][t0 + i]) * double(bands[b][t0 + i]);
        fits[b] = lundeby(e, fs);
        if (fits[b].ok && fits[b].inr < 10) fits[b].ok = false;
    }
    // bande senza retta: pendenza della banda valida più vicina, livello iniziale dai primi 20 ms
    for (int b = 0; b < kBands; ++b) {
        if (fits[b].ok) continue;
        int best = -1;
        for (int d = 1; d < kBands && best < 0; ++d) {
            if (b - d >= 0 && fits[b - d].ok) best = b - d;
            else if (b + d < kBands && fits[b + d].ok) best = b + d;
        }
        const auto& e = energy[b];
        if (best < 0 || e.empty()) continue;
        DecayFit f = fits[best];
        size_t n20 = std::min(e.size(), size_t(0.02 * fs));
        double s = 0;
        for (size_t i = 0; i < n20; ++i) s += e[i];
        f.icpt = toDb(s / double(std::max<size_t>(1, n20)));
        f.noiseDb = toDb(meanFrom(e, size_t(0.9 * double(e.size()))));
        f.ok = true;
        fits[b] = f;
    }
    double peakDb = -1e9;
    for (const auto& f : fits) if (f.ok) peakDb = std::max(peakDb, f.icpt);
    double endSec = 0;
    for (int b = 0; b < kBands; ++b) {
        const DecayFit& f = fits[b];
        if (!f.ok) {  // nessuna informazione: la banda resta com'è fino in fondo
            for (size_t i = 0; i < h.size(); ++i) r.h[i] += bands[b][i];
            endSec = double(h.size() - t0) / fs;
            continue;
        }
        const double nLin = std::pow(10.0, f.noiseDb / 10.0);
        for (size_t i = 0; i < h.size(); ++i) {
            double g = 1.0;
            if (i >= t0) {
                double t = double(i - t0) / fs, s = std::pow(10.0, (f.slope * t + f.icpt) / 10.0);
                g = std::sqrt(s / (s + nLin));
            }
            r.h[i] += float(g * bands[b][i]);
        }
        endSec = std::max(endSec, (peakDb - depthDb - f.icpt) / f.slope);
    }
    size_t len = std::min(h.size(), t0 + size_t(std::max(0.05, endSec) * fs));
    r.h.resize(len);
    // dissolvenza finale (20 ms)
    size_t fade = std::min(len, size_t(0.02 * fs));
    for (size_t i = 0; i < fade; ++i) {
        double w = 0.5 * (1.0 + std::cos(M_PI * double(i + 1) / double(fade)));
        r.h[len - fade + i] *= float(w);
    }
    r.lengthSec = double(len) / fs;
    return r;
}

}  // namespace navata
