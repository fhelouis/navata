// FCP NAVATA - FFT complessa radix-2 e convoluzione veloce.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Fft.h"

#include <cmath>

namespace navata {

size_t nextPow2(size_t n) {
    size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

void fft(std::vector<cplx>& a, bool inverse) {
    const size_t n = a.size();
    if (n < 2) return;
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    // twiddle precalcolati per lo stadio più grande, gli altri li prendono a passo
    std::vector<cplx> tw(n / 2);
    const double sgn = inverse ? 1.0 : -1.0;
    for (size_t k = 0; k < n / 2; ++k) {
        double ang = sgn * 2.0 * M_PI * double(k) / double(n);
        tw[k] = cplx(std::cos(ang), std::sin(ang));
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const size_t half = len / 2, step = n / len;
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < half; ++k) {
                cplx u = a[i + k], v = a[i + k + half] * tw[k * step];
                a[i + k] = u + v;
                a[i + k + half] = u - v;
            }
    }
    if (inverse) {
        const double s = 1.0 / double(n);
        for (auto& x : a) x *= s;
    }
}

std::vector<cplx> spectrum(const float* x, size_t len, size_t n) {
    std::vector<cplx> a(n);
    for (size_t i = 0; i < len && i < n; ++i) a[i] = x[i];
    fft(a, false);
    return a;
}

std::vector<float> convolve(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.empty() || b.empty()) return {};
    const size_t L = a.size() + b.size() - 1, n = nextPow2(L);
    std::vector<cplx> A = spectrum(a.data(), a.size(), n), B = spectrum(b.data(), b.size(), n);
    for (size_t i = 0; i < n; ++i) A[i] *= B[i];
    fft(A, true);
    std::vector<float> y(L);
    for (size_t i = 0; i < L; ++i) y[i] = float(A[i].real());
    return y;
}

}  // namespace navata
