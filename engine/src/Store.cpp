// FCP NAVATA - salvataggio delle misure e stanza simulata.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Store.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>

#include "navata/Wav.h"

namespace navata {

std::string oneLine(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\n') {
            while (i + 1 < s.size() && s[i + 1] == ' ') ++i;
            continue;
        }
        o += s[i];
    }
    return o;
}

static bool writeSet(const std::string& path, const std::vector<std::vector<float>>& ch, double fs, int bits, std::string& err) {
    WavData w;
    w.sampleRate = fs;
    w.ch = ch;
    size_t n = 0;
    for (const auto& c : w.ch) n = std::max(n, c.size());
    for (auto& c : w.ch) c.resize(n, 0.0f);
    return writeWav(path, w, bits, err);
}

bool saveMeasurement(const std::string& dir, const MeasureResult& r, const std::vector<std::vector<float>>* rec,
                     const std::string& infoJson, std::string& err) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) { err = "cannot create folder: " + dir; return false; }
    const double fs = r.params.fs;
    if (!r.irClean.empty() && !writeSet(dir + "/ir.wav", r.irClean, fs, 32, err)) return false;
    if (!r.irRaw.empty() && !writeSet(dir + "/ir-grezza.wav", r.irRaw, fs, 32, err)) return false;
    if (rec && !rec->empty() && !writeSet(dir + "/registrazione.wav", *rec, fs, 32, err)) return false;
    std::string js = resultJson(r);
    if (!infoJson.empty()) {
        size_t z = js.rfind('}');
        if (z != std::string::npos) js = js.substr(0, z) + ",\n  \"info\": " + infoJson + "\n}";
    }
    std::ofstream f(dir + "/report.json", std::ios::binary);
    if (!f) { err = "cannot write report.json"; return false; }
    f << js << "\n";
    return bool(f);
}

std::vector<float> demoRoom(double fs, unsigned seed, double directMs, double lengthSec) {
    static const double rt[kBands] = {6.0, 6.0, 5.6, 5.2, 4.8, 4.4, 3.8, 2.8, 1.8, 1.0};
    std::mt19937 rng(seed);
    std::normal_distribution<double> g(0, 1);
    const size_t n = size_t(lengthSec * fs);
    std::vector<float> noise(n);
    for (auto& v : noise) v = float(g(rng));
    auto bands = octaveSplit(noise, fs);
    std::vector<float> h(n, 0.0f);
    const size_t d = size_t(directMs * 1e-3 * fs), tail0 = d + size_t(0.015 * fs);
    for (int b = 0; b < kBands; ++b)
        for (size_t i = tail0; i < n; ++i) {
            double t = double(i - tail0) / fs;
            h[i] += float(0.02 * std::min(1.0, t / 0.03) * bands[b][i] * std::exp(-6.907755 * t / rt[b]));
        }
    if (d < n) h[d] += 1.0f;
    const double refl[][2] = {{7, 0.5}, {13, -0.35}, {21, 0.3}, {34, 0.25}};
    for (const auto& r : refl) {
        size_t k = d + size_t(r[0] * 1e-3 * fs);
        if (k < n) h[k] += float(r[1]);
    }
    return h;
}

}  // namespace navata
