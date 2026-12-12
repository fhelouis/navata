// FCP NAVATA - prove di SUONO (lunghe, da lanciare a mano o di notte; non fanno parte di make test):
//   1. convoluzione esatta: l'uscita del plugin in modalita' IR e' la convoluzione dell'ingresso con l'impulso
//      (confronto con una convoluzione FFT in doppia precisione), a ogni blocco, con e senza thread
//   2. click: ogni comando mosso di colpo mentre suona (seno e rumore): nessun transitorio oltre il suono di prima e di dopo
//   3. stanze: le stanze della libreria NAVATA misurate come stanze vere (densita' degli echi, colorazione della coda,
//      EDT/T30, curvatura, rapporto dei bassi e degli alti) e confrontate con stanze vere misurate (cartella di riferimento)
//   4. livelli: stanze, tipi e macchine con un rumore rosa allo stesso livello: nessuna voce troppo forte o troppo piano
//   5. ascolti: voce, rullante, pianoforte e batteria in ogni stanza, in HYBRID e con alcune macchine (WAV per l'orecchio)
//   soak <ore>: parametri, formati, blocchi e segnali a caso finche' dura: niente NaN, niente esplosioni, code che finiscono,
//      niente blocchi lenti; ogni problema con il seme per rifarlo.
// Uso: build/sound_check all <cartella IR di riferimento> <cartella sorgenti> <cartella uscita>
//      build/sound_check soak <ore> <cartella uscita>
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Convolver.h"
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include "navata/Acoustics.h"
#include "navata/Fft.h"
#include "navata/Library.h"
#include "navata/Reverb.h"
#include "navata/Wav.h"

using namespace navata;
namespace fs = std::filesystem;

static FILE* R = stdout;  // rapporto
static int issues = 0;
static void line(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void line(const char* fmt, ...) {
    va_list a; va_start(a, fmt); vfprintf(R, fmt, a); va_end(a);
    fputc('\n', R); fflush(R);
    if (R != stdout) { va_start(a, fmt); vprintf(fmt, a); va_end(a); putchar('\n'); fflush(stdout); }
}
static void problem(const std::string& s) { ++issues; line("  !! %s", s.c_str()); }
static double db(double x) { return 10 * std::log10(std::max(1e-30, x)); }
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
// tempo CPU di questo thread: non conta le interruzioni del sistema operativo (quelle non dipendono dal motore)
static double cpuNow() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return double(t.tv_sec) + 1e-9 * double(t.tv_nsec); }

static std::vector<float> pink(size_t n, unsigned seed, double rmsDb = -20) {
    std::mt19937 g(seed); std::normal_distribution<double> d(0, 1);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    std::vector<float> x(n); double s = 0;
    for (auto& v : x) {
        const double w = d(g);
        b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856; b4 = 0.55000 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.0168980;
        const double y = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362; b6 = w * 0.115926;
        v = float(y); s += y * y;
    }
    const double k = std::pow(10, rmsDb / 20) / std::sqrt(s / double(n));
    for (auto& v : x) v = float(v * k);
    return x;
}

// motore come nel plugin: il convolutore si costruisce "a parte" e arriva qualche blocco dopo
struct Rig {
    Reverb rv; Layout lay; double fs; int block; const IrData* ir = nullptr;
    std::string key; std::unique_ptr<Convolver> pending; int pendingIn = -1;

    void start(const RevParams& p, double fs_, const Layout& l, int blk, const IrData* ir_, bool threaded) {
        fs = fs_; lay = l; block = blk; ir = ir_;
        rv.setParams(p); rv.prepare(fs, lay, blk);
        if (Reverb::needsConvolver(p)) { key = Reverb::buildKey(p, ir, fs, lay); if (auto c = Reverb::build(p, ir, fs, lay, threaded)) rv.offer(std::move(c)); }
        thr = threaded;
    }
    bool thr = false;
    void set(const RevParams& p, int delayBlocks = 12) {
        rv.setParams(p);
        const std::string k = Reverb::needsConvolver(p) ? Reverb::buildKey(p, ir, fs, lay) : std::string();
        if (k != key) {
            key = k;
            if (k.empty()) { pending.reset(); pendingIn = -1; rv.dropConvolver(); }
            else { pending = Reverb::build(p, ir, fs, lay, thr); pendingIn = delayBlocks; }
        }
    }
    // come il thread di lavoro del plugin (NavataCore::work): il convolutore pronto si offre solo quando il motore non
    // ne ha gia' uno in arrivo (convolverPending), cosi' offer non lo rifiuta e non lo distrugge sul thread audio
    void feed() {
        if (pendingIn > 0) --pendingIn;
        if (pendingIn == 0 && pending && !rv.convolverPending()) { rv.offer(std::move(pending)); pendingIn = -1; }
    }
    void run(float* const* ch, int n) { feed(); rv.process(ch, n); }
    void collect() { rv.collect(); }   // nel plugin gira sul thread di lavoro (NavataCore::work), non su quello audio
};
static RevParams neutralIr() {
    RevParams p; p[rEngine] = kIr; p[rMix] = 100; p[rPreDelay] = 0; p[rAttack] = 0; p[rEarly] = 0; p[rLate] = 0;
    p[rIrDecay] = 1; p[rIrLength] = 100; p[rIrSize] = 100; p[rIrReverse] = 0; p[rBass] = 1; p[rTreble] = 1;
    p[rLowCut] = 20; p[rHighCut] = 20000; p[rWidth] = 100; p[rDuck] = 0; p[rEra] = eClean; p[rOutput] = 0;
    return p;
}
static std::vector<std::vector<float>> render(Rig& g, std::vector<std::vector<float>> ch) {
    std::vector<float*> ptr(ch.size());
    const size_t n = ch[0].size();
    for (size_t off = 0; off < n; off += size_t(g.block)) {
        const int len = int(std::min<size_t>(size_t(g.block), n - off));
        for (size_t c = 0; c < ch.size(); ++c) ptr[c] = ch[c].data() + off;
        g.run(ptr.data(), len); g.collect();
    }
    return ch;
}

