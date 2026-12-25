// FCP NAVATA - prove della 1.1: IR Level (Auto, Place, As Measured), canali dei file a 4, IR Parts (diretto, prime
// riflessioni, coda), Ambi Reflections, valori predefiniti uguali alla 1.0.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "navata/Acoustics.h"
#include "navata/Library.h"
#include "navata/Reverb.h"
#include "navata/Wav.h"

using namespace navata;
namespace fs = std::filesystem;
using Set = std::vector<std::vector<float>>;

static int fails = 0, passes = 0;
static void check(bool ok, const std::string& what) { std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what.c_str()); (ok ? passes : fails)++; }
static std::string f2(double v) { char b[64]; std::snprintf(b, sizeof b, "%.4g", v); return b; }
static const double kFs = 48000;

static Set impulse(RevParams p, const Layout& lay, double sec, const IrData* ir) {
    p[rMix] = 100; p[rPreDelay] = 0;
    Set ch(size_t(lay.channels), std::vector<float>(size_t(sec * kFs), 0.f));
    for (int f : lay.feeds) ch[size_t(f)][0] = 1.f;
    renderReverb(ch, kFs, p, lay, ir, 256);
    return ch;
}
static double energy(const std::vector<float>& h, double a = 0, double b = 1e9) {
    double s = 0; for (size_t i = size_t(a * kFs); i < std::min(double(h.size()), b * kFs); ++i) s += double(h[i]) * h[i]; return s; }
static double db(double e) { return 10 * std::log10(std::max(1e-30, e)); }
static double errDb(const std::vector<float>& a, const std::vector<float>& b) {
    double e = 0, s = 0;
    for (size_t i = 0; i < b.size(); ++i) { const double x = i < a.size() ? a[i] : 0; e += (x - b[i]) * (x - b[i]); s += double(b[i]) * b[i]; }
    return 10 * std::log10(std::max(1e-30, e) / std::max(1e-30, s));
}
// risposta sintetica: silenzio, diretto, sei riflessioni, coda di rumore (T60 1 s)
static std::vector<float> room(double delayMs, double gain, unsigned seed, double sec = 1.5) {
    std::vector<float> h(size_t(sec * kFs), 0.f);
    std::mt19937 rng(seed); std::normal_distribution<double> g(0, 1);
    const size_t d = size_t(delayMs * kFs / 1000);
    h[d] = float(gain);
    for (int k = 1; k <= 6; ++k) h[d + size_t((6.0 + 7.3 * k + (seed % 3)) * kFs / 1000)] += float(gain * 0.5 * std::pow(0.85, k));
    for (size_t i = d + size_t(0.06 * kFs); i < h.size(); ++i) h[i] += float(gain * 0.03 * g(rng) * std::exp(-6.9 * double(i - d) / kFs));
    return h;
}
static std::string write(const fs::path& p, const Set& ch) {
    WavData w; w.sampleRate = kFs; w.ch = ch; std::string e;
    fs::create_directories(p.parent_path());
    if (!writeWav(p.u8string(), w, 32, e)) std::printf("scrittura: %s\n", e.c_str());
    return p.u8string();
}

