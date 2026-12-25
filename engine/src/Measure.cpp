// FCP NAVATA - misura con lo sweep esponenziale (Farina), controlli della ripresa e analisi.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Measure.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "navata/Fft.h"
#include "navata/Json.h"

namespace navata {

namespace {

constexpr double kTiny = 1e-30;
double toDb(double e) { return 10.0 * std::log10(std::max(e, kTiny)); }
double ampDb(double a) { return 20.0 * std::log10(std::max(a, 1e-15)); }

double smoothStep(double x, double edge, double hw) {
    if (x <= edge - hw) return 0;
    if (x >= edge + hw) return 1;
    double s = std::sin(0.5 * M_PI * (x - edge + hw) / (2.0 * hw));
    return s * s;
}

// Sweep con costante L data, da f1 fino a fEnd (serve anche per la ricerca a frequenza ridotta).
std::vector<float> sweepFromL(double L, double f1, double fEnd, double fs, double amp, bool fadeOut) {
    const double T = L * std::log(fEnd / f1);
    const size_t n = size_t(std::llround(T * fs));
    std::vector<float> x(n);
    const double tin = L * std::log(std::pow(2.0, 1.0 / 6.0)), tout = L * std::log(std::pow(2.0, 1.0 / 12.0));
    for (size_t i = 0; i < n; ++i) {
        double t = double(i) / fs, w = 1.0;
        if (t < tin) w = 0.5 * (1.0 - std::cos(M_PI * t / tin));
        double te = T - t;
        if (fadeOut && te < tout) w *= 0.5 * (1.0 - std::cos(M_PI * std::max(0.0, te) / tout));
        x[i] = float(amp * w * std::sin(2.0 * M_PI * f1 * L * (std::exp(t / L) - 1.0)));
    }
    return x;
}

// Filtro inverso regolarizzato: conj(X) / (|X|^2 + eps(f)), eps grande fuori dalla banda dello sweep.
std::vector<cplx> inverseFilter(const std::vector<float>& sweep, size_t n, double fs, double f1, double f2) {
    std::vector<cplx> X = spectrum(sweep.data(), sweep.size(), n);
    double mx = 0;
    for (size_t i = 0; i <= n / 2; ++i) mx = std::max(mx, std::norm(X[i]));
    const double lo = std::log2(f1), hi = std::log2(f2);
    for (size_t i = 0; i < n; ++i) {
        size_t k = i <= n / 2 ? i : n - i;
        double f = double(k) * fs / double(n), x = f > 0 ? std::log2(f) : -1e9;
        double out = 1.0 - smoothStep(x, lo, 0.25) + smoothStep(x, hi, 0.1);  // 1 fuori banda, 0 dentro
        double eps = mx * (1e-6 + std::clamp(out, 0.0, 1.0));
        X[i] = std::conj(X[i]) / (std::norm(X[i]) + eps);
    }
    return X;
}

// Deconvoluzione di un tratto (circolare su n punti: le armoniche finiscono in fondo, a ritardi negativi).
std::vector<double> deconvolve(const std::vector<float>& rec, size_t start, size_t len, const std::vector<cplx>& inv) {
    const size_t n = inv.size();
    std::vector<cplx> Y(n);
    for (size_t i = 0; i < len && start + i < rec.size(); ++i) Y[i] = rec[start + i];
    fft(Y, false);
    for (size_t i = 0; i < n; ++i) Y[i] *= inv[i];
    fft(Y, true);
    std::vector<double> h(n);
    for (size_t i = 0; i < n; ++i) h[i] = Y[i].real();
    return h;
}

void addCheck(MeasureResult& r, const char* code, int sev, int s, int m, int rep, double v) {
    Check c;
    c.code = code; c.severity = sev; c.source = s; c.mic = m; c.rep = rep; c.value = v;
    r.checks.push_back(c);
}

// Media dell'INR nelle bande centrali (500 Hz - 2 kHz).
double midInr(const PairResult& p) {
    double s = 0;
    int n = 0;
    for (int b = 4; b <= 6 && b < int(p.bands.size()); ++b)
        if (p.bands[b].fit.ok) { s += p.bands[b].fit.inr; ++n; }
    return n ? s / n : (p.broadband.fit.ok ? p.broadband.fit.inr : 0.0);
}

// Numeri unici di una sola ripetizione (parte lineare della deconvoluzione).
Single repSingle(const std::vector<double>& full, size_t lin, double fs) {
    std::vector<float> h(std::min(lin, full.size()));
    for (size_t i = 0; i < h.size(); ++i) h[i] = float(full[i]);
    const size_t t0 = onsetIndex(h);
    auto bands = octaveSplit(h, fs);
    std::vector<Params> q(kBands);
    for (int b = 2; b <= 8; ++b) q[size_t(b)] = analyze(bands[size_t(b)], t0, fs);
    return singleNumbers(q, directToReverberant(h, t0, fs));
}

// Parte comune: taglio, analisi, coda ricostruita, normalizzazione, controlli finali e consigli.
// irs: una risposta per coppia, tutte sulla stessa linea del tempo.
void finish(MeasureResult& r, std::vector<std::vector<float>> irs, const MeasureOptions& opt, bool trim) {
    const double fs = r.params.fs;
    size_t trimAt = 0;
    std::vector<size_t> onsets(irs.size(), 0);
    for (size_t i = 0; i < irs.size(); ++i) onsets[i] = onsetIndex(irs[i]);
    if (trim && !opt.keepDelay && !irs.empty()) {
        size_t first = *std::min_element(onsets.begin(), onsets.end());
        size_t keep = size_t(opt.keepBeforeMs * 1e-3 * fs);
        trimAt = first > keep ? first - keep : 0;
    }
    r.trimMs = 1000.0 * double(trimAt) / fs;
    r.irRaw.clear();
    r.irClean.clear();
    size_t maxLen = 0;
    for (size_t i = 0; i < irs.size(); ++i) {
        std::vector<float> h(irs[i].begin() + long(std::min(trimAt, irs[i].size())), irs[i].end());
        PairResult& pr = r.pairs[i];
        const size_t t0 = onsets[i] - std::min(trimAt, onsets[i]);
        pr.delayMs = 1000.0 * double(onsets[i]) / fs - (opt.latencyMs >= 0 ? opt.latencyMs : 0.0);
        pr.broadband = analyze(h, t0, fs);
        auto bands = octaveSplit(h, fs);
        pr.bands.resize(kBands);
        for (int b = 0; b < kBands; ++b) pr.bands[b] = analyze(bands[b], t0, fs);
        Rebuilt rb = rebuildTail(h, t0, fs);
        pr.lengthSec = rb.lengthSec;
        pr.drrDb = directToReverberant(rb.h, t0, fs);
        pr.single = singleNumbers(pr.bands, pr.drrDb);
        maxLen = std::max(maxLen, rb.h.size());
        r.irRaw.push_back(std::move(h));
        r.irClean.push_back(std::move(rb.h));
    }
    // stessa lunghezza per tutte le coppie (la matrice si usa insieme); la grezza resta lunga quanto la misura
    for (auto& h : r.irClean) h.resize(maxLen, 0.0f);
    float mx = 0;
    for (const auto* set : {&r.irRaw, &r.irClean})
        for (const auto& h : *set) for (float v : h) mx = std::max(mx, std::fabs(v));
    if (mx > 0) {
        const float g = 0.5f / mx;  // -6 dBFS
        r.normGainDb = ampDb(g);
        for (auto* set : {&r.irRaw, &r.irClean})
            for (auto& h : *set) for (auto& v : h) v *= g;
    }
    // INR e verdetto
    double worstInr = 1e9;
    for (const auto& p : r.pairs) {
        double inr = midInr(p);
        worstInr = std::min(worstInr, inr);
        if (inr < 35) addCheck(r, "inr-low", 2, p.source, p.mic, -1, inr);
        else if (inr < 45) addCheck(r, "inr-low", 1, p.source, p.mic, -1, inr);
        else addCheck(r, "inr-ok", 0, p.source, p.mic, -1, inr);
    }
    int sev = 0;
    for (const auto& c : r.checks) sev = std::max(sev, c.severity);
    if (sev >= 2 || worstInr < 35) r.verdict = 3;
    else if (worstInr < 45) r.verdict = 2;
    else if (worstInr < 60 || sev == 1) r.verdict = 1;
    else r.verdict = 0;
    // tempo di riverbero più lungo (125 Hz - 4 kHz) e consigli
    double rt = 0;
    for (const auto& p : r.pairs)
        for (int b = 2; b <= 7 && b < int(p.bands.size()); ++b) {
            const Params& q = p.bands[b];
            double v = q.t30Valid ? q.t30 : q.t20Valid ? q.t20 : q.edtValid ? q.edt : 0.0;
            rt = std::max(rt, v);
        }
    if (rt <= 0)
        for (const auto& p : r.pairs) if (p.broadband.fit.ok) rt = std::max(rt, -60.0 / p.broadband.fit.slope);
    r.rtMax = rt;
    const SweepParams& sp = r.params;
    double T = std::clamp(std::ceil(std::max(10.0, 3.0 * rt)), 10.0, 60.0);
    int reps = std::max(sp.reps, 3);
    if (worstInr < 1e8 && worstInr < 55) {
        // ogni raddoppio della durata dà +3 dB, ogni raddoppio delle ripetizioni anche
        double need = std::pow(10.0, (55.0 - worstInr) / 10.0);
        double tNow = std::max(sp.T, 1.0);
        T = std::clamp(std::ceil(std::max(T, tNow * std::min(need, 4.0))), 10.0, 60.0);
        double left = need / (T / tNow);
        if (left > 1) reps = std::clamp(int(std::ceil(sp.reps * left)), reps, 8);
    }
    r.suggestT = T;
    r.suggestGap = std::clamp(std::ceil(1.5 * rt + 1.0), 3.0, 40.0);
    r.suggestReps = reps;
}

}  // namespace

// Ricampionamento a sinc finestrata (Blackman, 32 campioni per lato, tabella di 512 fasi): out[n] = in(n * ratio).
std::vector<float> resample(const std::vector<float>& in, double ratio) {
    const int half = 32, phases = 512;
    const double fc = std::min(1.0, 1.0 / ratio) * 0.97;
    std::vector<float> table(size_t((phases + 1) * 2 * half));
    for (int p = 0; p <= phases; ++p)
        for (int k = 0; k < 2 * half; ++k) {
            double x = double(k - half + 1) - double(p) / phases;  // distanza dal punto
            double s = std::fabs(x) < 1e-12 ? 1.0 : std::sin(M_PI * fc * x) / (M_PI * fc * x);
            double w = 0.42 + 0.5 * std::cos(M_PI * x / half) + 0.08 * std::cos(2.0 * M_PI * x / half);
            table[size_t(p * 2 * half + k)] = float(fc * s * (std::fabs(x) < half ? w : 0.0));
        }
    const size_t n = size_t(double(in.size()) / ratio);
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i) {
        double t = double(i) * ratio;
        long base = long(std::floor(t));
        double fr = t - double(base);
        int p = int(fr * phases);
        double a = fr * phases - p;
        const float* t0 = &table[size_t(p * 2 * half)];
        const float* t1 = &table[size_t((p + 1) * 2 * half)];
        double acc = 0;
        for (int k = 0; k < 2 * half; ++k) {
            long j = base - half + 1 + k;
            if (j < 0 || j >= long(in.size())) continue;
            acc += in[size_t(j)] * ((1.0 - a) * t0[k] + a * t1[k]);
        }
        out[i] = float(acc);
    }
    return out;
}

