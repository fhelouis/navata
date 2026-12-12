// FCP NAVATA - INPUT EQ, ECHO e SPECTRAL (vedi Effects.h)
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Effects.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

#include "navata/Convolver.h"

namespace navata {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double k2Pi = 2 * kPi;
inline double clampd(double v, double a, double b) { return std::min(b, std::max(a, v)); }
inline double dbLin(double db) { return db <= -59.9 ? 0.0 : std::pow(10.0, db / 20.0); }
inline unsigned xr(unsigned& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
inline double urand(unsigned& s) { return (xr(s) >> 8) * (1.0 / 16777216.0); }   // 0..1
inline double wrapPi(double a) { return a - k2Pi * std::nearbyint(a * (1.0 / k2Pi)); }
// seno e coseno da tabella (4096 punti con interpolazione: errore sotto 1e-6), per le fasi dello spectral
struct SinTab {
    float s[4097], c[4097];
    SinTab() { for (int i = 0; i <= 4096; ++i) { s[i] = float(std::sin(k2Pi * i / 4096)); c[i] = float(std::cos(k2Pi * i / 4096)); } }
};
const SinTab& sinTab() { static const SinTab t; return t; }
inline void sincos(double ph, float& sn, float& cs) {
    const SinTab& t = sinTab();
    double x = ph * (4096.0 / k2Pi);
    x -= 4096.0 * std::floor(x / 4096.0);
    int i = int(x);
    if (i >= 4096) i = 0;
    const float f = float(x - i);
    sn = t.s[i] + f * (t.s[i + 1] - t.s[i]);
    cs = t.c[i] + f * (t.c[i + 1] - t.c[i]);
}
}  // namespace

// ---------------------------------------------------------------- note dell'eco a tempo
static const char* kNoteName[kNumEchoNotes] = {"1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D",
                                               "1/4", "1/2T", "1/4D", "1/2", "1/2D", "1/1", "2/1"};
static const double kNoteBeats[kNumEchoNotes] = {0.125, 1.0 / 6, 0.25, 1.0 / 3, 0.375, 0.5, 2.0 / 3, 0.75,
                                                 1.0, 4.0 / 3, 1.5, 2.0, 3.0, 4.0, 8.0};
const char* echoNoteName(int i) { return kNoteName[std::max(0, std::min(kNumEchoNotes - 1, i))]; }
double echoNoteBeats(int i) { return kNoteBeats[std::max(0, std::min(kNumEchoNotes - 1, i))]; }

double fxTailSeconds(const RevParams& p, double bpm) {
    double t = 0;
    if (p[rEchoOn] > 0.5) {
        double s = p[rEchoSync] > 0.5 && bpm > 20 ? echoNoteBeats(int(p[rEchoNote])) * 60.0 / bpm : p[rEchoTime] / 1000.0;
        s = clampd(s, 0.005, 2.45);
        const double fb = clampd(p[rEchoFeedback], 0, 110) / 100.0;
        const double lv = dbLin(p[rEchoLevel]);
        // ripetizioni finche' scendono di 70 dB (con il feedback pieno: 30 s)
        t += fb >= 0.999 ? 30.0 : s * (1.0 + (fb > 0.001 && lv > 0 ? std::log(0.0003) / std::log(fb) : 0.0));
    }
    if (p[rSpecOn] > 0.5) {
        if (p[rSpecFreeze] > 0.5) t += 30.0;
        const double fb = clampd(p[rSpecFeedback], 0, 95) / 100.0;
        const double d = clampd(p[rSpecTime], 0, 1500) / 1000.0 * 2.0 + 0.1;
        t += d * (1.0 + (fb > 0.001 ? std::log(0.0003) / std::log(fb) : 0.0));
        const double b = clampd(p[rSpecBlur], 0, 100) / 100.0;
        t += (0.04 + 7.0 * b * b) * 8.0;
    }
    return std::min(60.0, t);
}

// ================================================================ INPUT EQ
namespace {
struct Coef { double b0, b1, b2, a1, a2; };
Coef eqCoef(int band, double f, double g, double q, double fs) {
    f = clampd(f, 10, 0.45 * fs);
    const double A = std::pow(10.0, g / 40.0), w = k2Pi * f / fs, cs = std::cos(w), sn = std::sin(w);
    double b0, b1, b2, a0, a1, a2;
    if (band == 1) {  // campana
        const double al = sn / (2 * std::max(0.1, q));
        b0 = 1 + al * A; b1 = -2 * cs; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cs; a2 = 1 - al / A;
    } else {          // scaffali (pendenza 1)
        const double al = sn / 2 * std::sqrt(2.0), sa = 2 * std::sqrt(A) * al;
        if (band == 0) {
            b0 = A * ((A + 1) - (A - 1) * cs + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cs); b2 = A * ((A + 1) - (A - 1) * cs - sa);
            a0 = (A + 1) + (A - 1) * cs + sa; a1 = -2 * ((A - 1) + (A + 1) * cs); a2 = (A + 1) + (A - 1) * cs - sa;
        } else {
            b0 = A * ((A + 1) + (A - 1) * cs + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cs); b2 = A * ((A + 1) + (A - 1) * cs - sa);
            a0 = (A + 1) - (A - 1) * cs + sa; a1 = 2 * ((A - 1) - (A + 1) * cs); a2 = (A + 1) - (A - 1) * cs - sa;
        }
    }
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}
void bandArgs(const double* v, int band, double& f, double& g, double& q) {
    if (band == 0) { f = v[0]; g = v[1]; q = 0.707; }
    else if (band == 1) { f = v[2]; g = v[3]; q = v[4]; }
    else { f = v[5]; g = v[6]; q = 0.707; }
}
}  // namespace

void InputEq::prepare(double fs, int channels) {
    fs_ = fs;
    st_.assign(size_t(std::max(0, channels)) * 3, Bq());
    for (int b = 0; b < 3; ++b) design(b);
}
void InputEq::set(const RevParams& p) {
    for (int i = 0; i < 7; ++i) tgt_[i] = p[rEqLowFreq + i];
    if (cur_[0] == 0) { for (int i = 0; i < 7; ++i) cur_[i] = mid_[i] = tgt_[i]; for (int b = 0; b < 3; ++b) design(b); }
    on_ = std::fabs(tgt_[1]) > 0.05 || std::fabs(tgt_[3]) > 0.05 || std::fabs(tgt_[6]) > 0.05 ||
          std::fabs(cur_[1]) > 0.05 || std::fabs(cur_[3]) > 0.05 || std::fabs(cur_[6]) > 0.05;
}
void InputEq::design(int band) {
    double f, gDb, q;
    bandArgs(cur_, band, f, gDb, q);
    f = clampd(f, 10, 0.45 * fs_);
    const double A = std::pow(10.0, gDb / 40.0), t = std::tan(kPi * f / fs_);
    double g, k;
    Bq& d = coef_[band];
    if (band == 1) { g = t; k = 1.0 / (std::max(0.1, q) * A); d.m0 = 1; d.m1 = k * (A * A - 1); d.m2 = 0; }
    else if (band == 0) { g = t / std::sqrt(A); k = 1.0 / q; d.m0 = 1; d.m1 = k * (A - 1); d.m2 = A * A - 1; }
    else { g = t * std::sqrt(A); k = 1.0 / q; d.m0 = A * A; d.m1 = k * (1 - A) * A; d.m2 = 1 - A * A; }
    d.a1 = 1.0 / (1.0 + g * (g + k)); d.a2 = g * d.a1; d.a3 = g * d.a2;
}
void InputEq::process(float* const* x, int channels, int n) {
    if (!on_) return;
    const int nc = std::min(channels, int(st_.size() / 3));
    for (int off = 0; off < n; off += 8) {   // passi da 8 campioni: lo sweep dei coefficienti resta liscio
        const int len = std::min(8, n - off);
        // movimento dolce verso i valori nuovi (frequenze in scala logaritmica)
        bool ch[3] = {false, false, false};
        // due poli in cascata (~11 ms in tutto): la curva parte senza spigolo, niente click nemmeno su un seno
        for (int i = 0; i < 7; ++i) {
            if (cur_[i] == tgt_[i] && mid_[i] == tgt_[i]) continue;
            const bool isF = i == 0 || i == 2 || i == 5 || i == 4;
            double nm, nv;
            if (isF) {
                nm = std::exp(std::log(tgt_[i]) + 0.97 * (std::log(mid_[i]) - std::log(tgt_[i])));
                nv = std::exp(std::log(nm) + 0.97 * (std::log(cur_[i]) - std::log(nm)));
            } else { nm = tgt_[i] + 0.97 * (mid_[i] - tgt_[i]); nv = nm + 0.97 * (cur_[i] - nm); }
            const double tol = isF ? 1e-4 * tgt_[i] : 1e-3;
            if (std::fabs(nv - tgt_[i]) < tol && std::fabs(nm - tgt_[i]) < tol) nv = nm = tgt_[i];
            cur_[i] = nv; mid_[i] = nm;
            ch[i <= 1 ? 0 : i <= 4 ? 1 : 2] = true;
        }
        Bq from[3] = {coef_[0], coef_[1], coef_[2]};
        for (int b = 0; b < 3; ++b) if (ch[b]) design(b);
        for (int c = 0; c < nc; ++c) {
            float* s = x[c] + off;
            for (int b = 0; b < 3; ++b) {
                const Bq& k = coef_[b];
                Bq& z = st_[size_t(c) * 3 + size_t(b)];
                // banda spenta: lo stato si azzera, cosi' quando si riaccende non porta dentro un pezzo di prima
                if ((b == 0 && std::fabs(cur_[1]) < 0.01) || (b == 1 && std::fabs(cur_[3]) < 0.01) || (b == 2 && std::fabs(cur_[6]) < 0.01)) { z.z1 = z.z2 = 0; continue; }
                if (!ch[b]) {
                    for (int i = 0; i < len; ++i) {
                        const double v0 = s[i], v3 = v0 - z.z2;
                        const double v1 = k.a1 * z.z1 + k.a2 * v3, v2 = z.z2 + k.a2 * z.z1 + k.a3 * v3;
                        z.z1 = 2 * v1 - z.z1; z.z2 = 2 * v2 - z.z2;
                        s[i] = float(k.m0 * v0 + k.m1 * v1 + k.m2 * v2);
                    }
                } else {   // in movimento: coefficienti interpolati campione per campione (niente scaletta ogni 8)
                    const Bq& f0 = from[b];
                    for (int i = 0; i < len; ++i) {
                        const double u = double(i + 1) / len, w = 1 - u;
                        const double a1 = w * f0.a1 + u * k.a1, a2 = w * f0.a2 + u * k.a2, a3 = w * f0.a3 + u * k.a3;
                        const double m0 = w * f0.m0 + u * k.m0, m1 = w * f0.m1 + u * k.m1, m2 = w * f0.m2 + u * k.m2;
                        const double v0 = s[i], v3 = v0 - z.z2;
                        const double v1 = a1 * z.z1 + a2 * v3, v2 = z.z2 + a2 * z.z1 + a3 * v3;
                        z.z1 = 2 * v1 - z.z1; z.z2 = 2 * v2 - z.z2;
                        s[i] = float(m0 * v0 + m1 * v1 + m2 * v2);
                    }
                }
            }
        }
    }
    on_ = std::fabs(tgt_[1]) > 0.05 || std::fabs(tgt_[3]) > 0.05 || std::fabs(tgt_[6]) > 0.05 ||
          std::fabs(cur_[1]) > 0.01 || std::fabs(cur_[3]) > 0.01 || std::fabs(cur_[6]) > 0.01;
}
void InputEq::clear() { for (auto& z : st_) { z.z1 = z.z2 = 0; } }
double InputEq::responseDb(const RevParams& p, double fs, double f) {
    double v[7];
    for (int i = 0; i < 7; ++i) v[i] = p[rEqLowFreq + i];
    const double w = k2Pi * f / fs;
    const std::complex<double> z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2 * w);
    double db = 0;
    for (int b = 0; b < 3; ++b) {
        double bf, g, q;
        bandArgs(v, b, bf, g, q);
        if (std::fabs(g) < 0.01) continue;
        const Coef c = eqCoef(b, bf, g, q, fs);
        const std::complex<double> h = (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
        db += 20 * std::log10(std::max(1e-9, std::abs(h)));
    }
    return db;
}

// ================================================================ ECHO
void Echo::prepare(double fs, int channels, int maxBlock) {
    fs_ = fs;
    const size_t need = size_t(2.6 * fs) + 64;
    size_t n = 1024;
    while (n < need) n <<= 1;
    ch_.assign(size_t(std::max(0, channels)), Ch());
    for (size_t c = 0; c < ch_.size(); ++c) {
        ch_[c].buf.assign(n, 0.f);
        ch_[c].mask = unsigned(n - 1);
        ch_[c].ph = 0.37 * double(c);
    }
    tap_.assign(ch_.size(), std::vector<float>(size_t(std::max(16, maxBlock)), 0.f));
    envA_ = std::exp(-1.0 / (0.008 * fs));
    envR_ = std::exp(-1.0 / (0.3 * fs));
    curD_ = timeS_ * fs_;
    lastMode_ = -1;
    gate_ = on_ ? 1.0 : 0.0; liveRoute_ = route_; xf_ = 0;
    fbC_ = fb_; hpC_ = hpA_; lpC_ = lpA_; modC_ = mod_; driveC_ = drive_;
}
void Echo::set(const RevParams& p, double bpm) {
    on_ = p[rEchoOn] > 0.5;
    route_ = std::max(0, std::min(2, int(p[rEchoRoute])));
    mode_ = std::max(0, std::min(2, int(p[rEchoMode])));
    if (p[rEchoSync] > 0.5 && bpm > 20 && bpm < 999) timeS_ = echoNoteBeats(int(p[rEchoNote])) * 60.0 / bpm;
    else timeS_ = p[rEchoTime] / 1000.0;
    timeS_ = clampd(timeS_, 0.005, 2.45);
    fb_ = clampd(p[rEchoFeedback], 0, 110) / 100.0;
    // 20 Hz e 20 kHz: filtro spento (OFF)
    hpA_ = p[rEchoLowCut] <= 20.5 ? 1.0 : std::exp(-k2Pi * clampd(p[rEchoLowCut], 10, 4000) / fs_);
    lpA_ = p[rEchoHighCut] >= 19900 ? 0.0 : std::exp(-k2Pi * clampd(p[rEchoHighCut], 200, 0.45 * fs_) / fs_);
    mod_ = clampd(p[rEchoMod], 0, 100) / 100.0;
    drive_ = clampd(p[rEchoDrive], 0, 100) / 100.0;
    duckDb_ = clampd(p[rEchoDuck], 0, 24);
    level_ = dbLin(p[rEchoLevel]);
}
void Echo::clear() {
    for (auto& c : ch_) { c.fresh = 0; c.hp1 = c.lp1 = c.lp2 = 0; }   // il buffer (secondi di audio) non si azzera: vale vuoto
    env_ = 0; duckG_ = 1;
    curD_ = timeS_ * fs_;
    xf_ = 0;
    fbC_ = fb_; hpC_ = hpA_; lpC_ = lpA_; modC_ = mod_; driveC_ = drive_;
}
void Echo::process(const float* const* in, float* const* out, int channels, int n, const std::vector<std::pair<int, int>>& pairs) {
    const int nc = std::min(channels, int(ch_.size()));
    for (int c = nc; c < channels; ++c) std::memset(out[c], 0, size_t(n) * sizeof(float));
    if (nc == 0) return;
    // acceso, spento o cambio di percorso: l'eco sfuma in 30 ms (il percorso cambia solo a eco muta);
    // riacceso da muto riparte vuoto, senza le ripetizioni di prima
    const bool want = on_ && route_ == liveRoute_;
    if (gate_ <= 0.0 && !want) {
        if (route_ != liveRoute_) liveRoute_ = route_;
        for (int c = 0; c < nc; ++c) std::memset(out[c], 0, size_t(n) * sizeof(float));
        return;
    }
    if (gate_ <= 0.0 && want) clear();
    const double gStep = 1.0 / (0.03 * fs_);
    // ruoli: Ping-Pong (l'ingresso entra nella prima voce, poi rimbalza), Wide (la seconda voce piu' lunga)
    if (lastMode_ != mode_) {
        for (auto& c : ch_) { c.partner = -1; c.role = 0; c.timeMul = 1.0; }
        if (mode_ != echoNormal)
            for (auto& pr : pairs) {
                if (pr.first >= nc || pr.second >= nc) continue;
                ch_[size_t(pr.first)].partner = pr.second; ch_[size_t(pr.second)].partner = pr.first;
                if (mode_ == echoPingPong) { ch_[size_t(pr.first)].role = 1; ch_[size_t(pr.second)].role = 2; }
                else ch_[size_t(pr.second)].timeMul = 1.27;
            }
        lastMode_ = mode_;
    }
    const double glide = 1.0 - std::exp(-1.0 / (0.08 * fs_));
    const double tgtD = timeS_ * fs_;
    const double wW = k2Pi * 0.55 / fs_, wF = k2Pi * 5.3 / fs_;
    const double maxD = double(ch_[0].mask) - 8.0;
    const double lvK = 1.0 - std::exp(-1.0 / (0.02 * fs_));
    // salto di tempo grande (oltre 40 ms, o Sync): dissolvenza di 50 ms tra la presa di prima e quella nuova; i
    // passi piccoli (la manopola girata a mano) scivolano come un nastro
    if (xf_ == 0 && std::fabs(tgtD - curD_) > 0.04 * fs_) {
        oldD_ = curD_; curD_ = tgtD;
        xfLen_ = std::max(1, int(0.05 * fs_)); xf_ = xfLen_;
    }
    auto readAt = [&](const Ch& h, double d) {
        d = clampd(d, 2.0, maxD);
        const double rp = double(h.w) - d;
        const double fl = std::floor(rp), fr = rp - fl;
        const unsigned i0 = unsigned(long(fl)) & h.mask, i1 = (i0 + 1) & h.mask;
        if (std::ceil(d) > double(h.fresh)) return 0.0;   // scritto prima dell'azzeramento: vuoto
        return h.buf[i0] * (1 - fr) + h.buf[i1] * fr;
    };
    for (int i = 0; i < n; ++i) {
        if (xf_ == 0) curD_ += (tgtD - curD_) * glide;
        curLevel_ += (level_ - curLevel_) * lvK;
        // feedback, filtri, modulazione e drive scivolano (~20 ms)
        fbC_ += (fb_ - fbC_) * lvK; hpC_ += (hpA_ - hpC_) * lvK; lpC_ += (lpA_ - lpC_) * lvK;
        modC_ += (mod_ - modC_) * lvK; driveC_ += (drive_ - driveC_) * lvK;
        gate_ = want ? std::min(1.0, gate_ + gStep) : std::max(0.0, gate_ - gStep);
        const double gg = gate_ * gate_ * (3 - 2 * gate_);
        const double depth = modC_ * 0.0035 * fs_;
        const double dg = 1.0 + driveC_ * 5.0;
        const double xa = xf_ > 0 ? 0.5 - 0.5 * std::cos(kPi * double(xfLen_ - xf_) / xfLen_) : 1.0;
        // duck: l'eco si abbassa mentre arriva segnale
        double x = 0;
        for (int c = 0; c < nc; ++c) x = std::max(x, double(std::fabs(in[c][i])));
        env_ = x > env_ ? x + envA_ * (env_ - x) : x + envR_ * (env_ - x);
        double dt = 1.0;
        if (duckDb_ > 0.01) {
            const double e = env_ > 1e-9 ? 20 * std::log10(env_) : -180;
            dt = std::pow(10.0, -duckDb_ * clampd((e + 40.0) / 30.0, 0, 1) / 20.0);
        }
        duckG_ += (dt - duckG_) * (dt < duckG_ ? 0.002 : 0.0004);
        // lettura delle ripetizioni
        for (int c = 0; c < nc; ++c) {
            Ch& h = ch_[size_t(c)];
            h.ph += 1.0;
            const double m = depth > 1e-6 ? depth * (0.75 * std::sin(wW * h.ph + h.timeMul) + 0.25 * std::sin(wF * h.ph * 1.03 + 2 * h.timeMul)) : 0.0;
            double v = readAt(h, curD_ * h.timeMul + m);
            if (xf_ > 0) v = xa * v + (1 - xa) * readAt(h, oldD_ * h.timeMul + m);
            tap_[size_t(c)][size_t(i)] = float(v);
        }
        if (xf_ > 0) --xf_;
        // scrittura: ingresso + feedback, con filtri, drive e limite morbido nel giro
        for (int c = 0; c < nc; ++c) {
            Ch& h = ch_[size_t(c)];
            const double y = tap_[size_t(c)][size_t(i)];
            double v;
            if (h.role == 1) v = 0.5 * (in[c][i] + in[h.partner][i]) + fbC_ * tap_[size_t(h.partner)][size_t(i)];
            else if (h.role == 2) v = fbC_ * tap_[size_t(h.partner)][size_t(i)];
            else v = in[c][i] + fbC_ * y;
            h.hp1 += (1 - hpC_) * (v - h.hp1);
            v -= h.hp1;
            h.lp1 += (1 - lpC_) * (v - h.lp1);
            h.lp2 += (1 - lpC_) * (h.lp1 - h.lp2);
            v = h.lp2;
            v = std::tanh(v * dg) / dg;
            if (std::fabs(v) < 1e-20) v = 0;
            h.buf[h.w & h.mask] = float(v);
            ++h.w;
            if (h.fresh <= h.mask) ++h.fresh;
            out[c][i] = float(y * curLevel_ * duckG_ * gg);
        }
    }
    for (auto& h : ch_) if (h.ph > 1e9) h.ph = std::fmod(h.ph, 1e6);
}

// ================================================================ SPECTRAL
struct Spectral::Impl {
    double fs = 48000;
    int N = 2048, hop = 512, bins = 1025, F = 0;
    std::unique_ptr<RealFft> fft;
    std::vector<float> win, frame, tre, tim;
    std::vector<double> baseF;          // tilt per banda
    std::vector<int> dk;                // lavoro: ritardo per banda (frame)
    std::vector<float> yRe, yIm, oRe, oIm, mAcc, fAcc;
    struct Ch {
        std::vector<float> in, acc;     // anello d'ingresso, somma in sovrapposizione
        int ip = 0, op = 0, cnt = 0;
        std::vector<float> hRe, hIm;    // storia: F frame x bins
        int t = 0;
        std::vector<float> blur, frozen, phF, prevPh, shPh, spray;
        unsigned rng = 1;
        bool cap = false;               // freeze: spettro gia' catturato
        int fresh = 0;                  // frame scritti nella storia dall'ultimo azzeramento
    };
    std::vector<Ch> ch;
    // parametri
    bool freeze = false, captured = false;
    int inRamp = 1 << 20;               // campioni dalla riaccensione (l'ingresso entra in dissolvenza)
    double fAmt = 0, timeFr = 0, tilt = 0, lastTilt = -9, spray = 0, fb = 0, blur = 0, ratio = 1, level = 0.5, curLevel = 0;
};

Spectral::Spectral() : d_(std::make_unique<Impl>()) {}
Spectral::~Spectral() = default;

int Spectral::latency() const { return d_->N; }

void Spectral::prepare(double fs, int channels) {
    Impl& d = *d_;
    d.fs = fs;
    d.N = 2048;
    while (d.N < 8192 && fs / d.N > 48000.0 / 2048 * 1.4) d.N <<= 1;   // stessa risoluzione in Hz a 96 e 192 kHz
    d.hop = d.N / 4;
    d.bins = d.N / 2 + 1;
    const double hopS = double(d.hop) / fs;
    d.F = int(std::ceil(1.55 / hopS)) + 3;
    d.fft = std::make_unique<RealFft>(d.N);
    d.win.resize(size_t(d.N));
    for (int i = 0; i < d.N; ++i) d.win[size_t(i)] = float(0.5 - 0.5 * std::cos(k2Pi * i / d.N));
    d.frame.assign(size_t(d.N), 0.f);
    for (auto* v : {&d.tre, &d.tim, &d.yRe, &d.yIm, &d.oRe, &d.oIm, &d.mAcc, &d.fAcc}) v->assign(size_t(d.bins), 0.f);
    d.baseF.assign(size_t(d.bins), 1.0);
    d.dk.assign(size_t(d.bins), 1);
    d.lastTilt = -9;
    d.ch.assign(size_t(std::max(0, channels)), Impl::Ch());
    for (size_t c = 0; c < d.ch.size(); ++c) {
        Impl::Ch& h = d.ch[c];
        h.in.assign(size_t(d.N), 0.f);
        h.acc.assign(size_t(d.N), 0.f);
        h.hRe.assign(size_t(d.F) * size_t(d.bins), 0.f);
        h.hIm.assign(size_t(d.F) * size_t(d.bins), 0.f);
        for (auto* v : {&h.blur, &h.frozen, &h.phF, &h.prevPh, &h.shPh, &h.spray}) v->assign(size_t(d.bins), 0.f);
        h.rng = 0x9E3779B9u * unsigned(c + 1) + 7;
        for (int k = 0; k < d.bins; ++k) h.spray[size_t(k)] = float(2 * urand(h.rng) - 1);
        h.cnt = int(c * size_t(d.hop) / d.ch.size());   // canali sfalsati: le FFT non cadono tutte nello stesso blocco
    }
}

void Spectral::set(const RevParams& p) {
    Impl& d = *d_;
    on_ = p[rSpecOn] > 0.5;
    wasOn_ = on_;
    pos_ = p[rSpecPos] > 0.5 ? specAfter : specBefore;
    const bool fz = p[rSpecFreeze] > 0.5;
    if (fz && !d.freeze) { d.captured = false; for (auto& h : d.ch) h.cap = false; }
    d.freeze = fz;
    const double hopS = double(d.hop) / d.fs;
    d.timeFr = clampd(p[rSpecTime], 0, 1500) / 1000.0 / hopS;
    d.tilt = clampd(p[rSpecTilt], -100, 100) / 100.0;
    d.spray = clampd(p[rSpecSpray], 0, 100) / 100.0;
    d.fb = clampd(p[rSpecFeedback], 0, 95) / 100.0;
    d.blur = clampd(p[rSpecBlur], 0, 100) / 100.0;
    d.ratio = std::pow(2.0, clampd(p[rSpecShift], -24, 24) / 12.0);
    d.level = dbLin(p[rSpecLevel]);
    if (d.tilt != d.lastTilt && int(d.baseF.size()) == d.bins) {
        d.lastTilt = d.tilt;
        const double l0 = std::log2(40.0), l1 = std::log2(16000.0);
        for (int k = 0; k < d.bins; ++k) {
            const double f = std::max(1.0, k * d.fs / d.N);
            const double pos = clampd((std::log2(f) - l0) / (l1 - l0), 0, 1);
            d.baseF[size_t(k)] = std::pow(4.0, d.tilt * (pos - 0.5));
        }
    }
}

void Spectral::clear() {
    Impl& d = *d_;
    for (size_t ci = 0; ci < d.ch.size(); ++ci) {
        Impl::Ch& h = d.ch[ci];
        std::fill(h.in.begin(), h.in.end(), 0.f);
        std::fill(h.acc.begin(), h.acc.end(), 0.f);
        h.fresh = 0;   // la storia (decine di MB a 192 kHz) non si azzera: le righe vecchie si leggono come vuote
        for (auto* v : {&h.blur, &h.frozen, &h.phF, &h.prevPh, &h.shPh}) std::fill(v->begin(), v->end(), 0.f);
        h.ip = h.op = h.t = 0;
        h.cnt = int(ci * size_t(d.hop) / d.ch.size());   // sfalsati come in prepare (la latenza resta N per tutti)
        h.cap = false;
    }
    d.captured = false;
    d.fAmt = 0;
}

void Spectral::process(const float* const* in, float* const* out, int channels, int n) {
    Impl& d = *d_;
    if (!d.fft) { for (int c = 0; c < channels; ++c) std::memset(out[c], 0, size_t(n) * sizeof(float)); return; }
    const int nc = std::min(channels, int(d.ch.size()));
    for (int c = nc; c < channels; ++c) std::memset(out[c], 0, size_t(n) * sizeof(float));
    // acceso, spento o cambio di posizione: sfuma in 30 ms (la posizione cambia solo a muto); riacceso riparte vuoto
    const bool want = on_ && pos_ == livePos_;
    if (gate_ <= 0.0 && !want) {
        livePos_ = pos_;
        for (int c = 0; c < nc; ++c) std::memset(out[c], 0, size_t(n) * sizeof(float));
        return;
    }
    if (gate_ <= 0.0 && want) { clear(); d.inRamp = 0; }   // riparte vuoto: l'ingresso entra in dissolvenza su una finestra
    const double gStep = 1.0 / (0.03 * d.fs), g0 = gate_;
    const int ir0 = d.inRamp;
    const int N = d.N, B = d.bins, hop = d.hop;
    const double hopS = double(hop) / d.fs;
    const double lvK = 1.0 - std::exp(-1.0 / (0.02 * d.fs));
    const double startLevel = d.curLevel;
    for (int c = 0; c < nc; ++c) {
        Impl::Ch& h = d.ch[size_t(c)];
        double lv = startLevel, gt = g0;
        for (int i = 0; i < n; ++i) {
            float xin = in[c][i];
            if (ir0 + i < N) xin *= float(0.5 - 0.5 * std::cos(kPi * double(ir0 + i) / N));   // niente gradino nelle finestre
            h.in[size_t(h.ip)] = xin;
            h.ip = (h.ip + 1) & (N - 1);
            lv += (d.level - lv) * lvK;
            gt = want ? std::min(1.0, gt + gStep) : std::max(0.0, gt - gStep);
            out[c][i] = float(h.acc[size_t(h.op)] * lv * (gt * gt * (3 - 2 * gt)));
            h.acc[size_t(h.op)] = 0.f;
            h.op = (h.op + 1) & (N - 1);
            if (++h.cnt < hop) continue;
            h.cnt = 0;
            // ---- analisi
            for (int k = 0; k < N; ++k) d.frame[size_t(k)] = h.in[size_t((h.ip + k) & (N - 1))] * d.win[size_t(k)];
            d.fft->forward(d.frame.data(), d.tre.data(), d.tim.data());
            // freeze: un solo movimento per tutti i canali (nel primo)
            if (c == 0) {
                const double step = hopS / 0.12;
                d.fAmt = d.freeze ? std::min(1.0, d.fAmt + step) : std::max(0.0, d.fAmt - step);
            }
            const bool capture = d.freeze && !h.cap;   // ogni canale cattura al suo primo frame (i frame sono sfalsati)
            const double bl = d.blur;
            const double bA = bl > 0 ? std::exp(-hopS / (0.04 + 7.0 * bl * bl)) : 0.0;
            // la coda del blur ha circa l'energia di quello che entra (come un riverbero normalizzato)
            const double bG = bl > 0 ? std::min(1.0, std::sqrt(4.0 * (1.0 - bA * bA))) : 0.0;
            for (int k = 0; k < B; ++k) {
                double re = d.tre[size_t(k)], im = d.tim[size_t(k)];
                const double mag = std::sqrt(re * re + im * im);
                // blur: lo spettro si allunga, la parte in piu' ha fase casuale (una coda diffusa)
                if (bl > 0) {
                    float& b = h.blur[size_t(k)];
                    b = float(std::max(mag, double(b) * bA));
                    const double extra = double(b) - mag;
                    if (extra > 1e-9) {
                        float sn, cs;
                        sincos(k2Pi * urand(h.rng), sn, cs);
                        re += bG * extra * cs; im += bG * extra * sn;
                    }
                }
                // freeze: lo spettro catturato suona per sempre (fasi che avanzano con un po' di vita)
                if (capture) h.frozen[size_t(k)] = float(bl > 0 ? std::max(mag, double(h.blur[size_t(k)])) : mag);
                if (d.fAmt > 0) {
                    float& ph = h.phF[size_t(k)];
                    ph = float(wrapPi(ph + k2Pi * k * hop / N + 0.6 * (urand(h.rng) - 0.5)));
                    const double fm = h.frozen[size_t(k)];
                    float sn, cs;
                    sincos(ph, sn, cs);
                    re = (1 - d.fAmt) * re + d.fAmt * fm * cs;
                    im = (1 - d.fAmt) * im + d.fAmt * fm * sn;
                }
                d.tre[size_t(k)] = float(re); d.tim[size_t(k)] = float(im);
            }
            if (capture) h.cap = true;
            // ---- ritardo per banda (tilt, spray) con feedback
            const bool delay = d.timeFr >= 0.5 || d.fb > 0.001;
            const size_t row = size_t(h.t) * size_t(B);
            if (delay) {
                for (int k = 0; k < B; ++k) {
                    double f = d.timeFr * d.baseF[size_t(k)] * std::max(0.0, 1.0 + d.spray * h.spray[size_t(k)]);
                    int dd = int(std::lround(f));
                    dd = std::max(1, std::min(d.F - 1, dd));
                    if (dd > h.fresh) { d.yRe[size_t(k)] = 0; d.yIm[size_t(k)] = 0; continue; }   // prima della riaccensione: vuoto
                    const size_t r = size_t((h.t - dd + d.F) % d.F) * size_t(B) + size_t(k);
                    d.yRe[size_t(k)] = h.hRe[r]; d.yIm[size_t(k)] = h.hIm[r];
                }
            } else {
                std::memcpy(d.yRe.data(), d.tre.data(), size_t(B) * sizeof(float));
                std::memcpy(d.yIm.data(), d.tim.data(), size_t(B) * sizeof(float));
            }
            // ---- shift in semitoni (vocoder di fase): con il feedback le ripetizioni salgono o scendono
            if (std::fabs(d.ratio - 1.0) > 1e-3) {
                std::fill(d.mAcc.begin(), d.mAcc.end(), 0.f);
                for (int j = 0; j < B; ++j) d.fAcc[size_t(j)] = float(j);
                for (int k = 1; k < B; ++k) {
                    const double re = d.yRe[size_t(k)], im = d.yIm[size_t(k)];
                    const double mag = std::sqrt(re * re + im * im), ph = std::atan2(im, re);
                    const double dph = wrapPi(ph - h.prevPh[size_t(k)] - k2Pi * k * hop / N);
                    h.prevPh[size_t(k)] = float(ph);
                    const double tf = k + dph * N / (k2Pi * hop);
                    const int j = int(std::lround(k * d.ratio));
                    if (j <= 0 || j >= B) continue;
                    if (mag > d.mAcc[size_t(j)]) d.fAcc[size_t(j)] = float(tf * d.ratio);
                    d.mAcc[size_t(j)] += float(mag);
                }
                for (int j = 0; j < B; ++j) {
                    float& sp = h.shPh[size_t(j)];
                    sp = float(wrapPi(sp + k2Pi * hop / N * d.fAcc[size_t(j)]));
                    float sn, cs;
                    sincos(sp, sn, cs);
                    d.oRe[size_t(j)] = d.mAcc[size_t(j)] * cs;
                    d.oIm[size_t(j)] = d.mAcc[size_t(j)] * sn;
                }
            } else {
                std::memcpy(d.oRe.data(), d.yRe.data(), size_t(B) * sizeof(float));
                std::memcpy(d.oIm.data(), d.yIm.data(), size_t(B) * sizeof(float));
            }
            // ---- storia: ingresso + feedback
            for (int k = 0; k < B; ++k) {
                float wr = float(d.tre[size_t(k)] + d.fb * d.oRe[size_t(k)]);
                float wi = float(d.tim[size_t(k)] + d.fb * d.oIm[size_t(k)]);
                if (std::fabs(wr) < 1e-20f) wr = 0;
                if (std::fabs(wi) < 1e-20f) wi = 0;
                h.hRe[row + size_t(k)] = wr; h.hIm[row + size_t(k)] = wi;
            }
            h.t = (h.t + 1) % d.F;
            if (h.fresh < d.F) ++h.fresh;
            // ---- sintesi (Hann x Hann al 75 %: somma 1,5)
            d.oIm[0] = 0; d.oIm[size_t(B - 1)] = 0;
            d.fft->inverse(d.oRe.data(), d.oIm.data(), d.frame.data());
            for (int k = 0; k < N; ++k) {
                float& a = h.acc[size_t((h.op + k) & (N - 1))];
                a += d.frame[size_t(k)] * d.win[size_t(k)] * (1.f / 1.5f);
            }
        }
        if (c == nc - 1) { d.curLevel = lv; gate_ = gt; }
    }
    if (d.inRamp < N) d.inRamp = std::min(N, d.inRamp + n);
    if (nc == 0) { d.curLevel = d.level; gate_ = want ? 1.0 : 0.0; }
}

}  // namespace navata