// ---------------------------------------------------------------- 1. convoluzione esatta
static void testExact(const std::vector<std::shared_ptr<IrData>>& irs) {
    line("\n1. CONVOLUZIONE ESATTA (uscita del plugin contro la convoluzione in doppia precisione, ingresso rumore rosa)");
    const Layout st = layoutFor(2);
    const int blocks[] = {1, 17, 64, 256, 1000, 4096};
    double worst = -300; std::string worstWhat;
    int k = 0;
    for (const auto& ir : irs) {
        RevParams p = neutralIr();
        const double fsr = ir->fs;   // alla frequenza dell'impulso: il confronto e' esatto
        auto sh = Reverb::shapedIr(p, ir.get(), fsr, st);  // [in][out]
        const size_t n = size_t(fsr * 1.5);
        auto x = pink(n, 11 + unsigned(k)), x2 = pink(n, 911 + unsigned(k));   // due ingressi diversi
        // ingresso di ogni riga: gli ingressi f con f % righe == riga, sommati (come fa il plugin)
        std::vector<std::vector<float>> xr(sh.size(), std::vector<float>(n, 0.f));
        for (int f = 0; f < 2 && !sh.empty(); ++f) { const auto& src = f ? x2 : x; auto& d = xr[size_t(f) % sh.size()]; for (size_t t = 0; t < n; ++t) d[t] += src[t]; }
        for (bool thr : {false, true}) {
            const int blk = blocks[size_t(k + (thr ? 3 : 0)) % 6];
            Rig g; g.start(p, fsr, st, blk, ir.get(), thr);
            auto y = render(g, {x, x2});
            for (int o = 0; o < 2; ++o) {
                std::vector<float> ref(n, 0.f);
                for (size_t i = 0; i < sh.size(); ++i) {
                    if (size_t(o) >= sh[i].size() || sh[i][size_t(o)].empty()) continue;
                    auto c = convolve(xr[i], sh[i][size_t(o)]);
                    for (size_t t = 0; t < n; ++t) ref[t] += c[t];
                }
                double e = 0, s = 0, xy = 0, yy = 0;
                for (size_t t = 0; t < n; ++t) { xy += double(ref[t]) * y[size_t(o)][t]; yy += double(ref[t]) * ref[t]; }
                const double gfit = yy > 0 ? xy / yy : 0;   // il plugin puo' avere un guadagno d'uscita: lo si toglie
                for (size_t t = 0; t < n; ++t) { const double d = y[size_t(o)][t] - gfit * ref[t]; e += d * d; s += double(y[size_t(o)][t]) * y[size_t(o)][t]; }
                const double r = db(e / std::max(1e-30, s));
                if (r > worst) { worst = r; worstWhat = ir->name + (thr ? " (thread" : " (") + ", blocco " + std::to_string(blk) + ")"; }
                if (r > -90) problem(ir->name + ": convoluzione diversa dall'attesa, " + std::to_string(int(r)) + " dB (blocco " + std::to_string(blk) + ")");
            }
        }
        ++k;
    }
    line("  %zu impulsi, blocchi da 1 a 4096 campioni, con e senza thread: scarto peggiore %.1f dB (%s)", irs.size(), worst, worstWhat.c_str());
}

