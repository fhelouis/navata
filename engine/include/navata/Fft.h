// FCP NAVATA - FFT complessa radix-2 e convoluzione/deconvoluzione veloce.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <complex>
#include <vector>

namespace navata {

using cplx = std::complex<double>;

size_t nextPow2(size_t n);

// FFT sul posto (n potenza di 2). inverse = true divide anche per n.
void fft(std::vector<cplx>& a, bool inverse);

// Spettro di un segnale reale con zero-padding a n punti.
std::vector<cplx> spectrum(const float* x, size_t len, size_t n);

// Convoluzione lineare a FFT (lunghezza la + lb - 1).
std::vector<float> convolve(const std::vector<float>& a, const std::vector<float>& b);

}  // namespace navata
