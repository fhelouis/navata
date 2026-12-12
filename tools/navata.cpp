// FCP NAVATA - riga di comando.
//   navata sweep OUT.wav [--T 15 --gap 8 --reps 3 --sources 1 --fs 48000 --level -12 --f1 20 --f2 22000 --preroll 2]
//       segnale di prova da suonare con un altro lettore (una traccia per cassa)
//   navata analyze REC.wav [--external | --impulses | --ir] [stesse opzioni dello sweep] [--out CARTELLA]
//       --external (predefinito): registrazione fatta con un altro apparecchio, trova gli sweep e corregge la deriva
//       --same: registrazione allineata al campione 0 del segnale di prova (stessa scheda)
//   navata simulate CARTELLA [opzioni dello sweep] [--mics 2]
//       misura completa su una chiesa simulata (per provare tutto senza scheda)
//   navata compare A.wav B.wav
//       due risposte all'impulso (due posizioni, due stanze): le differenze dei parametri contate in JND
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "navata/Fft.h"
#include "navata/Measure.h"
#include "navata/Store.h"
#include "navata/Wav.h"

using namespace navata;

static void usage() {
    std::puts("FCP NAVATA - misura delle stanze con lo sweep esponenziale di Angelo Farina\n"
              "  navata sweep OUT.wav [--T 15 --gap 8 --reps 3 --sources 1 --fs 48000 --level -12]\n"
              "  navata analyze REC.wav [--external|--same|--impulses|--ir] [opzioni dello sweep] [--out CARTELLA]\n"
              "  navata simulate CARTELLA [opzioni dello sweep] [--mics 2]\n"
              "  navata compare A.wav B.wav   (differenze in JND, la piu' piccola differenza udibile)");
}

static const char* verdictName(int v) {
    static const char* n[] = {"ottima", "buona", "utilizzabile", "da rifare"};
    return n[std::min(3, std::max(0, v))];
}

static const char* jndWord(double n) {
    static const char* w[] = {"non si sente", "al limite, si sente in A/B", "si sente"};
    return w[jndClass(n)];
}

static void printSingle(const Single& v) {
    std::printf("  numeri unici (500 Hz-1 kHz):");
    for (int q = 0; q < kJndParams; ++q)
        if (v.ok[q]) std::printf("  %s %.*f %s", jndKey(q), q == jD50 || q == jTs ? 0 : q <= jT8k ? 2 : 1, v.v[q], jndUnit(q));
    std::printf("\n");
}

static void printResult(const MeasureResult& r) {
    std::printf("Verdetto: %s\n", verdictName(r.verdict));
    for (const auto& p : r.pairs) {
        std::printf("\nCassa %d -> microfono %d   picco %.1f dBFS, rumore %.1f dBFS, arrivo %.2f ms, H2 %.0f dB, H3 %.0f dB, ripetizioni %d, IR %.2f s\n",
                    p.source + 1, p.mic + 1, p.recPeakDb, p.noiseDb, p.delayMs, p.h2Db, p.h3Db, p.repsUsed, p.lengthSec);
        std::printf("  banda    EDT    T20    T30    C80    D50    INR\n");
        for (int b = 1; b <= 8 && b < int(p.bands.size()); ++b) {
            const Params& q = p.bands[size_t(b)];
            std::printf("  %5s  %5.2f  %5.2f  %5.2f  %5.1f  %5.1f  %5.1f\n", bandName(b), q.edtValid ? q.edt : 0.0, q.t20Valid ? q.t20 : 0.0,
                        q.t30Valid ? q.t30 : 0.0, q.c80, q.d50, q.fit.ok ? q.fit.inr : 0.0);
        }
        printSingle(p.single);
        if (p.repJnd >= 0)
            std::printf("  ripetizioni: differenza piu' grande %.2f JND (%s): %s\n", p.repJnd, jndKey(p.repJndParam), jndWord(p.repJnd));
    }
    std::printf("\nControlli:\n");
    for (const auto& c : r.checks)
        if (c.severity > 0 || c.code == "drift")
            std::printf("  %s %s (cassa %d, mic %d, ripetizione %d): %.1f\n", c.severity == 2 ? "!!" : c.severity == 1 ? " !" : "  ",
                        c.code.c_str(), c.source + 1, c.mic + 1, c.rep + 1, c.value);
    std::printf("\nProssima misura: sweep %.0f s, silenzio %.0f s, %d ripetizioni (riverbero più lungo %.2f s)\n", r.suggestT, r.suggestGap,
                r.suggestReps, r.rtMax);
}