// ---------------------------------------------------------------- 2. click
// energia sopra 6 kHz in finestre da 2 ms: il passo di un comando non deve fare un picco oltre il suono di prima e di dopo
static std::vector<double> hfEnv(const std::vector<float>& y, double fs) {
    // passa-alto di Butterworth del 4o ordine a 6 kHz (due biquad)
    auto hp = [&](std::vector<double> x) {
        const double w = std::tan(M_PI * 6000 / fs);
        for (double q : {0.5412, 1.3066}) {
            const double n = 1 / (1 + w / q + w * w), b0 = n, b1 = -2 * n, b2 = n, a1 = 2 * (w * w - 1) * n, a2 = (1 - w / q + w * w) * n;
            double z1 = 0, z2 = 0;
            for (auto& v : x) { const double o = b0 * v + z1; z1 = b1 * v - a1 * o + z2; z2 = b2 * v - a2 * o; v = o; }
        }
        return x;
    };
    auto h = hp(std::vector<double>(y.begin(), y.end()));
    const size_t w = size_t(fs * 0.002);
    std::vector<double> e;
    for (size_t i = 0; i + w <= h.size(); i += w) { double s = 0; for (size_t j = 0; j < w; ++j) s += h[i + j] * h[i + j]; e.push_back(s / double(w)); }
    return e;
}
static void testClicks(const IrData* room) {
    line("\n2. CLICK: ogni comando mosso di colpo mentre suona (seno 220 Hz e rumore rosa, mix 35 %%)");
    const double fs = 48000; const Layout st = layoutFor(2);
    struct Case { std::string what; RevParams base; int id; double a, b; };
    std::vector<Case> cases;
    RevParams algo; algo[rMix] = 35; algo[rDecay] = 2.5;
    RevParams irp = algo; irp[rEngine] = kIr;
    RevParams hy = algo; hy[rEngine] = kHybrid;
    for (int i = 0; i < kNumRevParams; ++i) {
        if (i == rActive) continue;
        const auto& in = revParamInfo(i);
        RevParams base = (i == rIrDecay || i == rIrLength || i == rIrSize || i == rIrReverse) ? irp : (i == rRoute || i == rBlend) ? hy : algo;
        if (i >= rEchoTime && i <= rEchoLevel) base[rEchoOn] = 1;
        if (i >= rSpecPos && i <= rSpecLevel) base[rSpecOn] = 1;
        cases.push_back({std::string(in.name) + " min->max", base, i, in.min, in.max});
        cases.push_back({std::string(in.name) + " max->min", base, i, in.max, in.min});
    }
    // cambi di motore e di stanza
    cases.push_back({"Engine ALGO->IR", algo, rEngine, 0, 1});
    cases.push_back({"Engine IR->HYBRID", irp, rEngine, 1, 2});
    cases.push_back({"Engine HYBRID->ALGO", hy, rEngine, 2, 0});
    cases.push_back({"Type HALL->REVERSE", algo, rType, 0, 8});
    cases.push_back({"Machine NAVATA->LAHR 76", algo, rMachine, 0, 1});
    int bad = 0; double worst = -100; std::string worstWhat;
    for (int sig = 0; sig < 2; ++sig) {
        const size_t n = size_t(fs * 3.2);
        std::vector<float> x(n);
        if (sig == 0) for (size_t i = 0; i < n; ++i) x[i] = float(0.25 * std::sin(2 * M_PI * 220 * double(i) / fs));
        else x = pink(n, 5, -18);
        for (const auto& c : cases) {
            RevParams p = c.base; p[c.id] = c.a;
            Rig g; g.start(p, fs, st, 128, room, true);
            std::vector<std::vector<float>> ch = {x, x};
            std::vector<float*> ptr(2);
            const size_t jump = size_t(fs * 2.0);
            for (size_t off = 0; off < n; off += 128) {
                if (off == jump) { RevParams q = p; q[c.id] = c.b; g.set(q); }
                const int len = int(std::min<size_t>(128, n - off));
                ptr[0] = ch[0].data() + off; ptr[1] = ch[1].data() + off;
                g.run(ptr.data(), len); g.collect();
            }
            bool fin = true; for (auto& v : ch) for (float s : v) if (!std::isfinite(s)) fin = false;
            if (!fin) { problem(c.what + ": NaN o infinito dopo il cambio"); ++bad; continue; }
            double rise = -100, rel = -200;
            for (int o = 0; o < 2; ++o) {
                auto e = hfEnv(ch[size_t(o)], fs);
                const size_t j = jump / size_t(fs * 0.002);
                double pre = 0, post = 0, ev = 0, sig = 0;
                for (size_t i = j - 200; i < j - 10; ++i) pre = std::max(pre, e[i]);          // 380 ms prima
                for (size_t i = j + 300; i < std::min(e.size(), j + 500); ++i) post = std::max(post, e[i]);  // da 0,6 a 1 s dopo
                for (size_t i = j - 2; i < j + 300; ++i) ev = std::max(ev, e[i]);          // il passaggio (fino a 0,6 s: anche i convolutori nuovi)
                for (size_t t = jump - size_t(fs * 0.4); t < jump; ++t) sig += double(ch[size_t(o)][t]) * ch[size_t(o)][t];
                sig /= fs * 0.4;
                const double r = db(ev / std::max({pre, post, 1e-16})), a = db(ev / std::max(1e-20, sig));
                if (a > -60 && r > rise) rise = r;    // sotto i -60 dB dalla musica un click non si sente
                rel = std::max(rel, a);
            }
            if (rise > worst) { worst = rise; worstWhat = c.what + (sig ? " (rumore)" : " (seno)"); }
            if (rise > 6) { char b[64]; std::snprintf(b, sizeof b, " (a %.0f dB dalla musica)", rel); problem(c.what + (sig ? " (rumore)" : " (seno)") + ": transitorio di " + std::to_string(int(rise + 0.5)) + " dB sopra il suono di prima e di dopo" + b); ++bad; }
        }
    }
    line("  %zu cambi x 2 segnali: %d con transitorio oltre 6 dB; il piu' forte %.1f dB (%s)", cases.size(), bad, worst, worstWhat.c_str());
}

