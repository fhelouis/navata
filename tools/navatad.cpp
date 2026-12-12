// FCP NAVATA - servizio audio dell'app di misura: comandi e risposte a righe JSON su stdin/stdout.
// Suona e registra nello stesso callback (miniaudio, modo duplex): stessa scheda = stesso orologio, campione per
// campione. Qualsiasi numero di ingressi (microfoni) e di uscite (casse suonate a turno).
//
// Comandi:  {"cmd":"hello"} | {"cmd":"devices"}
//           {"cmd":"monitor","in":"nome","out":"nome","fs":48000,"signal":"off|pink","speakers":[0],"level":-30}
//           {"cmd":"measure","in":..,"out":..,"fs":..,"mics":[0,1],"speakers":[0],"sweep":{T,gap,reps,level,f1,f2,preroll},
//            "dir":"cartella della misura","info":{...}}
//           {"cmd":"analyze","file":"rec.wav","mode":"external|impulses|ir","sweep":{...},"dir":"..."}
//           {"cmd":"sweepfile","path":"sweep.wav","fs":..,"sources":1,"sweep":{...}}
//           {"cmd":"stop"} | {"cmd":"quit"}
// Eventi:   hello, devices, levels, progress, result, saved, error, stopped
// Opzioni:  --simulate  nessuna scheda: la misura passa per una chiesa simulata (per provare l'app)
//           --null      backend nullo di miniaudio
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-variable"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#endif
#include "miniaudio.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "navata/Json.h"
#include "navata/Fft.h"
#include "navata/Measure.h"
#include "navata/Store.h"
#include "navata/Wav.h"

using namespace navata;