double SweepParams::f2eff() const { return std::min(f2, 0.46 * fs); }
double SweepParams::L() const {
    const double r = std::log(f2eff() / f1);
    return std::max(1.0, std::round(f1 * T / r)) / f1;
}
size_t SweepParams::sweepLen() const { return size_t(std::llround(L() * std::log(f2eff() / f1) * fs)); }
size_t SweepParams::slotLen() const { return sweepLen() + size_t(std::llround(gap * fs)); }
size_t SweepParams::start(int source, int rep) const {
    return size_t(std::llround(preroll * fs)) + size_t(source * reps + rep) * slotLen();
}
size_t SweepParams::totalLen() const { return start(sources, 0); }

std::vector<float> makeSweep(const SweepParams& p) {
    return sweepFromL(p.L(), p.f1, p.f2eff(), p.fs, std::pow(10.0, p.levelDb / 20.0), true);
}

std::vector<float> makeTestSignal(const SweepParams& p, int source) {
    std::vector<float> out(p.totalLen(), 0.0f);
    const auto sw = makeSweep(p);
    for (int r = 0; r < p.reps; ++r) {
        const size_t s = p.start(source, r);
        for (size_t i = 0; i < sw.size() && s + i < out.size(); ++i) out[s + i] = sw[i];
    }
    return out;
}