int main(int argc, char** argv) {
    const fs::path tmp = argc > 1 ? fs::path(argv[1]) : fs::path("build/irtest");
    std::error_code ec; fs::remove_all(tmp, ec);
    const Layout st = layoutFor(2);
    std::string e;

    std::printf("IR Level\n");
    {
        const double gains[3] = {0.5, 0.25, 0.125}, dly[3] = {10, 20, 34};
        std::vector<std::shared_ptr<IrData>> irs;
        Set files[3];
        for (int k = 0; k < 3; ++k) { files[k] = {room(dly[k], gains[k], 5), room(dly[k] + 0.4, gains[k], 6)}; write(tmp / "chiesa" / ("pos" + std::to_string(k) + ".wav"), files[k]); }
        for (int k = 0; k < 3; ++k) irs.push_back(loadIr((tmp / "chiesa" / ("pos" + std::to_string(k) + ".wav")).u8string(), e));
        RevParams p; p[rEngine] = kIr;
        double lA[3], lP[3], onP[3];
        for (int k = 0; k < 3; ++k) lA[k] = db(energy(impulse(p, st, 2, irs[size_t(k)].get())[0]));
        check(std::fabs(lA[0] - lA[2]) < 0.3, "Auto: posizioni allo stesso volume, come nella 1.0 (" + f2(lA[0] - lA[2]) + " dB fra la prima e la terza)");
        p[rIrLevel] = lvPlace;
        for (int k = 0; k < 3; ++k) { findPlace(*irs[size_t(k)]); auto h = impulse(p, st, 2, irs[size_t(k)].get()); lP[k] = db(energy(h[0])); onP[k] = 1000.0 * double(onsetIndex(h[0])) / kFs; }
        check(irs[0]->place.count == 3, "Place: trova le tre posizioni della cartella");
        check(std::fabs(lP[0] - lP[1] - 6.02) < 0.1 && std::fabs(lP[0] - lP[2] - 12.04) < 0.1, "Place: differenze di livello conservate (" + f2(lP[0] - lP[1]) + " e " + f2(lP[0] - lP[2]) + " dB, vere 6.02 e 12.04)");
        check(std::fabs(onP[1] - onP[0] - 10) < 0.05 && std::fabs(onP[2] - onP[0] - 24) < 0.05, "Place: differenze di arrivo conservate (" + f2(onP[1] - onP[0]) + " e " + f2(onP[2] - onP[0]) + " ms, vere 10 e 24)");
        check(std::fabs(lP[0] - lA[0]) < 0.3, "Place: la posizione piu' forte suona come in Auto (" + f2(lP[0] - lA[0]) + " dB)");
        check(std::fabs(irs[2]->place.ownDb + 12.04) < 0.1, "Place: livello della posizione riportato (" + f2(irs[2]->place.ownDb) + " dB)");
        // progetto riaperto con un file in piu' (piu' forte): il livello salvato non cambia
        write(tmp / "chiesa" / "pos9.wav", {room(2, 0.9, 5), room(2, 0.9, 6)});
        auto again = loadIr((tmp / "chiesa" / "pos0.wav").u8string(), e);
        findPlace(*again, &irs[0]->place);
        check(errDb(impulse(p, st, 2, again.get())[0], impulse(p, st, 2, irs[0].get())[0]) < -140, "Place: il livello salvato nel progetto resta, anche se si aggiunge un file alla cartella");
        p[rIrLevel] = lvMeasured;
        for (int k = 0; k < 3; k += 2) {
            auto h = impulse(p, st, 2, irs[size_t(k)].get());
            const double r = std::max(errDb(h[0], files[k][0]), errDb(h[1], files[k][1]));
            check(r < -100, "As Measured: esce la IR esatta, tempo e livello (posizione " + std::to_string(k) + ", scarto " + f2(r) + " dB)");
        }
        p[rIrSize] = 100; p[rIrDecay] = 0.7;
        auto h = impulse(p, st, 2, irs[1].get());
        check(std::fabs(1000.0 * double(onsetIndex(h[0])) / kFs - 20) < 0.05, "As Measured con Decay 0.7: il diretto resta a 20 ms");
    }
    std::printf("IR Level con le misure dell'app (report.json)\n");
    {
        // l'app taglia fino a 1 ms prima del diretto e porta ogni file allo stesso picco: qui si deve annullare
        const double gain[2] = {0.5, 0.125}, dly[2] = {12, 30};
        std::vector<std::shared_ptr<IrData>> irs;
        for (int k = 0; k < 2; ++k) {
            auto h = room(dly[k], gain[k], 5);
            h.erase(h.begin(), h.begin() + long((dly[k] - 1) * kFs / 1000));
            const double nrm = 0.5 / gain[k];
            for (auto& x : h) x = float(x * nrm);
            const fs::path d = tmp / "misure" / "Chiesa" / ("P" + std::to_string(k));
            write(d / "ir.wav", {h});
            std::ofstream(d / "report.json") << "{\"sources\":1,\"mics\":1,\"normGainDb\":" << 20 * std::log10(nrm) << ",\"timeRef\":true,\"pairs\":[{\"delayMs\":" << dly[k] << "}]}";
        }
        RevParams p; p[rEngine] = kIr; p[rIrLevel] = lvPlace;
        double l[2], on[2];
        for (int k = 0; k < 2; ++k) {
            irs.push_back(loadIr((tmp / "misure" / "Chiesa" / ("P" + std::to_string(k)) / "ir.wav").u8string(), e));
            findPlace(*irs.back());
            auto h = impulse(p, st, 2, irs.back().get()); l[k] = db(energy(h[0])); on[k] = 1000.0 * double(onsetIndex(h[0])) / kFs;
        }
        check(irs[0]->place.count == 2 && std::fabs(l[0] - l[1] - 12.04) < 0.15, "il guadagno per file si annulla: " + f2(l[0] - l[1]) + " dB (vero 12.04)");
        check(std::fabs(on[1] - on[0] - 18) < 0.1, "l'arrivo tolto dal file si rimette: " + f2(on[1] - on[0]) + " ms (vero 18)");
    }
    std::printf("canali dei file a 4\n");
    {
        Set q; for (int k = 0; k < 4; ++k) q.push_back(room(1, 0.1 * (k + 1), 5));
        const std::string plain = write(tmp / "quattro" / "stanza.wav", q), named = write(tmp / "quattro" / "stanza_ambix.wav", q);
        auto a = loadIr(plain, e), n = loadIr(named, e);
        check(a->sources == 2 && a->mics == 2 && a->routing == "ts" && !a->routingChosen, "auto, nome qualsiasi: true stereo, come nella 1.0");
        check(n->sources == 1 && n->mics == 4 && n->routing == "ambix", "auto, nome con ambix: Ambisonics, come nella 1.0");
        auto ts = loadIr(named, e, "ts"), qd = loadIr(plain, e, "quad"), fu = loadIr(plain, e, "fuma"), ax = loadIr(plain, e, "ambix");
        check(ts->sources == 2 && ts->routing == "ts" && ts->routingChosen, "scelta True Stereo: vince sul nome");
        check(qd->sources == 1 && qd->mics == 4 && errDb(qd->ch[3], q[3]) < -120, "Quad: quattro microfoni nell'ordine del file");
        std::vector<float> w = q[0]; for (auto& x : w) x *= 1.41421356f;
        check(errDb(fu->ch[0], w) < -120 && errDb(fu->ch[1], q[2]) < -120 && errDb(fu->ch[2], q[3]) < -120 && errDb(fu->ch[3], q[1]) < -120, "FuMa: W +3 dB, X Y Z -> Y Z X (AmbiX)");
        // sorgente a sinistra in B-format: dal lato sinistro deve uscire piu' forte
        Set b; const auto r = room(1, 0.4, 5); double Y[16]; ambiGains(std::cos(M_PI / 4), std::sin(M_PI / 4), 0, Y);
        for (int k = 0; k < 4; ++k) { b.push_back(r); for (auto& x : b.back()) x = float(x * Y[k]); }
        auto lf = loadIr(write(tmp / "quattro" / "sinistra.wav", b), e, "ambix");
        RevParams p; p[rEngine] = kIr;
        auto h = impulse(p, st, 2, lf.get());
        check(db(energy(h[0])) - db(energy(h[1])) > 3, "AmbiX dichiarato su stereo: decodifica, la sorgente a sinistra resta a sinistra (" + f2(db(energy(h[0])) - db(energy(h[1]))) + " dB)");
        auto h4 = impulse(p, layoutFromKey("ambi1", 4), 2, lf.get());
        check(std::fabs(db(energy(h4[1])) - db(energy(h4[3]))) < 0.1 && energy(h4[2]) < energy(h4[0]) * 1e-6, "AmbiX su Ambisonics: Y e X uguali (45 gradi), Z a zero");
    }
    std::printf("IR Parts\n");
    {
        auto ir = loadIr(write(tmp / "parti" / "sala.wav", {room(5, 0.5, 5), room(5, 0.5, 6)}), e);
        check(ir->mixMs > 40 && ir->mixMs < 110, "passaggio stimato fra riflessioni e coda: " + f2(ir->mixMs) + " ms (coda diffusa da 60)");
        RevParams p; p[rEngine] = kIr;
        const auto base = impulse(p, st, 2, ir.get());
        p[rIrParts] = 1;
        check(errDb(impulse(p, st, 2, ir.get())[0], base[0]) < -120, "Split con tutto a 0: uguale a Classic (la somma delle parti e' la IR)");
        p[rIrDirect] = -60;
        auto h = impulse(p, st, 2, ir.get());
        check(std::min(onsetIndex(h[0]), onsetIndex(h[1])) == size_t(0.0005 * kFs) && std::labs(long(onsetIndex(h[0])) - long(onsetIndex(h[1])) - long(0.002 * kFs)) <= 1 && energy(h[0]) < 0.75 * energy(base[0]) && energy(h[0]) > 0.05 * energy(base[0]), "Direct spento: resta il resto, riallineato sulla prima riflessione (" + f2(db(energy(h[0])) - db(energy(base[0]))) + " dB)");
        p[rIrDirect] = 0; p[rIrTailDelay] = 100;
        h = impulse(p, st, 2.5, ir.get());
        std::vector<float> a(base[0].begin(), base[0].begin() + long(0.04 * kFs)), b(h[0].begin(), h[0].begin() + long(0.04 * kFs));
        check(errDb(b, a) < -100, "Tail Delay: diretto e prime riflessioni al loro posto");
        a.assign(base[0].begin() + long(0.3 * kFs), base[0].begin() + long(0.5 * kFs)); b.assign(h[0].begin() + long(0.4 * kFs), h[0].begin() + long(0.6 * kFs));
        check(errDb(b, a) < -100, "Tail Delay 100 ms: la coda arriva esattamente 100 ms dopo");
        p[rIrTailDelay] = 0; p[rLate] = -60;
        h = impulse(p, st, 2, ir.get());
        check(energy(h[0], 0.2) < 1e-9 && energy(h[0], 0, 0.04) > 0, "Late spento: finisce al passaggio");
        const IrMarks m0 = irMarks(p, *ir); p[rIrSplit] = 50; const IrMarks m1 = irMarks(p, *ir);
        check(std::fabs(m1.split - m0.split - 50) < 1e-6, "IR Split sposta il passaggio (" + f2(m0.split) + " -> " + f2(m1.split) + " ms)");
        p[rIrLevel] = lvMeasured; p[rIrSplit] = 0; p[rLate] = 0;
        check(errDb(impulse(p, st, 2, ir.get())[0], ir->ch[0]) < -100, "As Measured + Split a 0: ancora la IR esatta");
    }
    std::printf("Ambi Reflections\n");
    {
        double worst = 0;
        for (int k = 0; k < 50; ++k) { double a = k * 0.7, z = std::cos(k * 0.31), r = std::sqrt(1 - z * z), Y[16]; ambiGains(r * std::cos(a), r * std::sin(a), z, Y);
            int i = 0; for (int l = 0; l < 4; ++l) { double s = 0; for (int m = 0; m < 2 * l + 1; ++m, ++i) s += Y[i] * Y[i]; worst = std::max(worst, std::fabs(s - 1)); } }
        check(worst < 1e-9, "armoniche SN3D: energia 1 per ogni ordine in ogni direzione");
        for (const char* key : {"ambi1", "ambi3"}) {
            const Layout am = layoutFromKey(key, key[4] == '1' ? 4 : 16);
            RevParams p; p[rEngine] = kAlgo; p[rType] = tRoom; p[rLate] = -60; p[rDiffusion] = 0; p[rChorus] = 0;
            const auto d0 = impulse(p, am, 0.4, nullptr);
            p[rErDir] = 1;
            const auto d1 = impulse(p, am, 0.4, nullptr);
            // direzionali: ogni istante forte ha |X|2+|Y|2+|Z|2 = |W|2 (un'onda piana); diffuse: no
            auto plane = [&](const Set& h) { double num = 0, den = 0; for (size_t i = 0; i < h[0].size(); ++i) { const double w = double(h[0][i]) * h[0][i], v = double(h[1][i]) * h[1][i] + double(h[2][i]) * h[2][i] + double(h[3][i]) * h[3][i]; num += std::fabs(v - w); den += w; } return num / std::max(1e-30, den); };
            check(plane(d1) < 0.35 && plane(d0) > 2 * plane(d1), std::string(key) + ": ogni riflessione e' un'onda piana con una direzione (scarto " + f2(plane(d1)) + ", diffuse " + f2(plane(d0)) + ")");
            check(std::fabs(db(energy(d1[0])) - db(energy(d0[0]))) < 3, std::string(key) + ": stesso livello (" + f2(db(energy(d1[0])) - db(energy(d0[0]))) + " dB su W)");
        }
        RevParams p; p[rEngine] = kAlgo; p[rErDir] = 1; const auto s1 = impulse(p, st, 1, nullptr); p[rErDir] = 0;
        check(impulse(p, st, 1, nullptr)[0] == s1[0], "su stereo non cambia niente");
        auto a = loadIr("navata:chapel", e, "auto", true), s = loadIr("navata:chapel", e);
        check(a && a->ambisonic && a->ch.size() == 16 && libraryIsRoom("navata:chapel"), "stanza della libreria in Ambisonics di 3o ordine: 16 canali");
        check(std::fabs(a->rt / s->rt - 1) < 0.1, "stesso tempo di riverbero (" + f2(a->rt) + " s contro " + f2(s->rt) + ")");
        double lateW = energy(a->ch[0], 0.5), late1 = energy(a->ch[1], 0.5) + energy(a->ch[2], 0.5) + energy(a->ch[3], 0.5);
        check(std::fabs(db(late1) - db(lateW)) < 0.7, "coda diffusa: energia del 1o ordine uguale a W (" + f2(db(late1) - db(lateW)) + " dB)");
        const size_t on = onsetIndex(a->ch[0]);
        check(a->ch[3][on] > 0.8f * a->ch[0][on] && std::fabs(a->ch[1][on]) < 0.1f * a->ch[0][on], "diretto davanti: X uguale a W, Y a zero");
    }
    std::printf("\n%d ok, %d falliti\n", passes, fails);
    return fails ? 1 : 0;
}