// ---------------------------------------------------------------- 3. stanze: misure come per una stanza vera
struct RoomMetrics {
    bool ok = false;
    double t30_1k = 0, edtRatio = 0, curvature = 0, br = 0, tr = 0, tmix = 0, ned = 0, color = 0, c80 = 0;
};
static RoomMetrics measure(const std::vector<float>& h0, double fs) {
    RoomMetrics m;
    if (h0.size() < size_t(fs * 0.1)) return m;
    const size_t t0 = onsetIndex(h0);
    auto b = octaveSplit(h0, fs);
    auto T = [&](int band) { Params p = analyze(b[size_t(band)], t0, fs); return p.t30Valid ? p.t30 : p.t20Valid ? p.t20 : 0.0; };
    Params p1k = analyze(b[5], t0, fs);
    const double t125 = T(2), t250 = T(3), t500 = T(4), t1k = p1k.t30Valid ? p1k.t30 : p1k.t20, t4k = T(7);
    if (t1k <= 0.05) return m;
    m.t30_1k = t1k; m.edtRatio = p1k.edtValid ? p1k.edt / t1k : 0; m.curvature = p1k.curvature; m.c80 = analyze(h0, t0, fs).c80;
    m.br = (t500 + t1k) > 0 ? (t125 + t250) / (t500 + t1k) : 0;
    m.tr = t4k / t1k;
    // densita' normalizzata degli echi (Abel e Huang), finestre da 20 ms
    const size_t w = size_t(fs * 0.02);
    std::vector<double> ned;
    for (size_t i = t0; i + w <= h0.size(); i += w / 2) {
        double s = 0; for (size_t j = 0; j < w; ++j) s += double(h0[i + j]) * h0[i + j];
        const double sd = std::sqrt(s / double(w)); if (sd <= 0) break;
        size_t c = 0; for (size_t j = 0; j < w; ++j) if (std::fabs(h0[i + j]) > sd) ++c;
        ned.push_back(double(c) / double(w) / 0.3173);
    }
    m.tmix = 0;
    for (size_t i = 0; i + 2 < ned.size(); ++i) if ((ned[i] + ned[i + 1] + ned[i + 2]) / 3 >= 0.9) { m.tmix = double(i) * 0.01; break; }
    // coda: da tmix (almeno 50 ms) per 250 ms o fino a -40 dB
    const size_t a = t0 + size_t(fs * std::max(0.05, m.tmix + 0.02));
    const size_t len = std::min(h0.size() > a ? h0.size() - a : 0, size_t(fs * std::min(0.25, std::max(0.06, t1k * 0.4))));
    double nn = 0; int cnt = 0;
    for (size_t i = (a - t0) / (w / 2); i < std::min(ned.size(), (a - t0 + len) / (w / 2)); ++i) { nn += ned[i]; ++cnt; }
    m.ned = cnt ? nn / cnt : 0;
    if (len < size_t(fs * 0.04)) return m;
    // colorazione: scarto (dB) dello spettro dalla sua media a 1/3 d'ottava, 300 Hz - 8 kHz (rumore diffuso: ~5,6 dB)
    const size_t N = nextPow2(len);
    std::vector<cplx> X(N, 0.0);
    for (size_t i = 0; i < len; ++i) X[i] = h0[a + i] * (0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(len - 1)));
    fft(X, false);
    std::vector<double> P(N / 2); for (size_t k = 1; k < N / 2; ++k) P[k] = std::norm(X[k]) + 1e-30;
    double s1 = 0, s2 = 0; int nb = 0;
    for (size_t k = 1; k < N / 2; ++k) {
        const double f = double(k) * fs / double(N);
        if (f < 300 || f > std::min(8000.0, fs * 0.4)) continue;
        const size_t k0 = size_t(double(k) / 1.122), k1 = std::min(N / 2 - 1, size_t(double(k) * 1.122));
        double sm = 0; for (size_t j = k0; j <= k1; ++j) sm += P[j]; sm /= double(k1 - k0 + 1);
        const double d = 10 * std::log10(P[k] / sm); s1 += d; s2 += d * d; ++nb;
    }
    if (nb > 10) { const double mu = s1 / nb; m.color = std::sqrt(std::max(0.0, s2 / nb - mu * mu)); }
    m.ok = true;
    return m;
}
static void testRooms(const fs::path& refDir) {
    line("\n3. STANZE: la libreria NAVATA misurata come stanze vere, confrontata con %s", refDir.filename().c_str());
    std::vector<RoomMetrics> ref;
    if (fs::is_directory(refDir))
        for (auto& e : fs::recursive_directory_iterator(refDir)) {
            if (!e.is_regular_file() || !isAudioPath(e.path().string())) continue;
            WavData w; std::string err;
            if (!readAudio(e.path().string(), w, err) || w.ch.empty()) continue;
            auto m = measure(w.ch[0], w.sampleRate);
            if (m.ok && m.t30_1k > 0.2) ref.push_back(m);
        }
    auto pct = [&](auto get, double q) { std::vector<double> v; for (auto& m : ref) { const double x = get(m); if (x > 0) v.push_back(x); } if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[size_t(q * double(v.size() - 1))]; };
    struct Col { const char* name; double (*get)(const RoomMetrics&); };
    const Col cols[] = {{"EDT/T30", [](const RoomMetrics& m) { return m.edtRatio; }}, {"curv %", [](const RoomMetrics& m) { return std::fabs(m.curvature) + 1e-9; }},
                        {"bassi", [](const RoomMetrics& m) { return m.br; }}, {"alti", [](const RoomMetrics& m) { return m.tr; }},
                        {"densita'", [](const RoomMetrics& m) { return m.ned; }}, {"colore dB", [](const RoomMetrics& m) { return m.color; }},
                        {"tmix ms", [](const RoomMetrics& m) { return m.tmix * 1000 + 1e-9; }}};
    line("  stanze vere misurate: %zu. Per ogni misura, dal 5 al 95 percentile:", ref.size());
    double lo[7], hi[7];
    for (int c = 0; c < 7; ++c) { lo[c] = pct(cols[c].get, 0.05); hi[c] = pct(cols[c].get, 0.95); line("    %-10s %.2f ... %.2f (mediana %.2f)", cols[c].name, lo[c], hi[c], pct(cols[c].get, 0.5)); }
    line("  %-22s %6s %7s %6s %6s %6s %6s %8s %7s %s", "stanza NAVATA", "T30", "EDT/T30", "curv%", "bassi", "alti", "dens.", "colore", "tmix", "");
    int out = 0;
    for (const auto& it : libraryItems()) {
        std::string e; auto ir = loadIr("navata:" + it.id, e);
        if (!ir) { problem(it.id + ": non calcolata"); continue; }
        auto m = measure(ir->ch[0], ir->fs);
        if (!m.ok) { line("  %-22s (troppo corta per misurarla)", it.name.c_str()); continue; }
        std::string flag;
        const bool isRoom = it.rtPredicted > 0.2;
        const double v[7] = {m.edtRatio, std::fabs(m.curvature), m.br, m.tr, m.ned, m.color, m.tmix * 1000};
        if (isRoom) for (int c = 0; c < 7; ++c) {
            if (c == 6 || (c == 1 && v[c] < hi[c]) || (c == 3 && m.t30_1k > 4)) continue;   // tmix dipende dal volume; alti di chiese enormi: l'aria
            if (v[c] < lo[c] * 0.9 || v[c] > hi[c] * 1.1) flag += std::string(" ") + cols[c].name;
        }
        line("  %-22s %6.2f %7.2f %6.1f %6.2f %6.2f %6.2f %8.2f %7.0f %s", it.name.c_str(), m.t30_1k, m.edtRatio, m.curvature, m.br, m.tr, m.ned, m.color, m.tmix * 1000,
             flag.empty() ? "" : ("<- fuori dalle stanze vere:" + flag).c_str());
        if (!flag.empty()) ++out;
    }
    line("  stanze NAVATA fuori dall'intervallo delle stanze vere in almeno una misura: %d", out);
}