MeasureResult analyzeRecording(const std::vector<std::vector<float>>& rec, const SweepParams& p, const MeasureOptions& opt) {
    MeasureResult r;
    r.params = p;
    r.mics = int(rec.size());
    if (rec.empty()) { addCheck(r, "no-signal", 2, -1, -1, -1, 0); r.verdict = 3; return r; }
    const double fs = p.fs;
    const auto sw = makeSweep(p);
    const size_t slot = p.slotLen(), lin = slot - sw.size(), n = nextPow2(slot + sw.size());
    const auto inv = inverseFilter(sw, n, fs, p.f1, p.f2eff());
    const double L = p.L();

    // rumore di fondo dal silenzio iniziale (senza i primi 200 ms e gli ultimi 50 ms)
    std::vector<double> noiseDb(rec.size(), -200);
    std::vector<std::vector<double>> noiseBand(rec.size());
    const size_t nA = size_t(0.2 * fs), nB = size_t(std::max(0.0, p.preroll - 0.05) * fs);
    for (size_t m = 0; m < rec.size(); ++m) {
        if (nB <= nA + size_t(0.1 * fs) || nB > rec[m].size()) continue;
        std::vector<float> seg(rec[m].begin() + long(nA), rec[m].begin() + long(nB));
        double s = 0;
        for (float v : seg) s += double(v) * v;
        noiseDb[m] = toDb(s / double(seg.size()));
        auto bands = octaveSplit(seg, fs);
        for (int b = 0; b < kBands; ++b) {
            double e = 0;
            for (float v : bands[b]) e += double(v) * v;
            noiseBand[m].push_back(toDb(e / double(seg.size())));
        }
    }

    std::vector<std::vector<float>> irs;
    for (int s = 0; s < p.sources; ++s)
        for (size_t m = 0; m < rec.size(); ++m) {
            PairResult pr;
            pr.source = s; pr.mic = int(m);
            pr.noiseDb = noiseDb[m];
            pr.noiseBandDb = noiseBand[m];
            // livello e clip durante gli sweep di questa cassa
            float peak = 0;
            size_t clips = 0;
            for (int rep = 0; rep < p.reps; ++rep) {
                const size_t a = p.start(s, rep);
                for (size_t i = a; i < a + slot && i < rec[m].size(); ++i) {
                    float v = std::fabs(rec[m][i]);
                    peak = std::max(peak, v);
                    if (v >= 0.999f) ++clips;
                }
            }
            pr.recPeakDb = ampDb(peak);
            if (clips) addCheck(r, "clip", 2, s, int(m), -1, double(clips));
            else if (pr.recPeakDb > -1) addCheck(r, "hot-level", 1, s, int(m), -1, pr.recPeakDb);
            if (pr.recPeakDb < -60) addCheck(r, "no-signal", 2, s, int(m), -1, pr.recPeakDb);
            else if (pr.recPeakDb < -30) addCheck(r, "low-level", 1, s, int(m), -1, pr.recPeakDb);
            if (pr.noiseDb > -45) addCheck(r, "noise", 1, s, int(m), -1, pr.noiseDb);

            // deconvoluzione di ogni ripetizione
            std::vector<std::vector<double>> full(size_t(p.reps));
            for (int rep = 0; rep < p.reps; ++rep) full[size_t(rep)] = deconvolve(rec[m], p.start(s, rep), slot, inv);
            // mediana campione per campione nella parte lineare, distanza di ogni ripetizione dalla mediana
            std::vector<double> med(lin);
            std::vector<double> tmp(size_t(p.reps));
            double emed = 0;
            for (size_t i = 0; i < lin; ++i) {
                for (int rep = 0; rep < p.reps; ++rep) tmp[size_t(rep)] = full[size_t(rep)][i];
                std::nth_element(tmp.begin(), tmp.begin() + long(tmp.size() / 2), tmp.end());
                double v = tmp[tmp.size() / 2];
                if (tmp.size() % 2 == 0) v = 0.5 * (v + *std::max_element(tmp.begin(), tmp.begin() + long(tmp.size() / 2)));
                med[i] = v;
                emed += v * v;
            }
            std::vector<double> spread(size_t(p.reps));
            for (int rep = 0; rep < p.reps; ++rep) {
                double d = 0;
                for (size_t i = 0; i < lin; ++i) { double x = full[size_t(rep)][i] - med[i]; d += x * x; }
                spread[size_t(rep)] = toDb(d / std::max(emed, kTiny));
            }
            std::vector<int> keep;
            if (p.reps >= 3) {
                std::vector<double> sorted = spread;
                std::sort(sorted.begin(), sorted.end());
                const double ref = sorted[sorted.size() / 2];
                for (int rep = 0; rep < p.reps; ++rep)
                    if (spread[size_t(rep)] <= ref + 6.0 || spread[size_t(rep)] < -50.0) keep.push_back(rep);
                    else { pr.repsRejected.push_back(rep); addCheck(r, "rep-rejected", 1, s, int(m), rep, spread[size_t(rep)]); }
            } else {
                for (int rep = 0; rep < p.reps; ++rep) keep.push_back(rep);
                if (p.reps == 2 && spread[0] > -25.0) addCheck(r, "reps-differ", 1, s, int(m), -1, spread[0]);
            }
            pr.repsUsed = int(keep.size());
            // le ripetizioni tenute, confrontate in JND: dice quanto la misura si ripete rispetto a cio' che si sente
            if (keep.size() >= 2) {
                std::vector<Single> one;
                for (int k : keep) one.push_back(repSingle(full[size_t(k)], lin, fs));
                double worst = 0;
                int which = -1;
                for (size_t i = 0; i < one.size(); ++i)
                    for (size_t j = i + 1; j < one.size(); ++j) {
                        int w = -1;
                        const double d = jndDistance(one[i], one[j], &w);
                        if (d > worst) { worst = d; which = w; }
                    }
                pr.repJnd = worst;
                pr.repJndParam = which;
                addCheck(r, "reps-jnd", worst > 1.0 ? 1 : 0, s, int(m), -1, worst);
                r.checks.back().param = which;
            }
            double sp = 0;
            for (int k : keep) sp += std::pow(10.0, spread[size_t(k)] / 10.0);
            pr.repSpreadDb = toDb(sp / double(std::max<size_t>(1, keep.size())));
            // media delle ripetizioni tenute (anche la parte delle armoniche)
            std::vector<double> avg(n, 0.0);
            for (int k : keep) for (size_t i = 0; i < n; ++i) avg[i] += full[size_t(k)][i];
            for (auto& v : avg) v /= double(keep.size());
            std::vector<float> h(lin);
            for (size_t i = 0; i < lin; ++i) h[i] = float(avg[i]);
            // distorsione: le armoniche k arrivano L ln k secondi prima della risposta lineare
            const size_t d0 = onsetIndex(h), pre = size_t(0.001 * fs);
            auto winEnergy = [&](long c, size_t w) {
                double e = 0;
                for (long i = c - long(pre); i < c + long(w); ++i) {
                    long j = ((i % long(n)) + long(n)) % long(n);
                    e += avg[size_t(j)] * avg[size_t(j)];
                }
                return e;
            };
            const size_t w = std::min(size_t(0.05 * fs), size_t(0.5 * L * std::log(1.5) * fs));
            const double elin = winEnergy(long(d0), w);
            pr.h2Db = toDb(winEnergy(long(d0) - long(std::llround(L * std::log(2.0) * fs)), w) / std::max(elin, kTiny));
            pr.h3Db = toDb(winEnergy(long(d0) - long(std::llround(L * std::log(3.0) * fs)), w) / std::max(elin, kTiny));
            if (std::max(pr.h2Db, pr.h3Db) > -30) addCheck(r, "distortion", 1, s, int(m), -1, std::max(pr.h2Db, pr.h3Db));
            r.pairs.push_back(pr);
            irs.push_back(std::move(h));
        }
    r.timeRef = true;
    finish(r, std::move(irs), opt, true);
    return r;
}