int main(int argc, char** argv) {
    if (argc < 3) { usage(); return 1; }
    const std::string cmd = argv[1], path = argv[2];
    if (cmd == "compare") {
        if (argc < 4) { usage(); return 1; }
        WavData a, b;
        std::string e;
        if (!readWav(argv[2], a, e) || !readWav(argv[3], b, e)) { std::fprintf(stderr, "%s\n", e.c_str()); return 1; }
        MeasureResult ra = analyzeIr(a.ch, a.sampleRate), rb = analyzeIr(b.ch, b.sampleRate);
        const size_t n = std::min(ra.pairs.size(), rb.pairs.size());
        double worst = 0;
        for (size_t i = 0; i < n; ++i) {
            std::printf("\nCanale %zu\n  parametro      A          B        JND     differenza\n", i + 1);
            for (const auto& it : jndCompare(ra.pairs[i].single, rb.pairs[i].single)) {
                if (!it.ok) { std::printf("  %-6s        —          —                 non misurabile\n", jndKey(it.param)); continue; }
                const int d = it.param == jD50 || it.param == jTs ? 0 : it.param <= jT8k ? 2 : 1;
                std::printf("  %-6s  %8.*f %-2s %8.*f %-2s %6.*f   %5.2f JND  %s\n", jndKey(it.param), d, it.a, jndUnit(it.param), d, it.b,
                            jndUnit(it.param), d + 1, it.jnd, it.n, jndWord(it.n));
                worst = std::max(worst, it.n);
            }
        }
        std::printf("\nDifferenza piu' grande: %.2f JND (%s)\n", worst, jndWord(worst));
        return 0;
    }
    SweepParams p;
    std::string mode = "external", out;
    int mics = 2;
    for (int i = 3; i < argc; ++i) {
        std::string a = argv[i];
        auto val = [&](double& v) { if (i + 1 < argc) v = std::atof(argv[++i]); };
        double d = 0;
        if (a == "--T") val(p.T);
        else if (a == "--gap") val(p.gap);
        else if (a == "--preroll") val(p.preroll);
        else if (a == "--level") val(p.levelDb);
        else if (a == "--f1") val(p.f1);
        else if (a == "--f2") val(p.f2);
        else if (a == "--fs") val(p.fs);
        else if (a == "--reps") { val(d); p.reps = std::max(1, int(d)); }
        else if (a == "--sources") { val(d); p.sources = std::max(1, int(d)); }
        else if (a == "--mics") { val(d); mics = std::max(1, int(d)); }
        else if (a == "--external" || a == "--same" || a == "--impulses" || a == "--ir") mode = a.substr(2);
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else { std::fprintf(stderr, "opzione sconosciuta: %s\n", a.c_str()); return 1; }
    }
    std::string err;
    if (cmd == "sweep") {
        WavData w;
        w.sampleRate = p.fs;
        for (int s = 0; s < p.sources; ++s) w.ch.push_back(makeTestSignal(p, s));
        if (!writeWav(path, w, 24, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        std::printf("%s: %.1f s, %d tracce, sweep %.2f s da %.0f a %.0f Hz, %d ripetizioni\n", path.c_str(), double(p.totalLen()) / p.fs, p.sources,
                    double(p.sweepLen()) / p.fs, p.f1, p.f2eff(), p.reps);
        return 0;
    }
    if (cmd == "analyze") {
        WavData w;
        if (!readWav(path, w, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        p.fs = w.sampleRate;
        MeasureResult r;
        double ppm = 0;
        if (mode == "impulses") r = analyzeImpulses(w.ch, w.sampleRate, MeasureOptions());
        else if (mode == "ir") r = analyzeIr(w.ch, w.sampleRate);
        else if (mode == "same") r = analyzeRecording(w.ch, p);
        else r = analyzeExternal(w.ch, p, MeasureOptions(), &ppm);
        printResult(r);
        if (!out.empty()) {
            if (!saveMeasurement(out, r, nullptr, "{\"source\":\"" + path + "\"}", err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
            std::printf("Salvata in %s\n", out.c_str());
        }
        return r.verdict == 3 ? 2 : 0;
    }
    if (cmd == "simulate") {
        std::vector<std::vector<float>> rec(size_t(mics), std::vector<float>(p.totalLen(), 0.0f));
        for (int s = 0; s < p.sources; ++s) {
            auto sig = makeTestSignal(p, s);
            for (int m = 0; m < mics; ++m) {
                auto y = convolve(sig, demoRoom(p.fs, unsigned(100 + 10 * s + m), 12.0 + 2.5 * m + 4.0 * s, 8.0));
                for (size_t i = 0; i < rec[size_t(m)].size(); ++i) rec[size_t(m)][i] += 0.25f * y[i];
            }
        }
        unsigned seed = 1;
        for (auto& c : rec)
            for (auto& v : c) { seed = seed * 1664525u + 1013904223u; v += float(1e-4 * ((seed >> 8) / 8388608.0 - 1.0)); }
        MeasureResult r = analyzeRecording(rec, p);
        printResult(r);
        if (!saveMeasurement(path, r, &rec, "{\"simulated\":true}", err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        std::printf("Salvata in %s\n", path.c_str());
        return 0;
    }
    usage();
    return 1;
}