// ---------------------------------------------------------------- 4. livelli
static double wetRms(RevParams p, const IrData* ir) {
    const double fs = 48000; const Layout st = layoutFor(2);
    p[rMix] = 100; p[rFreeze] = 0;
    Rig g; g.start(p, fs, st, 256, ir, false);
    const size_t n = size_t(fs * 5);
    auto y = render(g, {pink(n, 1), pink(n, 2)});
    double s = 0; for (int c = 0; c < 2; ++c) for (size_t i = size_t(fs * 1.5); i < n; ++i) s += double(y[size_t(c)][i]) * y[size_t(c)][i];
    return db(s / (2.0 * double(n - size_t(fs * 1.5)))) + 20;   // rispetto all'ingresso (-20 dB RMS)
}
static void testLevels() {
    line("\n4. LIVELLI con rumore rosa a -20 dB RMS (mix 100 %%): dB del riverbero rispetto all'ingresso");
    std::vector<std::pair<std::string, double>> L;
    std::vector<double> irs;
    for (const auto& it : libraryItems()) {
        std::string e; auto ir = loadIr("navata:" + it.id, e); if (!ir) continue;
        RevParams p; p[rEngine] = kIr; L.push_back({"IR " + it.name, wetRms(p, ir.get())});
        irs.push_back(L.back().second);
    }
    if (!irs.empty()) { auto w = irs; std::sort(w.begin(), w.end()); line("  libreria IR (%zu): da %+.1f a %+.1f dB, mediana %+.1f", w.size(), w.front(), w.back(), w[w.size() / 2]); }
    {
        std::string head = "  tipo \\ macchina ";
        for (int m = 0; m < kNumMachines; ++m) { char b[16]; std::snprintf(b, sizeof b, "%9.9s", machineName(m)); head += b; }
        line("%s", head.c_str());
    }
    for (int t = 0; t < kNumTypes; ++t) {
        std::string row; { char b[32]; std::snprintf(b, sizeof b, "  %-16s", revSwitchLabel(rType, t)); row = b; }
        for (int m = 0; m < kNumMachines; ++m) {
            if (m && (t == tNonLin || t == tReverse)) { row += "        -"; continue; }
            RevParams p; p[rType] = t; p[rMachine] = m;
            const double v = wetRms(p, nullptr);
            L.push_back({std::string("ALGO ") + revSwitchLabel(rType, t) + " " + machineName(m), v});
            char b[16]; std::snprintf(b, sizeof b, "%+9.1f", v); row += b;
        }
        line("%s", row.c_str());
    }
    {
        std::string e; auto hall = loadIr("navata:concert-hall", e);
        for (int b : {0, 50, 100}) for (int r : {0, 1}) { RevParams p; p[rEngine] = kHybrid; p[rBlend] = b; p[rRoute] = r; L.push_back({"HYBRID blend " + std::to_string(b) + (r ? " serial" : " parallel"), wetRms(p, hall.get())}); line("  %-44s %+6.1f dB", L.back().first.c_str(), L.back().second); }
    }
    std::vector<double> v; for (auto& x : L) v.push_back(x.second);
    std::sort(v.begin(), v.end());
    const double med = v[v.size() / 2];
    int out = 0;
    for (auto& x : L) if (std::fabs(x.second - med) > 6) { line("  %-44s %+6.1f dB  <- %+.1f dB dalla mediana", x.first.c_str(), x.second, x.second - med); ++out; }
    line("  %zu voci: mediana %+.1f dB, da %+.1f a %+.1f dB; %d oltre 6 dB dalla mediana", L.size(), med, v.front(), v.back(), out);
    std::string worstHi, worstLo; double hi = -99, lo = 99;
    for (auto& x : L) { if (x.second > hi) { hi = x.second; worstHi = x.first; } if (x.second < lo) { lo = x.second; worstLo = x.first; } }
    line("  piu' forte: %s (%+.1f); piu' piano: %s (%+.1f)", worstHi.c_str(), hi, worstLo.c_str(), lo);
}

// ---------------------------------------------------------------- 5. ascolti
static void testListen(const fs::path& srcDir, const fs::path& outDir) {
    line("\n5. ASCOLTI in %s", outDir.c_str());
    fs::create_directories(outDir);
    struct Src { std::string tag; WavData w; };
    std::vector<Src> srcs;
    if (fs::is_directory(srcDir))
        for (auto& e : fs::directory_iterator(srcDir)) {
            if (!isAudioPath(e.path().string())) continue;
            Src s; s.tag = e.path().stem().string(); std::string err;
            if (!readAudio(e.path().string(), s.w, err)) continue;
            if (s.w.ch.size() == 1) s.w.ch.push_back(s.w.ch[0]);
            s.w.ch.resize(2);
            srcs.push_back(std::move(s));
        }
    if (srcs.empty()) { line("  (nessuna sorgente)"); return; }
    int files = 0;
    auto go = [&](const Src& s, RevParams p, const IrData* ir, const std::string& name) {
        const double fs = s.w.sampleRate;
        const double tail = 2.5 + (p[rEngine] != kIr ? p[rDecay] : 0) + (ir ? double(ir->ch[0].size()) / ir->fs : 0);
        std::vector<std::vector<float>> ch(2, std::vector<float>(s.w.frames() + size_t(fs * std::min(12.0, tail)), 0.f));
        for (int c = 0; c < 2; ++c) std::copy(s.w.ch[size_t(c)].begin(), s.w.ch[size_t(c)].end(), ch[size_t(c)].begin());
        Rig g; g.start(p, fs, layoutFor(2), 512, ir, false);
        auto y = render(g, ch);
        double pk = 0; for (auto& v : y) for (float x : v) pk = std::max(pk, double(std::fabs(x)));
        if (pk > 0.89) for (auto& v : y) for (float& x : v) x = float(x * 0.89 / pk);   // -1 dBFS al massimo, solo se serve
        WavData o; o.sampleRate = fs; o.ch = y; std::string err;
        writeWav((outDir / (s.tag + " - " + name + ".wav")).string(), o, 24, err); ++files;
    };
    for (const auto& s : srcs) {
        WavData dry = s.w; std::string err; writeWav((outDir / (s.tag + " - 00 asciutto.wav")).string(), dry, 24, err);
        int i = 0;
        for (const auto& it : libraryItems()) {
            std::string e; auto ir = loadIr("navata:" + it.id, e); if (!ir) continue;
            RevParams p; p[rEngine] = kIr; p[rMix] = 30;
            char nm[160]; std::snprintf(nm, sizeof nm, "%02d %s - %s", ++i, it.cat.c_str(), it.name.c_str());
            go(s, p, ir.get(), nm);
        }
        std::string e; auto hall = loadIr("navata:concert-hall", e), plate = loadIr("navata:bright-plate", e), cat = loadIr("navata:cathedral", e);
        { RevParams p; p[rEngine] = kHybrid; p[rType] = tHall; p[rDecay] = 4; p[rMix] = 30; go(s, p, hall.get(), "90 HYBRID sala da concerto + HALL parallel"); }
        { RevParams p; p[rEngine] = kHybrid; p[rRoute] = routeSerial; p[rType] = tPlate; p[rMachine] = 1; p[rDecay] = 2.5; p[rMix] = 30; go(s, p, plate.get(), "91 HYBRID piastra + PLATE LAHR 76 serial"); }
        { RevParams p; p[rEngine] = kIr; p[rIrReverse] = 1; p[rMix] = 35; go(s, p, cat.get(), "92 IR cattedrale REVERSE"); }
        { RevParams p; p[rEngine] = kIr; p[rIrSize] = 200; p[rMix] = 30; go(s, p, hall.get(), "93 IR sala da concerto SIZE 200"); }
        { RevParams p; p[rEngine] = kIr; p[rIrSize] = 50; p[rMix] = 30; go(s, p, cat.get(), "94 IR cattedrale SIZE 50"); }
    }
    line("  %d file per %zu sorgenti", files, srcs.size());
}