MeasureResult analyzeExternal(std::vector<std::vector<float>> rec, const SweepParams& p, const MeasureOptions& opt, double* ppmOut) {
    if (ppmOut) *ppmOut = 0;
    if (rec.empty() || rec[0].empty()) return analyzeRecording(rec, p, opt);
    const double fs = p.fs, L = p.L();
    const int K = p.sources * p.reps;
    // canale più forte
    size_t best = 0;
    double bestE = -1;
    for (size_t m = 0; m < rec.size(); ++m) {
        double e = 0;
        for (float v : rec[m]) e += double(v) * v;
        if (e > bestE) { bestE = e; best = m; }
    }
    // ricerca grossolana a 1/8 della frequenza (media a blocchi)
    const int D = 8;
    const double fsD = fs / D;
    std::vector<float> dec(rec[best].size() / D);
    for (size_t i = 0; i < dec.size(); ++i) {
        float s = 0;
        for (int k = 0; k < D; ++k) s += rec[best][i * D + size_t(k)];
        dec[i] = s / D;
    }
    const auto swD = sweepFromL(L, p.f1, std::min(p.f2eff(), 0.4 * fsD), fsD, 1.0, false);
    const size_t nD = nextPow2(dec.size() + swD.size());
    const auto invD = inverseFilter(swD, nD, fsD, p.f1, std::min(p.f2eff(), 0.4 * fsD));
    auto hD = deconvolve(dec, 0, dec.size(), invD);
    std::vector<double> mag(dec.size());
    for (size_t i = 0; i < dec.size(); ++i) mag[i] = std::fabs(hD[i]);
    const size_t slotD = p.slotLen() / D;
    std::vector<size_t> peaks;
    for (int k = 0; k < K; ++k) {
        size_t pk = size_t(std::max_element(mag.begin(), mag.end()) - mag.begin());
        if (mag[pk] <= 0) break;
        peaks.push_back(pk * D);
        size_t a = pk > slotD / 2 ? pk - slotD / 2 : 0, z = std::min(mag.size(), pk + slotD / 2);
        for (size_t i = a; i < z; ++i) mag[i] = 0;
    }
    std::sort(peaks.begin(), peaks.end());
    // affinamento a piena frequenza
    const auto sw = makeSweep(p);
    const size_t slot = p.slotLen(), n = nextPow2(slot + sw.size());
    const auto inv = inverseFilter(sw, n, fs, p.f1, p.f2eff());
    const size_t back = size_t(0.5 * fs);
    std::vector<double> q;
    for (size_t pk : peaks) {
        size_t a = pk > back ? pk - back : 0;
        auto h = deconvolve(rec[best], a, slot, inv);
        size_t lim = std::min(slot, size_t(back + 0.2 * fs));
        size_t im = 0;
        for (size_t i = 0; i < lim; ++i) if (std::fabs(h[i]) > std::fabs(h[im])) im = i;
        q.push_back(double(a + im));
    }
    double ratio = 1.0;
    if (q.size() >= 2) {
        // q_i = a + b * i * slot  ->  ratio = b
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        const double nq = double(q.size());
        for (size_t i = 0; i < q.size(); ++i) { double x = double(i) * double(slot); sx += x; sy += q[i]; sxx += x * x; sxy += x * q[i]; }
        ratio = (nq * sxy - sx * sy) / (nq * sxx - sx * sx);
    }
    const double ppm = (ratio - 1.0) * 1e6;
    if (ppmOut) *ppmOut = ppm;
    if (std::fabs(ppm) > 1.0 && std::fabs(ppm) < 2000.0) {
        for (auto& c : rec) c = resample(c, ratio);
        for (auto& v : q) v /= ratio;
    }
    // allineamento: il primo arrivo va 5 ms dopo l'inizio teorico del primo sweep
    long shift = 0;
    if (!q.empty()) shift = long(std::llround(q[0])) - long(p.start(0, 0)) - long(0.005 * fs);
    std::vector<std::vector<float>> al(rec.size(), std::vector<float>(p.totalLen(), 0.0f));
    for (size_t m = 0; m < rec.size(); ++m)
        for (size_t i = 0; i < al[m].size(); ++i) {
            long j = long(i) + shift;
            if (j >= 0 && j < long(rec[m].size())) al[m][i] = rec[m][size_t(j)];
        }
    SweepParams pp = p;
    MeasureOptions o2 = opt;
    MeasureResult r = analyzeRecording(al, pp, o2);
    r.timeRef = false;   // un altro registratore: l'istante dello sweep non si conosce
    if (shift < 0 && double(-shift) > 0.5 * p.preroll * fs) addCheck(r, "preroll-short", 0, -1, -1, -1, double(-shift) / fs);
    if (int(q.size()) < K) addCheck(r, "sweeps-missing", 2, -1, -1, -1, double(q.size()));
    if (q.size() >= 2) addCheck(r, "drift", std::fabs(ppm) > 200 ? 1 : 0, -1, -1, -1, ppm);
    else addCheck(r, "drift-unknown", 0, -1, -1, -1, 0);
    return r;
}

