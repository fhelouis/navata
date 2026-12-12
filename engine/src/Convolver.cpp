// FCP NAVATA - convoluzione a latenza zero (vedi Convolver.h)
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Convolver.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace navata {

// ---------------------------------------------------------------- FFT reale
RealFft::RealFft(int n) : n_(n), m_(n / 2) {
    const double pi = 3.14159265358979323846;
    rev_.resize(size_t(m_));
    int bits = 0;
    while ((1 << bits) < m_) ++bits;
    for (int i = 0; i < m_; ++i) {
        int r = 0;
        for (int b = 0; b < bits; ++b) if (i >> b & 1) r |= 1 << (bits - 1 - b);
        rev_[size_t(i)] = r;
    }
    cw_.resize(size_t(std::max(1, m_ / 2)));
    sw_.resize(cw_.size());
    for (size_t k = 0; k < cw_.size(); ++k) {
        cw_[k] = float(std::cos(2 * pi * double(k) / m_));
        sw_[k] = float(std::sin(2 * pi * double(k) / m_));
    }
    rw_.resize(size_t(m_) + 1);
    iw_.resize(size_t(m_) + 1);
    for (int k = 0; k <= m_; ++k) {
        rw_[size_t(k)] = float(std::cos(2 * pi * k / n_));
        iw_[size_t(k)] = float(std::sin(2 * pi * k / n_));
    }
    zr_.resize(size_t(m_));
    zi_.resize(size_t(m_));
}

void RealFft::cfft(float* re, float* im, bool inv) {
    const int m = m_;
    for (int i = 0; i < m; ++i) {
        const int r = rev_[size_t(i)];
        if (r > i) { std::swap(re[i], re[r]); std::swap(im[i], im[r]); }
    }
    const float sg = inv ? 1.f : -1.f;
    for (int len = 2; len <= m; len <<= 1) {
        const int half = len >> 1, step = m / len;
        for (int i = 0; i < m; i += len) {
            float* ar = re + i; float* ai = im + i;
            float* br = ar + half; float* bi = ai + half;
            for (int j = 0; j < half; ++j) {
                const float wr = cw_[size_t(j * step)], wi = sg * sw_[size_t(j * step)];
                const float tr = br[j] * wr - bi[j] * wi, ti = br[j] * wi + bi[j] * wr;
                br[j] = ar[j] - tr; bi[j] = ai[j] - ti;
                ar[j] += tr; ai[j] += ti;
            }
        }
    }
}

void RealFft::forward(const float* in, float* re, float* im) {
    const int m = m_;
    for (int k = 0; k < m; ++k) { zr_[size_t(k)] = in[2 * k]; zi_[size_t(k)] = in[2 * k + 1]; }
    cfft(zr_.data(), zi_.data(), false);
    for (int k = 0; k <= m; ++k) {
        const int a = k % m, b = (m - k) % m;
        const float ar = zr_[size_t(a)], ai = zi_[size_t(a)];
        const float br = zr_[size_t(b)], bi = -zi_[size_t(b)];
        const float fer = 0.5f * (ar + br), fei = 0.5f * (ai + bi);
        const float dr = ar - br, di = ai - bi;
        const float for_ = 0.5f * di, foi = -0.5f * dr;
        const float c = rw_[size_t(k)], s = iw_[size_t(k)];
        re[k] = fer + c * for_ + s * foi;
        im[k] = fei + c * foi - s * for_;
    }
}

void RealFft::inverse(const float* re, const float* im, float* out) {
    const int m = m_;
    for (int k = 0; k < m; ++k) {
        const float ar = re[k], ai = im[k];
        const float br = re[m - k], bi = -im[m - k];
        const float fer = 0.5f * (ar + br), fei = 0.5f * (ai + bi);
        const float dr = 0.5f * (ar - br), di = 0.5f * (ai - bi);
        const float c = rw_[size_t(k)], s = iw_[size_t(k)];
        const float for_ = dr * c - di * s, foi = dr * s + di * c;   // (d) * e^{+i theta}
        zr_[size_t(k)] = fer - foi;
        zi_[size_t(k)] = fei + for_;
    }
    cfft(zr_.data(), zi_.data(), true);
    const float sc = 1.f / float(m);
    for (int k = 0; k < m; ++k) { out[2 * k] = zr_[size_t(k)] * sc; out[2 * k + 1] = zi_[size_t(k)] * sc; }
}

// ---------------------------------------------------------------- fasce
struct Convolver::Tier {
    int B = 0, P = 0;
    size_t S = 0;
    bool thr = false;
    std::unique_ptr<RealFft> fft;
    std::vector<std::vector<float>> inBuf, stage, jobIn;   // [in]
    int fill = 0;
    std::vector<std::vector<float>> fdlRe, fdlIm;           // [in] P*(B+1)
    int fdlPos = 0;
    std::vector<std::vector<float>> hRe, hIm;               // [in*nOut+o]
    std::vector<float> accRe, accIm, tmp;
    std::vector<std::vector<float>> result;                 // [out] B
    int nIn = 0, nOut = 0;
    // lavoro
    std::thread th;
    std::atomic<unsigned> submitted{0}, done{0};
    std::atomic<bool> quit{false};
    std::mutex mx;
    std::condition_variable cv;
    bool pending = false;
    unsigned long long t0 = 0;
};

Convolver::Convolver(const std::vector<std::vector<std::vector<float>>>& ir, int nIn, int nOut, bool threaded)
    : nIn_(std::max(1, nIn)), nOut_(std::max(1, nOut)), threaded_(threaded) {
    auto path = [&](int i, int o) -> const std::vector<float>* {
        if (size_t(i) >= ir.size() || size_t(o) >= ir[size_t(i)].size()) return nullptr;
        const auto& v = ir[size_t(i)][size_t(o)];
        return v.empty() ? nullptr : &v;
    };
    for (int i = 0; i < nIn_; ++i)
        for (int o = 0; o < nOut_; ++o)
            if (auto p = path(i, o)) len_ = std::max(len_, p->size());

    head_ = int(std::min<size_t>(64, std::max<size_t>(1, len_)));
    headIr_.assign(size_t(nIn_ * nOut_), {});
    for (int i = 0; i < nIn_; ++i)
        for (int o = 0; o < nOut_; ++o)
            if (auto p = path(i, o)) {
                auto& h = headIr_[size_t(i * nOut_ + o)];
                h.assign(size_t(head_), 0.f);
                for (int k = 0; k < head_ && size_t(k) < p->size(); ++k) h[size_t(head_ - 1 - k)] = (*p)[size_t(k)];
            }
    hist_.assign(size_t(nIn_), std::vector<float>(size_t(head_ - 1 + 64), 0.f));

    struct Spec { int B; size_t S, E; bool thr; };
    const Spec specs[] = {{64, 64, 1024, false}, {512, 1024, 8192, false}, {4096, 8192, 65536, true}, {32768, 65536, size_t(-1), true}};
    size_t ringNeed = 64;
    for (const Spec& sp : specs) {
        if (len_ <= sp.S) break;
        const size_t E = std::min(len_, sp.E);
        auto t = std::make_unique<Tier>();
        t->B = sp.B; t->S = sp.S; t->thr = threaded && sp.thr;
        t->P = int((E - sp.S + size_t(sp.B) - 1) / size_t(sp.B));
        t->nIn = nIn_; t->nOut = nOut_;
        const int B = sp.B, bins = B + 1;
        t->fft = std::make_unique<RealFft>(2 * B);
        t->inBuf.assign(size_t(nIn_), std::vector<float>(size_t(2 * B), 0.f));
        t->stage.assign(size_t(nIn_), std::vector<float>(size_t(B), 0.f));
        t->jobIn = t->stage;
        t->fdlRe.assign(size_t(nIn_), std::vector<float>(size_t(t->P * bins), 0.f));
        t->fdlIm = t->fdlRe;
        t->hRe.assign(size_t(nIn_ * nOut_), {});
        t->hIm.assign(size_t(nIn_ * nOut_), {});
        std::vector<float> buf(size_t(2 * B));
        for (int i = 0; i < nIn_; ++i)
            for (int o = 0; o < nOut_; ++o) {
                auto p = path(i, o);
                if (!p || p->size() <= sp.S) continue;
                auto& hr = t->hRe[size_t(i * nOut_ + o)];
                auto& hi = t->hIm[size_t(i * nOut_ + o)];
                hr.assign(size_t(t->P * bins), 0.f);
                hi.assign(size_t(t->P * bins), 0.f);
                for (int q = 0; q < t->P; ++q) {
                    std::fill(buf.begin(), buf.end(), 0.f);
                    const size_t a = sp.S + size_t(q) * size_t(B);
                    for (int k = 0; k < B && a + size_t(k) < std::min(p->size(), E); ++k) buf[size_t(k)] = (*p)[a + size_t(k)];
                    t->fft->forward(buf.data(), hr.data() + q * bins, hi.data() + q * bins);
                }
            }
        t->accRe.assign(size_t(bins), 0.f);
        t->accIm.assign(size_t(bins), 0.f);
        t->tmp.assign(size_t(2 * B), 0.f);
        t->result.assign(size_t(nOut_), std::vector<float>(size_t(B), 0.f));
        ringNeed = std::max(ringNeed, sp.S + size_t(B) + 64);
        tiers_.push_back(std::move(t));
    }
    size_t R = 1;
    while (R < ringNeed + 64) R <<= 1;
    ring_.assign(size_t(nOut_), std::vector<float>(R, 0.f));
    ringMask_ = R - 1;
    for (auto& t : tiers_)
        if (t->thr) { Tier* tp = t.get(); t->th = std::thread([this, tp] { worker(tp); }); }
}

Convolver::~Convolver() {
    for (auto& t : tiers_)
        if (t->th.joinable()) {
            t->quit.store(true);
            t->cv.notify_all();
            t->th.join();
        }
}

double& Convolver::waitSeconds() { static thread_local double w = 0; return w; }

void Convolver::reset() {
    for (auto& t : tiers_) {
        if (t->pending) { while (t->done.load(std::memory_order_acquire) != t->submitted.load()) std::this_thread::yield(); t->pending = false; }
        for (auto& v : t->inBuf) std::fill(v.begin(), v.end(), 0.f);
        for (auto& v : t->fdlRe) std::fill(v.begin(), v.end(), 0.f);
        for (auto& v : t->fdlIm) std::fill(v.begin(), v.end(), 0.f);
        t->fill = 0;
    }
    for (auto& v : hist_) std::fill(v.begin(), v.end(), 0.f);
    for (auto& v : ring_) std::fill(v.begin(), v.end(), 0.f);
    now_ = 0;
}

void Convolver::worker(Tier* t) {
    unsigned seen = 0;
    for (;;) {
        {
            std::unique_lock<std::mutex> lk(t->mx);
            while (!t->quit.load() && t->submitted.load(std::memory_order_acquire) == seen)
                t->cv.wait_for(lk, std::chrono::milliseconds(1));
        }
        if (t->quit.load()) return;
        seen = t->submitted.load(std::memory_order_acquire);
        runTier(*t);
        t->done.store(seen, std::memory_order_release);
    }
}

void Convolver::runTier(Tier& t) {
    const int B = t.B, bins = B + 1, P = t.P;
    for (int i = 0; i < nIn_; ++i) {
        auto& ib = t.inBuf[size_t(i)];
        std::memmove(ib.data(), ib.data() + B, size_t(B) * sizeof(float));
        std::memcpy(ib.data() + B, t.jobIn[size_t(i)].data(), size_t(B) * sizeof(float));
        t.fft->forward(ib.data(), t.fdlRe[size_t(i)].data() + t.fdlPos * bins, t.fdlIm[size_t(i)].data() + t.fdlPos * bins);
    }
    for (int o = 0; o < nOut_; ++o) {
        bool any = false;
        std::fill(t.accRe.begin(), t.accRe.end(), 0.f);
        std::fill(t.accIm.begin(), t.accIm.end(), 0.f);
        float* ar = t.accRe.data();
        float* ai = t.accIm.data();
        for (int i = 0; i < nIn_; ++i) {
            const auto& hr = t.hRe[size_t(i * nOut_ + o)];
            if (hr.empty()) continue;
            any = true;
            const auto& hi = t.hIm[size_t(i * nOut_ + o)];
            for (int q = 0; q < P; ++q) {
                const int slot = (t.fdlPos - q + P) % P;
                const float* xr = t.fdlRe[size_t(i)].data() + slot * bins;
                const float* xi = t.fdlIm[size_t(i)].data() + slot * bins;
                const float* yr = hr.data() + q * bins;
                const float* yi = hi.data() + q * bins;
                for (int k = 0; k < bins; ++k) {
                    ar[k] += xr[k] * yr[k] - xi[k] * yi[k];
                    ai[k] += xr[k] * yi[k] + xi[k] * yr[k];
                }
            }
        }
        if (!any) { std::fill(t.result[size_t(o)].begin(), t.result[size_t(o)].end(), 0.f); continue; }
        t.fft->inverse(ar, ai, t.tmp.data());
        std::memcpy(t.result[size_t(o)].data(), t.tmp.data() + B, size_t(B) * sizeof(float));
    }
    t.fdlPos = (t.fdlPos + 1) % P;
}

void Convolver::process(const float* const* in, float* const* out, int n) {
    int off = 0;
    while (off < n) {
        const int len = std::min(n - off, 64 - int(now_ % 64));
        // testa diretta
        const int H = head_;
        for (int i = 0; i < nIn_; ++i) std::memcpy(hist_[size_t(i)].data() + H - 1, in[i] + off, size_t(len) * sizeof(float));
        for (int o = 0; o < nOut_; ++o) {
            float* y = out[o] + off;
            const auto& rg = ring_[size_t(o)];
            for (int k = 0; k < len; ++k) y[k] = rg[(now_ + unsigned(k)) & ringMask_];
            for (int i = 0; i < nIn_; ++i) {
                const auto& h = headIr_[size_t(i * nOut_ + o)];
                if (h.empty()) continue;
                const float* x = hist_[size_t(i)].data();
                for (int k = 0; k < len; ++k) {
                    float acc = 0.f;
                    const float* xs = x + k;
                    for (int j = 0; j < H; ++j) acc += h[size_t(j)] * xs[j];
                    y[k] += acc;
                }
            }
        }
        for (auto& rg : ring_)
            for (int k = 0; k < len; ++k) rg[(now_ + unsigned(k)) & ringMask_] = 0.f;
        for (int i = 0; i < nIn_; ++i) {
            auto& hs = hist_[size_t(i)];
            if (H > 1) std::memmove(hs.data(), hs.data() + len, size_t(H - 1) * sizeof(float));
        }
        // fasce
        for (auto& tp : tiers_) {
            Tier& t = *tp;
            for (int i = 0; i < nIn_; ++i) std::memcpy(t.stage[size_t(i)].data() + t.fill, in[i] + off, size_t(len) * sizeof(float));
            t.fill += len;
        }
        now_ += unsigned(len);
        for (auto& tp : tiers_) {
            Tier& t = *tp;
            if (t.fill < t.B) continue;
            t.fill = 0;
            const unsigned long long T = now_;
            auto addResult = [&](unsigned long long t0) {
                const unsigned long long start = t0 - unsigned(t.B) + t.S;
                for (int o = 0; o < nOut_; ++o) {
                    auto& rg = ring_[size_t(o)];
                    const float* r = t.result[size_t(o)].data();
                    for (int k = 0; k < t.B; ++k) rg[(start + unsigned(k)) & ringMask_] += r[k];
                }
            };
            if (!t.thr) {
                for (int i = 0; i < nIn_; ++i) std::swap(t.jobIn[size_t(i)], t.stage[size_t(i)]);
                runTier(t);
                addResult(T);
            } else {
                if (t.pending) {
                    if (t.done.load(std::memory_order_acquire) != t.submitted.load(std::memory_order_relaxed)) {
                        // succede solo calcolando piu' veloce del tempo reale (render offline, prove): in diretta la
                        // fascia ha almeno un blocco intero di margine. Il tempo d'attesa si conta a parte (prove di carico)
                        const auto w0 = std::chrono::steady_clock::now();
                        while (t.done.load(std::memory_order_acquire) != t.submitted.load(std::memory_order_relaxed)) std::this_thread::yield();
                        waitSeconds() += std::chrono::duration<double>(std::chrono::steady_clock::now() - w0).count();
                    }
                    addResult(t.t0);
                }
                for (int i = 0; i < nIn_; ++i) std::swap(t.jobIn[size_t(i)], t.stage[size_t(i)]);
                t.t0 = T;
                t.pending = true;
                t.submitted.fetch_add(1, std::memory_order_release);
                t.cv.notify_one();
            }
        }
        off += len;
    }
}

}  // namespace navata