// ---------------------------------------------------------------- soak
static unsigned gSeed0 = 1, gSeedStep = 1;   // piu' copie in parallelo: semi diversi
static void soak(double hours, const fs::path& outDir) {
    line("\nPROVA LUNGA (%.1f ore): parametri, formati, blocchi e segnali a caso", hours);
    std::vector<std::shared_ptr<IrData>> irs;
    for (const auto& it : libraryItems()) { std::string e; if (auto ir = loadIr("navata:" + it.id, e)) irs.push_back(ir); }
    const double end = now() + hours * 3600;
    const int nchs[] = {1, 2, 2, 2, 4, 6, 8, 12, 16, 9};
    const double rates[] = {44100, 48000, 48000, 88200, 96000, 192000};
    long runs = 0, secs = 0; int fails = 0;
    double worstLoad = 0;
    for (unsigned seed = gSeed0; now() < end; seed += gSeedStep) {
        std::mt19937 g(seed);
        auto U = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(g); };
        auto I = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(g); };
        auto randParams = [&]() {
            RevParams p;
            for (int i = 0; i < kNumRevParams; ++i) {
                const auto& in = revParamInfo(i);
                if (i == rActive) { p[i] = 1; continue; }
                double v = in.log ? in.min * std::pow(in.max / in.min, U(0, 1)) : U(in.min, in.max);
                if (in.steps) v = std::round(v);
                if (U(0, 1) < 0.4) v = in.def;   // spesso al valore normale
                if (U(0, 1) < 0.05) v = U(0, 1) < 0.5 ? in.min : in.max;   // a volte agli estremi
                p[i] = v;
            }
            p[rFreeze] = U(0, 1) < 0.05; p[rSpecFreeze] = U(0, 1) < 0.05;
            if (p[rEchoFeedback] > 100 && U(0, 1) < 0.7) p[rEchoFeedback] = U(0, 100);
            return p;
        };
        const int nch = nchs[I(0, 9)];
        const double fsr = rates[I(0, 5)];
        const int blk = std::vector<int>{1, 16, 32, 64, 100, 128, 256, 441, 512, 1024, 2048}[size_t(I(0, 10))];
        auto keys = layoutKeys(nch);
        const Layout lay = layoutFromKey(keys[size_t(I(0, int(keys.size()) - 1))], nch);
        const IrData* ir = irs[size_t(I(0, int(irs.size()) - 1))].get();
        RevParams p = randParams();
        const bool thr = U(0, 1) < 0.7;   // il plugin usa sempre i thread; senza e' il render offline
        Rig rig; rig.start(p, fsr, lay, blk, ir, thr);
        rig.rv.setTempo(U(60, 200));
        const double dur = U(2, 8);
        const size_t n = size_t(fsr * dur), stop = size_t(double(n) * U(0.2, 0.6));
        const int sig = I(0, 5);
        std::normal_distribution<double> nd(0, 1);
        std::vector<std::vector<float>> buf(static_cast<size_t>(nch), std::vector<float>(static_cast<size_t>(blk)));
        std::vector<float*> ptr(static_cast<size_t>(nch));
        double inPk = 0, outPk = 0, lateMax = 0, maxBlockSec = 0;
        int slow = 0, timed = 0, sinceSet = 1000;   // blocchi oltre il 50 % del tempo reale (uno solo puo' essere il sistema operativo)
        bool bad = false;
        const bool hold = p[rFreeze] > 0.5 || p[rSpecFreeze] > 0.5 || p[rEchoFeedback] > 100 || (p[rSpecOn] > 0.5 && p[rSpecFeedback] > 90);
        for (size_t off = 0; off < n; off += size_t(blk)) {
            const int len = int(std::min<size_t>(size_t(blk), n - off));
            for (int c = 0; c < nch; ++c) {
                for (int i = 0; i < len; ++i) {
                    const size_t t = off + size_t(i);
                    double v = 0;
                    if (t < stop) switch (sig) {
                        case 0: v = 0.2 * nd(g); break;
                        case 1: v = 0.5 * std::sin(2 * M_PI * 97.0 * double(t) / fsr * (1 + c)); break;
                        case 2: v = (t % size_t(fsr * 0.5) == 0) ? 1.0 : 0.0; break;
                        case 3: v = 8.0 * nd(g); break;                  // +18 dBFS
                        case 4: v = 1e-25 * nd(g); break;                // quasi zero: denormali
                        default: v = (t / 2400 % 2) ? 0.9 : -0.9; break; // onda quadra piena
                    }
                    buf[size_t(c)][size_t(i)] = float(v);
                    inPk = std::max(inPk, std::fabs(v));
                }
                ptr[size_t(c)] = buf[size_t(c)].data();
            }
            if (U(0, 1) < 0.02) {   // un comando cambia (a volte tutti)
                if (U(0, 1) < 0.1) { const bool fz = p[rFreeze] > 0.5; p = randParams(); p[rFreeze] = fz; }
                else { const int i = I(1, kNumRevParams - 1); const auto& in = revParamInfo(i); if (i != rFreeze && i != rSpecFreeze && i != rEchoFeedback) p[i] = in.steps ? double(I(int(in.min), int(in.max))) : U(in.min, in.max); }
                rig.set(p, I(0, 30));
                sinceSet = 0;
            }
            ++sinceSet;
            rig.feed();   // fuori dal tempo misurato: nel plugin lo fa il thread di lavoro
            const double t0 = cpuNow(), w0 = Convolver::waitSeconds();
            rig.rv.process(ptr.data(), len);
            // senza l'attesa delle fasce lunghe (c'e' solo perche' qui si calcola piu' veloce del tempo reale)
            const double dt = std::max(0.0, cpuNow() - t0 - (Convolver::waitSeconds() - w0));
            rig.collect();   // fuori dal tempo misurato, come nel plugin
            if (thr && (!rig.pending || rig.pendingIn <= 0)) {   // tempo reale: solo come nel plugin
                const double l = dt / (double(len) / fsr);
                maxBlockSec = std::max(maxBlockSec, l);
                ++timed; if (l > 1.0) { ++slow; if (std::getenv("NAVATA_SLOW")) std::fprintf(stderr, "lento %.0f%% blocco %zu dopoSet %d eng %d type %d spec %d echo %d freeze %d specFrz %d size %.0f decay %.2f\n", l * 100, off / size_t(blk), sinceSet, int(p[rEngine]), int(p[rType]), int(p[rSpecOn]), int(p[rEchoOn]), int(p[rFreeze]), int(p[rSpecFreeze]), p[rSize], p[rDecay]); }
            }
            for (int c = 0; c < nch; ++c) for (int i = 0; i < len; ++i) {
                const float y = buf[size_t(c)][size_t(i)];
                if (!std::isfinite(y)) bad = true;
                outPk = std::max(outPk, double(std::fabs(y)));
                if (off + size_t(i) > n - size_t(fsr * 0.25)) lateMax = std::max(lateMax, double(std::fabs(y)));
            }
            if (bad) break;
        }
        ++runs; secs += long(dur);
        worstLoad = std::max(worstLoad, maxBlockSec);
        char what[200];
        std::snprintf(what, sizeof what, "seme %u: %d canali %s, %.0f Hz, blocco %d, motore %d, tipo %d, segnale %d", seed, nch, lay.key, fsr, blk, int(p[rEngine]), int(p[rType]), sig);
        if (bad) { problem(std::string(what) + ": NaN o infinito"); ++fails; continue; }
        const double lim = std::max(inPk, 0.05) * 64;   // +36 dB sopra il picco d'ingresso: oltre, qualcosa esplode
        if (outPk > lim && outPk > 4) { problem(std::string(what) + ": picco d'uscita " + std::to_string(20 * std::log10(outPk)) + " dBFS"); ++fails; }
        // problema: piu' di 3 blocchi che superano il loro tempo reale (tempo CPU del thread audio: un buco nell'audio)
        if (blk >= 64 && slow > 3) { problem(std::string(what) + ": " + std::to_string(slow) + " blocchi su " + std::to_string(timed) + " oltre il tempo reale (il piu' lento " + std::to_string(int(maxBlockSec * 100)) + " %)"); ++fails; }
        (void)lateMax; (void)hold;
        if (runs % 200 == 0) line("  %ld prove (%ld s di audio), %d problemi, blocco piu' lento %.0f %% del tempo reale", runs, secs, fails, worstLoad * 100);
    }
    line("  FINE: %ld prove (%ld s di audio, %.1f ore), %d problemi, blocco piu' lento %.0f %% del tempo reale", runs, secs, double(secs) / 3600, fails, worstLoad * 100);
    (void)outDir;
}