MeasureResult analyzeImpulses(const std::vector<std::vector<float>>& rec, double fs, const MeasureOptions& opt) {
    MeasureResult r;
    r.params.fs = fs;
    r.params.reps = 1;
    r.mics = int(rec.size());
    if (rec.empty() || rec[0].empty()) { addCheck(r, "no-signal", 2, -1, -1, -1, 0); r.verdict = 3; return r; }
    // canale più forte, eventi sopra -12 dB del colpo più forte, distanti almeno 1 s
    size_t best = 0;
    float bestPk = 0;
    for (size_t m = 0; m < rec.size(); ++m)
        for (float v : rec[m]) if (std::fabs(v) > bestPk) { bestPk = std::fabs(v); best = m; }
    std::vector<float> mag(rec[best].size());
    for (size_t i = 0; i < mag.size(); ++i) mag[i] = std::fabs(rec[best][i]);
    std::vector<size_t> ev;
    const size_t guard = size_t(1.0 * fs);
    for (int k = 0; k < 20; ++k) {
        size_t pk = size_t(std::max_element(mag.begin(), mag.end()) - mag.begin());
        if (mag[pk] < bestPk * 0.25f) break;
        ev.push_back(pk);
        for (size_t i = pk > guard ? pk - guard : 0; i < std::min(mag.size(), pk + guard); ++i) mag[i] = 0;
    }
    std::sort(ev.begin(), ev.end());
    // ogni evento: da 50 ms prima fino al successivo (massimo 20 s); si tiene quello con l'INR migliore
    double bestInr = -1e9;
    size_t pick = 0, pickEnd = 0;
    for (size_t e = 0; e < ev.size(); ++e) {
        size_t a = ev[e] > size_t(0.05 * fs) ? ev[e] - size_t(0.05 * fs) : 0;
        size_t z = e + 1 < ev.size() ? ev[e + 1] - size_t(0.05 * fs) : rec[best].size();
        z = std::min(z, a + size_t(20 * fs));
        std::vector<float> h(rec[best].begin() + long(a), rec[best].begin() + long(z));
        auto bands = octaveSplit(h, fs);
        Params pm = analyze(bands[5], onsetIndex(h), fs);
        double inr = pm.fit.ok ? pm.fit.inr : -1e8;
        if (inr > bestInr) { bestInr = inr; pick = a; pickEnd = z; }
    }
    if (ev.empty()) { addCheck(r, "no-signal", 2, -1, -1, -1, 0); r.verdict = 3; return r; }
    addCheck(r, "impulses", 0, -1, -1, -1, double(ev.size()));
    std::vector<std::vector<float>> irs;
    for (size_t m = 0; m < rec.size(); ++m) {
        PairResult pr;
        pr.mic = int(m);
        pr.repsUsed = 1;
        float pk = 0;
        size_t clips = 0;
        for (size_t i = pick; i < pickEnd; ++i) { float v = std::fabs(rec[m][i]); pk = std::max(pk, v); if (v >= 0.999f) ++clips; }
        pr.recPeakDb = ampDb(pk);
        if (clips) addCheck(r, "clip", 2, 0, int(m), -1, double(clips));
        r.pairs.push_back(pr);
        irs.emplace_back(rec[m].begin() + long(pick), rec[m].begin() + long(pickEnd));
    }
    finish(r, std::move(irs), opt, true);
    return r;
}

