// FCP NAVATA - prove del nucleo del plugin: ordine dei canali per ogni formato (andata e ritorno esatti,
// FuMa con le sue normalizzazioni), evento layout con nomi e sequenze, dati di NAVATA SCOPE a 16 canali.
// Da lanciare con FCP_NAVATA_DIR e FCP_NAVATA_DOCS in una cartella temporanea (make plugin-test lo fa da solo):
// nessuna email salvata, quindi niente rete e audio in bypass, che per queste prove basta.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../plugin/core/NavataCore.h"

using namespace navata;

static int fails = 0, passes = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    (ok ? passes : fails)++;
}

// un blocco di rumore diverso per ogni canale del bus; ritorna lo scarto massimo uscita - ingresso
static double roundTrip(NavataCore& core, int nch) {
    const int n = 256;
    std::vector<std::vector<float>> in(static_cast<size_t>(nch), std::vector<float>(n)), out(static_cast<size_t>(nch), std::vector<float>(n));
    unsigned seed = 7;
    for (auto& ch : in) for (float& x : ch) { seed = seed * 1664525u + 1013904223u; x = float(int(seed >> 9) % 2001 - 1000) / 4000.f; }
    std::vector<const float*> pi;
    std::vector<float*> po;
    for (int c = 0; c < nch; ++c) { pi.push_back(in[size_t(c)].data()); po.push_back(out[size_t(c)].data()); }
    double err = 0;
    for (int b = 0; b < 4; ++b) {
        core.process(pi.data(), po.data(), nch, n);
        for (int c = 0; c < nch; ++c) for (int i = 0; i < n; ++i) err = std::max(err, double(std::fabs(out[size_t(c)][size_t(i)] - in[size_t(c)][size_t(i)])));
    }
    return err;
}

// Render offline: lo stato arriva dopo prepare(), il motore lavora in un altro thread, eppure il primo campione deve essere
// gia' quello giusto e ogni render uguale all'altro (difetto della 1.0: primi 0,1-0,5 s diversi).
static std::vector<float> offlineRender(const std::string& state, bool stateFirst, int nBlocks, int block) {
    NavataCore core("VST3");
    core.setOffline(true);
    if (stateFirst) core.loadState(state);
    core.prepare(48000, block, 2);
    if (!stateFirst) core.loadState(state);
    std::vector<float> out;
    unsigned seed = 3;
    for (int b = 0; b < nBlocks; ++b) {
        std::vector<float> l(size_t(block), 0.f), r(size_t(block), 0.f), ol(l), orr(r);
        for (int i = 0; i < block; ++i) { seed = seed * 1664525u + 1013904223u; l[size_t(i)] = b * block + i < 24000 ? float(int(seed >> 9) % 2001 - 1000) / 4000.f : 0.f; r[size_t(i)] = -0.5f * l[size_t(i)]; }
        const float* pi[2] = {l.data(), r.data()};
        float* po[2] = {ol.data(), orr.data()};
        core.process(pi, po, 2, block);
        out.insert(out.end(), ol.begin(), ol.end());
        out.insert(out.end(), orr.begin(), orr.end());
    }
    return out;
}
static void testOffline() {
    const char* states[] = {
        "{\"product\":\"navata\",\"params\":{\"engine\":1,\"mix\":100},\"ir\":{\"path\":\"navata:chapel\"}}",
        "{\"product\":\"navata\",\"params\":{\"engine\":2,\"mix\":60,\"decay\":3},\"ir\":{\"path\":\"navata:cathedral\"}}",
        "{\"product\":\"navata\",\"params\":{\"engine\":0,\"type\":7,\"mix\":100}}",
        "{\"product\":\"navata\",\"params\":{\"engine\":1,\"mix\":100,\"irLevel\":2,\"irParts\":1,\"irTailDelay\":40},\"ir\":{\"path\":\"navata:crypt\"}}"};
    const char* names[] = {"offline IR: inizio esatto e sempre uguale", "offline HYBRID: la stanza c'e' dall'inizio, resa sempre uguale", "offline Non-Lin: inizio esatto e sempre uguale", "offline IR As Measured + Split: inizio esatto e sempre uguale"};
    for (int k = 0; k < 4; ++k) {
        const auto a = offlineRender(states[k], false, 60, 512), b = offlineRender(states[k], true, 60, 512), c = offlineRender(states[k], false, 60, 512);
        double e = 0; for (float x : a) e += double(x) * x;
        if (k == 1) {   // HYBRID: ripetibile; con lo stato prima cambia solo la fase del Chorus dell'algoritmo, come nella 1.0
            double ea = 0, eb = 0; for (size_t i = 0; i < 24576; ++i) { ea += double(a[i]) * a[i]; eb += double(b[i]) * b[i]; }
            check(a == c && std::fabs(10 * std::log10(ea / eb)) < 1.0, names[k]);
        } else check(a == b && a == c && e > 1e-3, names[k]);
    }
    // stato 1.1 salvato e riaperto: scelte nuove conservate; stato 1.0: valori predefiniti
    NavataCore x("AU"); x.loadState(states[3]);
    NavataCore y("AU"); y.loadState(x.saveState());
    check(y.param(rIrLevel) == 2 && y.param(rIrParts) == 1 && y.param(rIrTailDelay) == 40, "stato 1.1: IR Level, Parts e Tail Delay si riaprono");
    x.loadState(states[0]);
    check(x.param(rIrLevel) == 0 && x.param(rIrParts) == 0 && x.param(rErDir) == 0 && x.param(rIrDirect) == 0, "stato 1.0 dopo uno della 1.1: le scelte nuove tornano spente");
}