static void when(int id, double a, double b, int eng) {
    const double fs = 48000; const Layout st = layoutFor(2);
    std::string e; auto room = loadIr("navata:concert-hall", e);
    RevParams p; p[rMix] = 35; p[rDecay] = 2.5; p[rEngine] = eng; p[id] = a;
    Rig g; g.start(p, fs, st, 128, room.get(), true);
    const size_t n = size_t(fs * 3.2), jump = size_t(fs * 2.0);
    std::vector<float> x(n); for (size_t i = 0; i < n; ++i) x[i] = float(0.25 * std::sin(2 * M_PI * 220 * double(i) / fs));
    std::vector<std::vector<float>> ch = {x, x}; std::vector<float*> ptr(2);
    for (size_t off = 0; off < n; off += 128) { if (off == jump) { RevParams q = p; q[id] = b; g.set(q); } ptr[0] = ch[0].data() + off; ptr[1] = ch[1].data() + off; g.run(ptr.data(), 128); g.collect(); }
    auto env = hfEnv(ch[0], fs);
    const size_t j = jump / 96;
    for (size_t i = j - 5; i < j + 120; ++i) std::printf("%+.0fms:%.0f ", (double(i) - double(j)) * 2, db(env[i]));
    std::printf("\n");
}
// carico per blocco: media e massimo (dopo il primo secondo), per ogni motore e tipo, con e senza ECHO e SPECTRAL
static double gProfAmp = 0.1;
static void prof(int nch, const char* key, double fs, int blk) {
    std::string e; auto room = loadIr("navata:concert-hall", e);
    const Layout lay = layoutFromKey(key, nch);
    for (int fx = 0; fx < 2; ++fx) for (int eng = 0; eng < 3; ++eng) for (int t = 0; t < kNumTypes; ++t) {
        if (eng == kIr && t) continue;
        RevParams p; p[rEngine] = eng; p[rType] = t; p[rEchoOn] = fx; p[rSpecOn] = fx;
        Rig g; g.start(p, fs, lay, blk, room.get(), true);
        std::vector<std::vector<float>> buf(static_cast<size_t>(nch), std::vector<float>(static_cast<size_t>(blk)));
        std::vector<float*> ptr(static_cast<size_t>(nch));
        std::mt19937 r(1); std::normal_distribution<double> nd(0, gProfAmp);
        double sum = 0, mx = 0; int cnt = 0; std::vector<double> all;
        const size_t n = size_t(fs * 4);
        for (size_t off = 0; off < n; off += size_t(blk)) {
            for (int c = 0; c < nch; ++c) { for (auto& v : buf[size_t(c)]) v = float(nd(r)); ptr[size_t(c)] = buf[size_t(c)].data(); }
            g.feed(); const double t0 = cpuNow(), w0 = Convolver::waitSeconds(); g.rv.process(ptr.data(), blk); const double l = std::max(0.0, cpuNow() - t0 - (Convolver::waitSeconds() - w0)) / (blk / fs); g.collect();
            if (off > size_t(fs)) { sum += l; mx = std::max(mx, l); ++cnt; all.push_back(l); }
        }
        std::sort(all.begin(), all.end());
        std::printf("fx %d motore %d tipo %d: media %5.1f %%  99%% %5.1f %%  max %5.1f %%\n", fx, eng, t, 100 * sum / cnt, 100 * all[all.size() * 99 / 100], 100 * mx);
    }
}