MeasureResult analyzeIr(const std::vector<std::vector<float>>& ir, double fs) {
    MeasureResult r;
    r.params.fs = fs;
    r.params.reps = 1;
    r.mics = int(ir.size());
    for (size_t m = 0; m < ir.size(); ++m) {
        PairResult pr;
        pr.mic = int(m);
        float pk = 0;
        for (float v : ir[m]) pk = std::max(pk, std::fabs(v));
        pr.recPeakDb = ampDb(pk);
        pr.repsUsed = 1;
        r.pairs.push_back(pr);
    }
    MeasureOptions o;
    o.keepDelay = true;
    finish(r, ir, o, false);
    return r;
}

std::string resultJson(const MeasureResult& r) {
    JsonWriter j;
    j.begin();
    j.text("type", "result");
    j.num("verdict", r.verdict);
    j.num("fs", r.params.fs);
    j.num("sources", r.params.sources);
    j.num("mics", r.mics);
    j.begin("sweep");
    j.num("f1", r.params.f1); j.num("f2", r.params.f2eff()); j.num("T", double(r.params.sweepLen()) / r.params.fs);
    j.num("gap", r.params.gap); j.num("reps", r.params.reps); j.num("level", r.params.levelDb);
    j.end();
    j.num("rtMax", r.rtMax);
    j.num("suggestT", r.suggestT); j.num("suggestGap", r.suggestGap); j.num("suggestReps", r.suggestReps);
    j.num("normGainDb", r.normGainDb); j.num("trimMs", r.trimMs); j.raw("timeRef", r.timeRef ? "true" : "false");
    j.beginArray("bands");
    for (int b = 0; b < kBands; ++b) j.text(nullptr, bandName(b));
    j.endArray();
    auto params = [&](const char* key, const Params& q) {
        j.begin(key);
        j.raw("ok", q.ok ? "true" : "false");
        j.num("edt", q.edtValid ? q.edt : 0); j.num("t20", q.t20Valid ? q.t20 : 0); j.num("t30", q.t30Valid ? q.t30 : 0);
        j.num("t20raw", q.t20); j.num("t30raw", q.t30);
        j.num("c50", q.c50); j.num("c80", q.c80); j.num("d50", q.d50); j.num("ts", q.ts);
        j.num("inr", q.fit.ok ? q.fit.inr : 0); j.num("noise", q.fit.noiseDb); j.num("cross", q.fit.cross);
        j.num("curv", q.curvature);
        j.end();
    };
    j.beginArray("pairs");
    for (const auto& p : r.pairs) {
        j.begin();
        j.num("source", p.source); j.num("mic", p.mic);
        j.num("recPeak", p.recPeakDb); j.num("noise", p.noiseDb); j.num("delayMs", p.delayMs);
        j.num("h2", p.h2Db); j.num("h3", p.h3Db);
        j.num("repsUsed", p.repsUsed); j.num("repSpread", p.repSpreadDb);
        j.num("length", p.lengthSec);
        j.num("drr", p.drrDb);
        // numeri unici (ISO 3382-1, 500 Hz-1 kHz) e la JND di ognuno attorno al suo valore: l'app confronta le posizioni
        j.begin("single");
        for (int q = 0; q < kJndParams; ++q) {
            if (p.single.ok[q]) j.num(jndKey(q), p.single.v[q]);
            else j.raw(jndKey(q), "null");
        }
        j.end();
        j.begin("jnd");
        for (int q = 0; q < kJndParams; ++q) j.num(jndKey(q), jndOf(q, p.single.v[q]));
        j.end();
        j.num("repJnd", p.repJnd);
        j.text("repJndParam", jndKey(p.repJndParam));
        j.beginArray("noiseBands");
        for (double v : p.noiseBandDb) j.num(nullptr, v);
        j.endArray();
        // inviluppo (blocchi di 10 ms, dB rispetto al picco della coppia) per i grafici dell'app
        auto env = [&](const char* key, const std::vector<std::vector<float>>& set) {
            j.beginArray(key);
            const size_t idx = size_t(&p - &r.pairs[0]);
            if (idx < set.size()) {
                const auto& h = set[idx];
                const size_t blk = std::max<size_t>(1, size_t(0.01 * r.params.fs));
                double mx = 0;
                std::vector<double> e;
                for (size_t i = 0; i < h.size() && e.size() < 1500; i += blk) {
                    double s = 0;
                    for (size_t k = i; k < std::min(h.size(), i + blk); ++k) s += double(h[k]) * h[k];
                    e.push_back(s / double(blk));
                    mx = std::max(mx, s / double(blk));
                }
                for (double v : e) j.num(nullptr, std::round(10.0 * toDb(v / std::max(mx, kTiny))) / 10.0);
            }
            j.endArray();
        };
        env("envRaw", r.irRaw);
        env("envClean", r.irClean);
        params("broadband", p.broadband);
        j.beginArray("bandParams");
        for (const auto& q : p.bands) params(nullptr, q);
        j.endArray();
        j.end();
    }
    j.endArray();
    j.beginArray("checks");
    for (const auto& c : r.checks) {
        j.begin();
        j.text("code", c.code); j.num("sev", c.severity);
        j.num("source", c.source); j.num("mic", c.mic); j.num("rep", c.rep); j.num("value", c.value);
        if (c.param >= 0) j.text("param", jndKey(c.param));
        j.end();
    }
    j.endArray();
    j.end();
    return j.str();
}

}  // namespace navata
