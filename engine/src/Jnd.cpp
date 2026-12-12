// FCP NAVATA - JND dei parametri delle stanze (vedi Jnd.h e docs/JND.md).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Jnd.h"

#include <algorithm>
#include <cmath>

namespace navata {

const char* jndKey(int p) {
    static const char* k[kJndParams] = {"edt", "t", "tLow", "tHigh", "t8k", "c50", "c80", "d50", "ts", "drr"};
    return p >= 0 && p < kJndParams ? k[p] : "";
}
const char* jndUnit(int p) {
    static const char* u[kJndParams] = {"s", "s", "s", "s", "s", "dB", "dB", "%", "ms", "dB"};
    return p >= 0 && p < kJndParams ? u[p] : "";
}

namespace {
// media dei valori misurabili di un parametro in un gruppo di bande
template <class F>
bool bandMean(const std::vector<Params>& bands, int b0, int b1, F get, double& out) {
    double s = 0;
    int n = 0;
    for (int b = b0; b <= b1 && b < int(bands.size()); ++b) {
        double v;
        if (get(bands[size_t(b)], v)) { s += v; ++n; }
    }
    if (!n) return false;
    out = s / n;
    return true;
}
bool rtOf(const Params& q, double& v) {
    if (q.t30Valid && q.t30 > 0) { v = q.t30; return true; }
    if (q.t20Valid && q.t20 > 0) { v = q.t20; return true; }
    return false;
}
}  // namespace

Single singleNumbers(const std::vector<Params>& bands, double drrDb, bool drrOk) {
    Single s;
    // 500 Hz e 1 kHz sono le bande 4 e 5 (vedi bandCenter)
    s.ok[jEdt] = bandMean(bands, 4, 5, [](const Params& q, double& v) { v = q.edt; return q.edtValid && q.edt > 0; }, s.v[jEdt]);
    s.ok[jT] = bandMean(bands, 4, 5, rtOf, s.v[jT]);
    s.ok[jTLow] = bandMean(bands, 2, 3, rtOf, s.v[jTLow]);
    s.ok[jTHigh] = bandMean(bands, 6, 7, rtOf, s.v[jTHigh]);
    s.ok[jT8k] = bandMean(bands, 8, 8, rtOf, s.v[jT8k]);
    s.ok[jC50] = bandMean(bands, 4, 5, [](const Params& q, double& v) { v = q.c50; return q.ok; }, s.v[jC50]);
    s.ok[jC80] = bandMean(bands, 4, 5, [](const Params& q, double& v) { v = q.c80; return q.ok; }, s.v[jC80]);
    s.ok[jD50] = bandMean(bands, 4, 5, [](const Params& q, double& v) { v = q.d50; return q.ok; }, s.v[jD50]);
    s.ok[jTs] = bandMean(bands, 4, 5, [](const Params& q, double& v) { v = q.ts; return q.ok; }, s.v[jTs]);
    s.v[jDrr] = drrDb;
    s.ok[jDrr] = drrOk && std::isfinite(drrDb);
    return s;
}

double directToReverberant(const std::vector<float>& h, size_t t0, double fs) {
    if (h.empty() || t0 >= h.size()) return 0;
    // picco del suono diretto: il massimo nei primi 5 ms dall'inizio
    const size_t look = std::min(h.size(), t0 + size_t(0.005 * fs) + 1);
    size_t pk = t0;
    for (size_t i = t0; i < look; ++i) if (std::fabs(h[i]) > std::fabs(h[pk])) pk = i;
    const size_t w = size_t(0.0025 * fs);
    const size_t a = pk > w ? pk - w : 0, z = std::min(h.size(), pk + w + 1);
    double d = 0, r = 0;
    for (size_t i = 0; i < h.size(); ++i) {
        const double e = double(h[i]) * h[i];
        if (i >= a && i < z) d += e;
        else if (i >= a) r += e;   // prima del diretto c'e' solo rumore (o le armoniche gia' tolte)
    }
    return 10.0 * std::log10(std::max(d, 1e-30) / std::max(r, 1e-30));
}

double jndOf(int p, double value) {
    switch (p) {
        case jEdt: case jT: case jTLow: case jTHigh: case jT8k: return 0.05 * std::fabs(value);
        case jC50: case jC80: return 1.0;
        case jD50: return 5.0;                                    // D50 e' in %
        case jTs: return std::max(10.0, 0.085 * std::fabs(value));  // ms
        case jDrr: {
            const double x = value;
            if (x <= -10) return 6.0;
            if (x < 0) return 6.0 + (x + 10.0) * (2.0 - 6.0) / 10.0;
            if (x <= 10) return 2.0;
            if (x < 20) return 2.0 + (x - 10.0) * (6.0 - 2.0) / 10.0;
            return 6.0;
        }
        default: return 1.0;
    }
}

std::vector<JndItem> jndCompare(const Single& a, const Single& b) {
    std::vector<JndItem> out;
    for (int p = 0; p < kJndParams; ++p) {
        JndItem it;
        it.param = p;
        it.a = a.v[p];
        it.b = b.v[p];
        it.ok = a.ok[p] && b.ok[p];
        it.jnd = jndOf(p, 0.5 * (a.v[p] + b.v[p]));
        if (it.ok && it.jnd > 1e-9) it.n = std::fabs(a.v[p] - b.v[p]) / it.jnd;
        else it.ok = false;
        out.push_back(it);
    }
    return out;
}

double jndMax(const std::vector<JndItem>& items, int* which) {
    double m = 0;
    int w = -1;
    for (const auto& it : items)
        if (it.ok && it.n > m) { m = it.n; w = it.param; }
    if (which) *which = w;
    return m;
}

int jndClass(double n) { return n < 1.0 ? 0 : n < 2.0 ? 1 : 2; }

}  // namespace navata