// quanto costa il blocco subito dopo il cambio di ogni comando (16 canali, 48 kHz, blocco 64)
static void profSet() {
    std::string e; auto room = loadIr("navata:concert-hall", e);
    const int nch = 16, blk = 64; const double fs = 48000;
    const Layout lay = layoutFromKey("ambi3", nch);
    for (int id = 1; id < kNumRevParams; ++id) {
        const auto& in = revParamInfo(id);
        RevParams p; p[rType] = 1; p[rSpecOn] = 1; p[rEchoOn] = 1;
        Rig g; g.start(p, fs, lay, blk, room.get(), true);
        std::vector<std::vector<float>> buf(static_cast<size_t>(nch), std::vector<float>(static_cast<size_t>(blk)));
        std::vector<float*> ptr(static_cast<size_t>(nch));
        std::mt19937 r(1); std::normal_distribution<double> nd(0, 0.1);
        double base = 0, worst = 0;
        for (int b = 0; b < 3000; ++b) {
            if (b % 300 == 150) { RevParams q = p; q[id] = (b / 300) % 2 ? in.max : in.min; if (id == rEngine) q[id] = 0; g.set(q, 0); p = q; }
            for (int c = 0; c < nch; ++c) { for (auto& v : buf[size_t(c)]) v = float(nd(r)); ptr[size_t(c)] = buf[size_t(c)].data(); }
            g.feed(); const double t0 = now(); g.rv.process(ptr.data(), blk); const double l = (now() - t0) / (blk / fs); g.collect();
            if (b > 100) { if (b % 300 == 150 || b % 300 == 151) worst = std::max(worst, l); else base = std::max(base, l); }
        }
        if (worst > 0.3) std::printf("%-16s dopo il cambio %5.0f %%  (altri blocchi max %5.0f %%)\n", in.name, 100 * worst, 100 * base);
    }
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "profset") { profSet(); return 0; }
    if (argc > 1 && std::string(argv[1]) == "prof") { if (argc > 6) gProfAmp = std::atof(argv[6]); prof(std::atoi(argv[2]), argv[3], std::atof(argv[4]), std::atoi(argv[5])); return 0; }
    if (argc > 1 && std::string(argv[1]) == "when") { when(std::atoi(argv[2]), std::atof(argv[3]), std::atof(argv[4]), std::atoi(argv[5])); return 0; }
    const std::string mode = argc > 1 ? argv[1] : "all";
    if (mode == "soak") {
        const double h = argc > 2 ? std::atof(argv[2]) : 0.05;
        const fs::path out = argc > 3 ? argv[3] : "build/soundcheck";
        if (argc > 5) { gSeed0 = unsigned(std::atoi(argv[4])); gSeedStep = unsigned(std::atoi(argv[5])); }
        fs::create_directories(out);
        R = std::fopen((out / "soak.txt").c_str(), "w");
        soak(h, out);
        line("problemi: %d", issues);
        return issues ? 1 : 0;
    }
    const fs::path ref = argc > 2 ? argv[2] : "build/irref", src = argc > 3 ? argv[3] : "build/sorgenti", out = argc > 4 ? argv[4] : "build/soundcheck";
    fs::create_directories(out);
    R = std::fopen((out / "suono.txt").c_str(), "w");
    line("FCP NAVATA - prove di suono");
    const double t0 = now();
    std::vector<std::shared_ptr<IrData>> irs;
    for (const auto& it : libraryItems()) { std::string e; if (auto ir = loadIr("navata:" + it.id, e)) irs.push_back(ir); }
    int k = 0;
    if (fs::is_directory(ref))
        for (auto& e : fs::recursive_directory_iterator(ref)) {
            if (!e.is_regular_file() || !isAudioPath(e.path().string()) || (k++ % 23)) continue;
            std::string err; if (auto ir = loadIr(e.path().string(), err)) irs.push_back(ir);
        }
    const std::string only = argc > 5 ? argv[5] : "12345";
    if (only.find('1') != std::string::npos) testExact(irs);
    if (only.find('2') != std::string::npos) testClicks(irs[10].get());
    if (only.find('3') != std::string::npos) testRooms(ref);
    if (only.find('4') != std::string::npos) testLevels();
    if (only.find('5') != std::string::npos) testListen(src, out / "ascolti");
    line("\nproblemi: %d (%.0f s)", issues, now() - t0);
    return issues ? 1 : 0;
}