static const char* kVersion = "0.1.0";
static std::mutex gOut;
static void emit(const std::string& json) {
    std::lock_guard<std::mutex> l(gOut);
    std::fwrite(json.data(), 1, json.size(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}
static void emitError(const std::string& what) { emit("{\"type\":\"error\",\"error\":" + JsonWriter::quote(what) + "}"); }

static SweepParams sweepFrom(const JsonValue* s, double fs) {
    SweepParams p;
    p.fs = fs;
    if (!s) return p;
    p.T = std::clamp(s->number("T", p.T), 1.0, 120.0);
    p.gap = std::clamp(s->number("gap", p.gap), 0.5, 60.0);
    p.reps = std::clamp(int(s->number("reps", p.reps)), 1, 16);
    p.levelDb = std::clamp(s->number("level", p.levelDb), -60.0, -1.0);
    p.f1 = std::clamp(s->number("f1", p.f1), 5.0, 1000.0);
    p.f2 = std::clamp(s->number("f2", p.f2), 1000.0, 96000.0);
    p.preroll = std::clamp(s->number("preroll", p.preroll), 0.5, 30.0);
    return p;
}

static std::vector<int> intList(const JsonValue* v, std::vector<int> def) {
    if (!v || v->type != JsonValue::Array) return def;
    std::vector<int> o;
    for (const auto& x : v->arr) if (x.type == JsonValue::Number && x.num >= 0 && x.num < 256) o.push_back(int(x.num));
    return o.empty() ? def : o;
}

class Service {
public:
    explicit Service(bool simulate, bool null) : simulate_(simulate) {
        ma_backend be = ma_backend_null;
        ctxOk_ = ma_context_init(null ? &be : nullptr, null ? 1 : 0, nullptr, &ctx_) == MA_SUCCESS;
    }
    ~Service() {
        stopDevice();
        if (job_.joinable()) job_.join();
        if (ctxOk_) ma_context_uninit(&ctx_);
    }

    void handle(const JsonValue& c) {
        const std::string cmd = c.string("cmd");
        if (cmd == "hello") {
            emit(std::string("{\"type\":\"hello\",\"version\":\"") + kVersion + "\",\"simulate\":" + (simulate_ ? "true" : "false") +
                 ",\"backend\":" + JsonWriter::quote(ctxOk_ ? ma_get_backend_name(ctx_.backend) : "none") + "}");
        } else if (cmd == "devices") {
            devices();
        } else if (cmd == "monitor") {
            monitor(c);
        } else if (cmd == "measure") {
            measure(c);
        } else if (cmd == "analyze") {
            analyzeFile(c);
        } else if (cmd == "sweepfile") {
            sweepFile(c);
        } else if (cmd == "stop") {
            abort_ = true;
            stopDevice();
            emit("{\"type\":\"stopped\"}");
        } else {
            emitError("unknown command: " + cmd);
        }
    }

private:
    enum Mode { Idle, Monitor, Measure };

    bool simulate_;
    ma_context ctx_{};
    bool ctxOk_ = false;
    ma_device dev_{};
    bool devOpen_ = false;
    std::atomic<int> mode_{Idle};
    std::atomic<bool> abort_{false}, busy_{false};
    std::thread job_, reporter_;
    std::atomic<bool> reporting_{false};
    std::mutex devMx_;

    // stato del callback
    int inCh_ = 0, outCh_ = 0;
    std::vector<int> mics_, speakers_;
    std::vector<std::vector<float>> signal_;  // per cassa
    std::vector<std::vector<float>> rec_;     // per microfono
    std::atomic<size_t> pos_{0};
    size_t total_ = 0;
    std::vector<std::atomic<float>> peaks_ = std::vector<std::atomic<float>>(64);
    bool pink_ = false;
    float pinkAmp_ = 0;
    double pk_[7] = {0, 0, 0, 0, 0, 0, 0};
    std::mt19937 rng_{1234};
    int simRun_ = 0;   // misure simulate: ogni misura e' una posizione un po' diversa (coda e arrivo)
    SweepParams sp_;

    static void cb(ma_device* d, void* out, const void* in, ma_uint32 frames) {
        static_cast<Service*>(d->pUserData)->process(static_cast<float*>(out), static_cast<const float*>(in), frames);
    }
    void process(float* out, const float* in, ma_uint32 frames) {
        const size_t pos = pos_.load(std::memory_order_relaxed);
        const int mode = mode_.load(std::memory_order_relaxed);
        if (out) std::fill(out, out + size_t(frames) * size_t(outCh_), 0.0f);
        std::uniform_real_distribution<float> u(-1.0f, 1.0f);
        for (ma_uint32 f = 0; f < frames; ++f) {
            const size_t k = pos + f;
            if (out && mode == Measure && k < total_)
                for (size_t s = 0; s < speakers_.size(); ++s)
                    if (speakers_[s] < outCh_) out[size_t(f) * size_t(outCh_) + size_t(speakers_[s])] = signal_[s][k];
            if (out && mode == Monitor && pink_) {
                // rumore rosa (filtro di Paul Kellet)
                double w = u(rng_);
                pk_[0] = 0.99886 * pk_[0] + w * 0.0555179; pk_[1] = 0.99332 * pk_[1] + w * 0.0750759;
                pk_[2] = 0.96900 * pk_[2] + w * 0.1538520; pk_[3] = 0.86650 * pk_[3] + w * 0.3104856;
                pk_[4] = 0.55000 * pk_[4] + w * 0.5329522; pk_[5] = -0.7616 * pk_[5] - w * 0.0168980;
                double pinkv = (pk_[0] + pk_[1] + pk_[2] + pk_[3] + pk_[4] + pk_[5] + pk_[6] + w * 0.5362) * 0.11;
                pk_[6] = w * 0.115926;
                for (int sp : speakers_) if (sp < outCh_) out[size_t(f) * size_t(outCh_) + size_t(sp)] = float(pinkv * pinkAmp_);
            }
            if (in) {
                for (int c = 0; c < inCh_ && c < 64; ++c) {
                    float v = std::fabs(in[size_t(f) * size_t(inCh_) + size_t(c)]);
                    if (v > peaks_[size_t(c)].load(std::memory_order_relaxed)) peaks_[size_t(c)].store(v, std::memory_order_relaxed);
                }
                if (mode == Measure && k < total_)
                    for (size_t m = 0; m < mics_.size(); ++m)
                        rec_[m][k] = mics_[m] < inCh_ ? in[size_t(f) * size_t(inCh_) + size_t(mics_[m])] : 0.0f;
            }
        }
        pos_.store(pos + frames, std::memory_order_relaxed);
    }

    bool findDevice(ma_device_type type, const std::string& name, ma_device_id& id, int& maxCh, std::string& err) {
        ma_device_info *play = nullptr, *cap = nullptr;
        ma_uint32 np = 0, nc = 0;
        if (ma_context_get_devices(&ctx_, &play, &np, &cap, &nc) != MA_SUCCESS) { err = "cannot list audio devices"; return false; }
        ma_device_info* list = type == ma_device_type_capture ? cap : play;
        ma_uint32 n = type == ma_device_type_capture ? nc : np;
        for (ma_uint32 i = 0; i < n; ++i)
            if ((name.empty() && list[i].isDefault) || name == list[i].name) {
                id = list[i].id;
                maxCh = channelsOf(type, &list[i].id);
                return true;
            }
        if (name.empty() && n > 0) { id = list[0].id; maxCh = channelsOf(type, &list[0].id); return true; }
        err = std::string(type == ma_device_type_capture ? "audio input" : "audio output") + " not connected: " + name;
        return false;
    }
    int channelsOf(ma_device_type type, const ma_device_id* id) {
        ma_device_info info;
        if (ma_context_get_device_info(&ctx_, type, id, &info) != MA_SUCCESS) return 2;
        int mx = 0;
        for (ma_uint32 k = 0; k < info.nativeDataFormatCount; ++k) mx = std::max(mx, int(info.nativeDataFormats[k].channels));
        return mx > 0 ? std::min(mx, 64) : 2;
    }

    void devices() {
        if (!ctxOk_) { emitError("audio system not available"); return; }
        ma_device_info *play = nullptr, *cap = nullptr;
        ma_uint32 np = 0, nc = 0;
        if (ma_context_get_devices(&ctx_, &play, &np, &cap, &nc) != MA_SUCCESS) { emitError("cannot list audio devices"); return; }
        auto list = [&](ma_device_type type, ma_device_info* l, ma_uint32 n) {
            std::string s = "[";
            for (ma_uint32 i = 0; i < n; ++i) {
                ma_device_info info;
                int ch = 2;
                std::vector<int> rates;
                if (ma_context_get_device_info(&ctx_, type, &l[i].id, &info) == MA_SUCCESS) {
                    ch = 0;
                    for (ma_uint32 k = 0; k < info.nativeDataFormatCount; ++k) {
                        ch = std::max(ch, int(info.nativeDataFormats[k].channels));
                        int r = int(info.nativeDataFormats[k].sampleRate);
                        if (r && std::find(rates.begin(), rates.end(), r) == rates.end()) rates.push_back(r);
                    }
                    if (!ch) ch = 2;
                }
                std::sort(rates.begin(), rates.end());
                std::string rs = "[";
                for (size_t k = 0; k < rates.size(); ++k) rs += (k ? "," : "") + std::to_string(rates[k]);
                rs += "]";
                s += std::string(i ? "," : "") + "{\"name\":" + JsonWriter::quote(l[i].name) + ",\"channels\":" + std::to_string(std::min(ch, 64)) +
                     ",\"default\":" + (l[i].isDefault ? "true" : "false") + ",\"rates\":" + rs + "}";
            }
            return s + "]";
        };
        emit("{\"type\":\"devices\",\"inputs\":" + list(ma_device_type_capture, cap, nc) + ",\"outputs\":" + list(ma_device_type_playback, play, np) + "}");
    }

    bool openDevice(const JsonValue& c, double fs, std::string& err) {
        stopDevice();
        if (!ctxOk_) { err = "audio system not available"; return false; }
        ma_device_id inId{}, outId{};
        int inMax = 2, outMax = 2;
        if (!findDevice(ma_device_type_capture, c.string("in"), inId, inMax, err)) return false;
        if (!findDevice(ma_device_type_playback, c.string("out"), outId, outMax, err)) return false;
        ma_device_config cfg = ma_device_config_init(ma_device_type_duplex);
        cfg.capture.pDeviceID = &inId;
        cfg.capture.format = ma_format_f32;
        cfg.capture.channels = ma_uint32(inMax);
        cfg.playback.pDeviceID = &outId;
        cfg.playback.format = ma_format_f32;
        cfg.playback.channels = ma_uint32(outMax);
        cfg.sampleRate = ma_uint32(fs);
        cfg.periodSizeInFrames = 512;
        cfg.dataCallback = &Service::cb;
        cfg.pUserData = this;
        if (ma_device_init(&ctx_, &cfg, &dev_) != MA_SUCCESS) { err = "cannot open the audio device (sample rate or channels not supported?)"; return false; }
        devOpen_ = true;
        inCh_ = int(dev_.capture.channels);
        outCh_ = int(dev_.playback.channels);
        for (auto& p : peaks_) p.store(0);
        pos_ = 0;
        if (ma_device_start(&dev_) != MA_SUCCESS) { err = "cannot start the audio device"; stopDevice(); return false; }
        return true;
    }
    void stopDevice() {
        std::lock_guard<std::mutex> l(devMx_);
        reporting_ = false;
        if (reporter_.joinable() && reporter_.get_id() != std::this_thread::get_id()) reporter_.join();
        if (devOpen_) { ma_device_uninit(&dev_); devOpen_ = false; }
        mode_ = Idle;
    }
    std::string levelsJson() {
        std::string s = "[";
        for (int c = 0; c < inCh_ && c < 64; ++c) {
            float v = peaks_[size_t(c)].exchange(0.0f);
            char b[32];
            std::snprintf(b, sizeof b, "%s%.1f", c ? "," : "", v > 1e-6f ? 20.0 * std::log10(v) : -120.0);
            s += b;
        }
        return s + "]";
    }

    void monitor(const JsonValue& c) {
        if (busy_) { emitError("a measurement is running"); return; }
        const double fs = c.number("fs", 48000);
        speakers_ = intList(c.get("speakers"), {0});
        pink_ = c.string("signal") == "pink";
        pinkAmp_ = float(std::pow(10.0, std::clamp(c.number("level", -30.0), -80.0, -6.0) / 20.0));
        std::string err;
        if (simulate_) { emit("{\"type\":\"monitor\",\"simulate\":true}"); return; }
        if (!openDevice(c, fs, err)) { emitError(err); return; }
        mode_ = Monitor;
        emit("{\"type\":\"monitor\",\"inChannels\":" + std::to_string(inCh_) + ",\"outChannels\":" + std::to_string(outCh_) +
             ",\"fs\":" + std::to_string(int(dev_.sampleRate)) + "}");
        reporting_ = true;
        reporter_ = std::thread([this] {
            while (reporting_) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (!reporting_) break;
                emit("{\"type\":\"levels\",\"peaks\":" + levelsJson() + "}");
            }
        });
    }

    void measure(const JsonValue& c) {
        if (busy_) { emitError("a measurement is already running"); return; }
        if (job_.joinable()) job_.join();
        const double fs = c.number("fs", 48000);
        mics_ = intList(c.get("mics"), {0, 1});
        speakers_ = intList(c.get("speakers"), {0});
        sp_ = sweepFrom(c.get("sweep"), fs);
        sp_.sources = int(speakers_.size());
        const std::string dir = c.string("dir");
        // "info": testo JSON scritto dall'app (nome della stanza, posizioni, note): finisce in report.json
        std::string infoJson = c.string("info", "{}");
        {
            JsonValue chk;
            std::string e2;
            if (!JsonValue::parse(infoJson, chk, e2)) infoJson = JsonWriter::quote(infoJson);
        }
        signal_.clear();
        for (int s = 0; s < sp_.sources; ++s) signal_.push_back(makeTestSignal(sp_, s));
        total_ = sp_.totalLen();
        rec_.assign(mics_.size(), std::vector<float>(total_, 0.0f));
        abort_ = false;
        busy_ = true;
        const bool sameDevice = c.string("in") == c.string("out") || simulate_;
        std::string devInfo = "{\"in\":" + JsonWriter::quote(c.string("in")) + ",\"out\":" + JsonWriter::quote(c.string("out")) +
                              ",\"mics\":" + std::to_string(mics_.size()) + ",\"speakers\":" + std::to_string(speakers_.size()) + "}";
        if (simulate_) {
            job_ = std::thread([this, dir, devInfo, infoJson] { simulateRun(dir, devInfo, infoJson); });
            return;
        }
        std::string err;
        if (!openDevice(c, fs, err)) { busy_ = false; emitError(err); return; }
        for (int m : mics_) if (m >= inCh_) { stopDevice(); busy_ = false; emitError("input channel " + std::to_string(m + 1) + " does not exist on this device"); return; }
        for (int s : speakers_) if (s >= outCh_) { stopDevice(); busy_ = false; emitError("output channel " + std::to_string(s + 1) + " does not exist on this device"); return; }
        // niente conversione di frequenza dentro miniaudio: la scheda deve lavorare davvero alla frequenza della misura
        const int inRate = int(dev_.capture.internalSampleRate), outRate = int(dev_.playback.internalSampleRate);
        if (inRate != int(fs) || outRate != int(fs)) {
            stopDevice();
            busy_ = false;
            emit("{\"type\":\"error\",\"error\":\"rate\",\"inRate\":" + std::to_string(inRate) + ",\"outRate\":" + std::to_string(outRate) + "}");
            return;
        }
        pos_ = 0;
        mode_ = Measure;
        job_ = std::thread([this, dir, devInfo, infoJson, sameDevice] {
            // avanzamento ogni 100 ms finché la registrazione non è completa
            while (!abort_ && pos_.load() < total_) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                emit(progressJson(pos_.load()));
            }
            stopDevice();
            if (abort_) { busy_ = false; return; }
            finishRun(dir, devInfo, infoJson, !sameDevice);
        });
    }

    std::string progressJson(size_t pos) {
        const double fs = sp_.fs;
        std::string phase = "preroll";
        int src = -1, rep = -1;
        if (pos >= sp_.start(0, 0)) {
            size_t k = (pos - sp_.start(0, 0)) / sp_.slotLen();
            size_t in = (pos - sp_.start(0, 0)) % sp_.slotLen();
            src = int(k) / sp_.reps;
            rep = int(k) % sp_.reps;
            phase = src >= sp_.sources ? "done" : in < sp_.sweepLen() ? "sweep" : "tail";
            if (src >= sp_.sources) { src = sp_.sources - 1; rep = sp_.reps - 1; }
        }
        char b[200];
        std::snprintf(b, sizeof b, "{\"type\":\"progress\",\"t\":%.2f,\"total\":%.2f,\"phase\":\"%s\",\"source\":%d,\"rep\":%d,\"peaks\":",
                      double(pos) / fs, double(total_) / fs, phase.c_str(), src, rep);
        return std::string(b) + levelsJson() + "}";
    }

    void simulateRun(const std::string& dir, const std::string& devInfo, const std::string& infoJson) {
        // la "stanza" convolve il segnale di ogni cassa; un po' di rumore di fondo; tempo reale accelerato x20
        for (size_t m = 0; m < mics_.size(); ++m) {
            std::vector<float> acc(total_, 0.0f);
            for (size_t s = 0; s < signal_.size(); ++s) {
                auto room = demoRoom(sp_.fs, unsigned(100 + 10 * s + m + 1000 * simRun_), 12.0 + 2.5 * double(m) + 4.0 * double(s) + 9.0 * simRun_, 8.0);
                auto y = convolve(signal_[s], room);
                for (size_t i = 0; i < total_; ++i) acc[i] += 0.25f * y[i];
            }
            std::normal_distribution<double> g(0, 1);
            for (auto& v : acc) v += float(1e-4 * g(rng_));
            rec_[m] = std::move(acc);
        }
        inCh_ = int(mics_.size());
        ++simRun_;
        for (size_t pos = 0; pos < total_ && !abort_; pos += size_t(sp_.fs * 2.0)) {
            for (size_t m = 0; m < mics_.size(); ++m) {
                float pk = 0;
                for (size_t i = pos; i < std::min(total_, pos + size_t(sp_.fs * 2.0)); ++i) pk = std::max(pk, std::fabs(rec_[m][i]));
                peaks_[m].store(pk);
            }
            emit(progressJson(pos));
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (abort_) { busy_ = false; return; }
        finishRun(dir, devInfo, infoJson, false);
    }

    void finishRun(const std::string& dir, const std::string& devInfo, const std::string& infoJson, bool external) {
        emit("{\"type\":\"progress\",\"phase\":\"analysis\"}");
        MeasureResult r;
        double ppm = 0;
        if (external) r = analyzeExternal(rec_, sp_, MeasureOptions(), &ppm);
        else r = analyzeRecording(rec_, sp_);
        emit(oneLine(resultJson(r)));
        if (!dir.empty()) {
            std::string err, info = "{\"device\":" + devInfo + ",\"user\":" + infoJson + "}";
            if (saveMeasurement(dir, r, &rec_, info, err)) emit("{\"type\":\"saved\",\"dir\":" + JsonWriter::quote(dir) + "}");
            else emitError(err);
        }
        busy_ = false;
    }

    void analyzeFile(const JsonValue& c) {
        if (busy_) { emitError("busy"); return; }
        if (job_.joinable()) job_.join();
        const std::string file = c.string("file"), mode = c.string("mode", "external"), dir = c.string("dir");
        const JsonValue* sw = c.get("sweep");
        const double sources = c.number("sources", 1);
        SweepParams base = sweepFrom(sw, 48000);
        busy_ = true;
        job_ = std::thread([this, file, mode, dir, base, sources] {
            WavData w;
            std::string err;
            if (!readWav(file, w, err)) { emitError(err); busy_ = false; return; }
            emit("{\"type\":\"progress\",\"phase\":\"analysis\"}");
            SweepParams p = base;
            p.fs = w.sampleRate;
            p.sources = std::max(1, int(sources));
            MeasureResult r;
            if (mode == "impulses") r = analyzeImpulses(w.ch, w.sampleRate, MeasureOptions());
            else if (mode == "ir") r = analyzeIr(w.ch, w.sampleRate);
            else r = analyzeExternal(w.ch, p, MeasureOptions());
            emit(oneLine(resultJson(r)));
            if (!dir.empty()) {
                std::string info = "{\"source\":" + JsonWriter::quote(file) + ",\"mode\":" + JsonWriter::quote(mode) + "}";
                if (saveMeasurement(dir, r, nullptr, info, err)) emit("{\"type\":\"saved\",\"dir\":" + JsonWriter::quote(dir) + "}");
                else emitError(err);
            }
            busy_ = false;
        });
    }

    void sweepFile(const JsonValue& c) {
        const double fs = c.number("fs", 48000);
        SweepParams p = sweepFrom(c.get("sweep"), fs);
        p.sources = std::clamp(int(c.number("sources", 1)), 1, 64);
        WavData w;
        w.sampleRate = fs;
        for (int s = 0; s < p.sources; ++s) w.ch.push_back(makeTestSignal(p, s));
        std::string err;
        if (!writeWav(c.string("path"), w, 24, err)) { emitError(err); return; }
        char b[160];
        std::snprintf(b, sizeof b, "{\"type\":\"sweepfile\",\"seconds\":%.2f,\"channels\":%d,\"path\":", double(p.totalLen()) / fs, p.sources);
        emit(std::string(b) + JsonWriter::quote(c.string("path")) + "}");
    }
};

int main(int argc, char** argv) {
    bool simulate = false, null = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--simulate") simulate = true;
        else if (a == "--null") null = true;
    }
    if (std::getenv("NAVATA_SIMULATE")) simulate = true;
    Service svc(simulate, null);
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        JsonValue v;
        std::string err;
        if (!JsonValue::parse(line, v, err)) { emitError("bad command: " + err); continue; }
        if (v.string("cmd") == "quit") break;
        svc.handle(v);
    }
    return 0;
}