int main() {
    // un account finto, solo per queste prove (cartella temporanea, rete chiusa): senza, l'audio resta in bypass
    if (const char* d = std::getenv("FCP_NAVATA_DIR")) {
        const std::string f = std::string(d) + "/account.json";
        std::filesystem::create_directories(d);
        std::ofstream(f) << "{\"email\":\"prova@example.com\",\"device\":\"abcdefgh\",\"registered\":true}";
        testOffline();
        std::filesystem::remove(f);
    }
    // 1. andata e ritorno: con lo stesso ordine in ingresso e in uscita il bypass deve restituire l'ingresso
    struct Case { const char* fmt; int nch; const char* order; };
    const Case cases[] = {{"stereo", 2, "rl"}, {"quad", 4, "quadring"}, {"5.1", 6, "film"}, {"7.1", 8, "aac"}, {"7.1.4", 12, "dts"},
                          {"octo", 8, "octcw"}, {"octo", 8, "octccw"}, {"ambi1", 4, "fuma"}, {"ambi2", 9, "n3d"}, {"ambi3", 16, "fuma"},
                          {"discrete", 10, "rev"}};
    for (const Case& cs : cases) {
        NavataCore core("AU");
        core.loadState(std::string("{\"params\":{\"mix\":0},\"format\":\"") + cs.fmt + "\",\"inOrder\":\"" + cs.order + "\",\"outOrder\":\"" + cs.order + "\"}");
        core.prepare(48000, 256, cs.nch);
        core.waitIdle(5);
        char what[160];
        std::snprintf(what, sizeof what, "%s %s: andata e ritorno esatti", cs.fmt, cs.order);
        check(roundTrip(core, cs.nch) < 1e-6, what);
    }

    // 2. FuMa davvero diverso da AmbiX: X in FuMa (canale 2 del bus) deve uscire come X in AmbiX (canale 4), W con +3 dB
    {
        NavataCore core("AU");
        core.loadState("{\"params\":{\"mix\":0},\"format\":\"ambi1\",\"inOrder\":\"fuma\",\"outOrder\":\"ambix\"}");
        core.prepare(48000, 64, 4);
        core.waitIdle(5);
        std::vector<std::vector<float>> in(4, std::vector<float>(64, 0.f)), out(4, std::vector<float>(64, 0.f));
        for (int i = 0; i < 64; ++i) { in[0][size_t(i)] = 0.25f; in[1][size_t(i)] = 0.5f; }
        const float* pi[4] = {in[0].data(), in[1].data(), in[2].data(), in[3].data()};
        float* po[4] = {out[0].data(), out[1].data(), out[2].data(), out[3].data()};
        core.process(pi, po, 4, 64);
        check(std::fabs(out[3][10] - 0.5f) < 1e-6 && std::fabs(out[1][10]) < 1e-6, "FuMa -> AmbiX: X dal canale 2 al canale 4");
        check(std::fabs(out[0][10] - 0.25f * std::sqrt(2.f)) < 1e-5, "FuMa -> AmbiX: W +3 dB");
    }

    // 3. eventi: layout con nomi e sequenze, scope a 16 canali con tutti i campi
    {
        NavataCore core("AU");
        core.loadState("{\"params\":{\"mix\":0},\"format\":\"ambi3\",\"inOrder\":\"fuma\",\"outOrder\":\"fuma\"}");
        core.prepare(48000, 512, 16);
        core.waitIdle(5);
        std::mutex m;
        std::vector<std::string> evs;
        core.attachUi([&](const std::string& s) { std::lock_guard<std::mutex> g(m); evs.push_back(s); });
        std::vector<std::vector<float>> buf(16, std::vector<float>(512, 0.f));
        std::vector<float*> p;
        for (auto& b : buf) p.push_back(b.data());
        for (int k = 0; k < 60; ++k) {
            for (int c = 0; c < 16; ++c) for (int i = 0; i < 512; ++i) buf[size_t(c)][size_t(i)] = 0.1f * std::sin(0.01f * float(i + k * 512) * float(c + 1));
            core.process(p.data(), p.data(), 16, 512);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        core.detachUi();
        std::string layout, scope;
        {
            std::lock_guard<std::mutex> g(m);
            for (const auto& s : evs) {
                if (s.find("\"type\":\"layout\"") != std::string::npos) layout = s;
                if (s.find("\"type\":\"scope\"") != std::string::npos && scope.empty()) scope = s;
            }
        }
        check(layout.find("\"names\":[\"W\",\"Y\",\"Z\",\"X\"") != std::string::npos, "layout: nomi dei canali in ordine ACN");
        check(layout.find("\"inOrder\":\"fuma\"") != std::string::npos, "layout: ordine FuMa riconosciuto");
        check(layout.find("\"seq\":\"W X Y Z R S T U V K L M N O P Q\"") != std::string::npos, "layout: sequenza FuMa sul bus");
        check(layout.find("\"inMap\":[0,2,3,1,8,6,4,5,7,15,13,11,9,10,12,14]") != std::string::npos, "layout: mappa ACN -> FuMa");
        check(!scope.empty() && scope.find("\"n\":16") != std::string::npos && scope.find("\"rows\":160") != std::string::npos, "scope: 16 canali, 160 righe");
        check(scope.find("\"s\":\"") != std::string::npos && scope.find("\"c\":\"") != std::string::npos && scope.find("\"g\":\"") != std::string::npos,
              "scope: spettri, covarianza e goniometro");
    }

    // 4. format sconosciuto per quel formato: si usa il primo della famiglia, nessun crash
    {
        NavataCore core("VST3");
        core.loadState("{\"params\":{\"mix\":0},\"format\":\"5.1\",\"inOrder\":\"fuma\",\"outOrder\":\"octcw\"}");
        core.prepare(44100, 128, 6);
        core.waitIdle(5);
        check(roundTrip(core, 6) < 1e-6, "ordini di un'altra famiglia: SMPTE, andata e ritorno esatti");
    }

    std::printf("\n%d ok, %d errori\n", passes, fails);
    return fails ? 1 : 0;
}
