// FCP NAVATA - nucleo del plugin (vedi NavataCore.h).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#include "NavataCore.h"
#include "navata/Library.h"
#include "navata/Wav.h"
#include "navata/Effects.h"
#include "navata/Fft.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "Account.h"
#include "navata/Acoustics.h"
#include "navata/Json.h"
#include "navata/Platform.h"

namespace navata {

namespace {
double toDb(double lin) { return lin > 1e-12 ? 20.0 * std::log10(lin) : -240.0; }
void atomicMax(std::atomic<double>& a, double v) {
    double cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
}
double nowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ordine dei canali sul bus, per ogni famiglia di formati. Dentro NAVATA i canali sono sempre in ordine canonico
// (SMPTE per il surround, ACN/SN3D per l'Ambisonics, coppie dal fronte al retro per l'ottofonia); la DAW li puo'
// avere in un altro ordine (e per l'Ambisonics anche con un'altra normalizzazione).
enum { kFamStereo, kFamQuad, kFamSurround, kFamOcto, kFamAmbi, kFamDiscrete, kFamNone };
struct OrderDef { const char* key; const char* name; int fam; };
const OrderDef kOrderDefs[] = {
    {"smpte", "SMPTE / ITU", kFamSurround}, {"film", "Film / Pro Tools", kFamSurround}, {"dts", "DTS", kFamSurround}, {"aac", "AAC / MPEG", kFamSurround},
    {"ambix", "AmbiX (ACN / SN3D)", kFamAmbi}, {"n3d", "ACN / N3D", kFamAmbi}, {"fuma", "FuMa (B-format)", kFamAmbi},
    {"lr", "L R", kFamStereo}, {"rl", "R L (swapped)", kFamStereo},
    {"quad", "L R Ls Rs", kFamQuad}, {"quadring", "Ring: L R Rs Ls", kFamQuad},
    {"octpairs", "Pairs, front to back", kFamOcto}, {"octcw", "Ring, clockwise", kFamOcto}, {"octccw", "Ring, counter-clockwise", kFamOcto},
    {"fwd", "1 to N", kFamDiscrete}, {"rev", "N to 1 (reversed)", kFamDiscrete},
};
constexpr int kNumOrders = int(sizeof(kOrderDefs) / sizeof(kOrderDefs[0]));
const char* orderKey(int o) { return kOrderDefs[o >= 0 && o < kNumOrders ? o : 0].key; }
int orderFromKey(const std::string& key) {
    for (int o = 0; o < kNumOrders; ++o) if (key == kOrderDefs[o].key) return o;
    return 0;
}
int famOf(const Layout& l) {
    switch (l.fmt) {
        case Fmt::Stereo: return kFamStereo;
        case Fmt::Quad: return kFamQuad;
        case Fmt::S51: case Fmt::S71: case Fmt::S714: return kFamSurround;
        case Fmt::Octo: return kFamOcto;
        case Fmt::Ambi1: case Fmt::Ambi2: case Fmt::Ambi3: return kFamAmbi;
        case Fmt::Discrete: return kFamDiscrete;
        default: return kFamNone;
    }
}
// ordine effettivo per quel formato: quello scelto se e' della stessa famiglia, altrimenti il primo della famiglia
int effectiveOrder(int o, int fam) {
    if (o >= 0 && o < kNumOrders && kOrderDefs[o].fam == fam) return o;
    for (int k = 0; k < kNumOrders; ++k) if (kOrderDefs[k].fam == fam) return k;
    return -1;
}
// perm[c] = canale del bus che porta il canale canonico c; gain[c]: canonico = bus * gain (in ingresso)
struct IoMap {
    int perm[16];
    float gain[16];
    bool identity = true;
};
void buildMap(int o, const Layout& l, int n, IoMap& m) {
    for (int c = 0; c < 16; ++c) { m.perm[c] = c; m.gain[c] = 1.f; }
    m.identity = true;
    const int fam = famOf(l), eo = effectiveOrder(o, fam);
    if (eo < 0) return;
    const std::string k = kOrderDefs[eo].key;
    auto setPerm = [&](const int* p, int len) { for (int c = 0; c < n && c < len; ++c) m.perm[c] = p[c]; };
    static const int film51[6] = {0, 2, 1, 5, 3, 4}, dts51[6] = {0, 1, 4, 5, 2, 3}, aac51[6] = {1, 2, 0, 5, 3, 4};
    static const int film71[12] = {0, 2, 1, 7, 3, 4, 5, 6, 8, 9, 10, 11}, dts71[12] = {0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 10, 11};
    static const int aac71[12] = {1, 2, 0, 7, 3, 4, 5, 6, 8, 9, 10, 11};
    static const int fumaPerm[16] = {0, 2, 3, 1, 8, 6, 4, 5, 7, 15, 13, 11, 9, 10, 12, 14};
    // SN3D = FuMa x fattore (W: 1/sqrt(2) in FuMa; ordini 2 e 3 normalizzati al massimo)
    static const float fumaGain[16] = {1.41421356f, 1, 1, 1, 0.8660254f, 0.8660254f, 1, 0.8660254f, 0.8660254f,
                                       0.79056942f, 0.74535599f, 0.84327404f, 1, 0.84327404f, 0.74535599f, 0.79056942f};
    static const int rl[2] = {1, 0}, quadRing[4] = {0, 1, 3, 2};
    static const int octCw[8] = {0, 1, 7, 2, 6, 3, 5, 4}, octCcw[8] = {0, 7, 1, 6, 2, 5, 3, 4};
    if (fam == kFamSurround) {
        if (k == "film") setPerm(n == 6 ? film51 : film71, n == 6 ? 6 : 12);
        else if (k == "dts") setPerm(n == 6 ? dts51 : dts71, n == 6 ? 6 : 12);
        else if (k == "aac") setPerm(n == 6 ? aac51 : aac71, n == 6 ? 6 : 12);
    } else if (fam == kFamAmbi) {
        if (k == "fuma") { setPerm(fumaPerm, 16); for (int c = 0; c < n && c < 16; ++c) m.gain[c] = fumaGain[c]; }
        else if (k == "n3d") for (int c = 0; c < n && c < 16; ++c) m.gain[c] = float(1.0 / std::sqrt(2.0 * std::floor(std::sqrt(c + 1e-9)) + 1.0));
    } else if (fam == kFamStereo && k == "rl") setPerm(rl, 2);
    else if (fam == kFamQuad && k == "quadring") setPerm(quadRing, 4);
    else if (fam == kFamOcto && k == "octcw") setPerm(octCw, 8);
    else if (fam == kFamOcto && k == "octccw") setPerm(octCcw, 8);
    else if (fam == kFamDiscrete && k == "rev") for (int c = 0; c < n; ++c) m.perm[c] = n - 1 - c;
    for (int c = 0; c < n; ++c) if (m.perm[c] != c || m.gain[c] != 1.f) m.identity = false;
}
// nomi dei canali in ordine canonico
std::vector<std::string> channelNames(const Layout& l, int n) {
    std::vector<std::string> v;
    auto from = [&](std::initializer_list<const char*> a) { for (const char* x : a) v.push_back(x); };
    switch (l.fmt) {
        case Fmt::Mono: from({"M"}); break;
        case Fmt::Stereo: from({"L", "R"}); break;
        case Fmt::Quad: from({"L", "R", "Ls", "Rs"}); break;
        case Fmt::S51: from({"L", "R", "C", "LFE", "Ls", "Rs"}); break;
        case Fmt::S71: from({"L", "R", "C", "LFE", "Ls", "Rs", "Lrs", "Rrs"}); break;
        case Fmt::S714: from({"L", "R", "C", "LFE", "Ls", "Rs", "Lrs", "Rrs", "Ltf", "Rtf", "Ltr", "Rtr"}); break;
        case Fmt::Octo: from({"L22", "R22", "L67", "R67", "L112", "R112", "L157", "R157"}); break;
        case Fmt::Ambi1: case Fmt::Ambi2: case Fmt::Ambi3: from({"W", "Y", "Z", "X", "V", "T", "R", "S", "U", "Q", "O", "M", "K", "L", "N", "P"}); break;
        default: break;
    }
    v.resize(size_t(n));
    for (int c = 0; c < n; ++c) if (v[size_t(c)].empty()) v[size_t(c)] = std::to_string(c + 1);
    return v;
}
std::string b64(const unsigned char* d, size_t len) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    o.reserve((len + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < len; i += 3) {
        const unsigned v = unsigned(d[i]) << 16 | unsigned(d[i + 1]) << 8 | d[i + 2];
        o += T[v >> 18]; o += T[(v >> 12) & 63]; o += T[(v >> 6) & 63]; o += T[v & 63];
    }
    if (i < len) {
        const unsigned v = unsigned(d[i]) << 16 | (i + 1 < len ? unsigned(d[i + 1]) << 8 : 0u);
        o += T[v >> 18]; o += T[(v >> 12) & 63];
        o += i + 1 < len ? T[(v >> 6) & 63] : '=';
        o += '=';
    }
    return o;
}

std::string documentsDir() {
    if (const char* e = std::getenv("FCP_NAVATA_DOCS")) return e;
#ifdef _WIN32
    if (const char* u = std::getenv("USERPROFILE")) return std::string(u) + "/Documents";
    return ".";
#else
    if (const char* h = std::getenv("HOME")) return std::string(h) + "/Documents";
    return ".";
#endif
}
std::string q(const std::string& s) { return JsonWriter::quote(s); }
void anchor() {}
}  // namespace

NavataCore::NavataCore(const std::string& format) : format_(format), link_(std::make_shared<UiLink>()) {
    RevParams def;
    for (int i = 0; i < kNumParams; ++i) vals_[i].store(def[i]);
    link_->core = this;
    account::startupOnce(versionTag());
    timer_ = std::thread([this] { timerLoop(); });
}

NavataCore::~NavataCore() {
    {
        std::lock_guard<std::mutex> g(link_->m);
        link_->core = nullptr;
    }
    running_.store(false);
    if (timer_.joinable()) timer_.join();
    delete nextEngine_.exchange(nullptr);
    delete oldEngine_.exchange(nullptr);
}

std::string NavataCore::versionTag() const { return std::string(kNavataVersion) + " (" + format_ + ")"; }

RevParams NavataCore::snapshot() const {
    RevParams p;
    for (int i = 0; i < kNumParams; ++i) p[i] = vals_[i].load(std::memory_order_relaxed);
    return p;
}

double NavataCore::tailSeconds() const {
    const RevParams p = snapshot();
    double t = p[rPreDelay] / 1000.0 + 0.3;
    const int eng = int(p[rEngine]);
    if (eng != kAlgo) {
        std::lock_guard<std::mutex> g(cfgMx_);
        t += ir_ && !ir_->ch.empty() ? double(ir_->ch[0].size()) / ir_->fs * std::max(1.0, p[rIrDecay]) * p[rIrSize] / 100.0 : 3.0;
        if (p[rIrParts] > 0.5) t += std::max(p[rIrEarlyDelay], p[rIrTailDelay]) / 1000.0;
    }
    if (eng != kIr) t += std::min(30.0, p[rDecay]) * 1.3;   // ALGO, e in HYBRID l'algoritmo dopo (o accanto) la stanza
    t += fxTailSeconds(p, bpm_.load(std::memory_order_relaxed));
    return std::min(60.0, t);
}

// ---------------------------------------------------------------- audio
void NavataCore::prepare(double fs, int maxBlock, int channels) {
    std::lock_guard<std::mutex> g(cfgMx_);
    fs_ = fs > 0 ? fs : 48000;
    maxBlock_ = std::max(16, maxBlock);
    nch_ = std::clamp(channels, 1, kMaxCh);
    const Layout lay = fmtKey_ == "auto" ? layoutFor(nch_) : layoutFromKey(fmtKey_, nch_);
    delete nextEngine_.exchange(nullptr);
    delete oldEngine_.exchange(nullptr);
    const RevParams p = snapshot();
    engine_ = std::make_unique<Reverb>();
    engine_->setParams(p);
    engine_->prepare(fs_, lay, maxBlock_);
    if (refreshIr(lay)) irChanged_.store(true);
    builtKey_ = Reverb::buildKey(p, ir_.get(), fs_, lay);
    if (auto c = Reverb::build(p, ir_.get(), fs_, lay, true)) engine_->offer(std::move(c));
    latest_ = engine_.get();
    latestLayout_ = lay;
    fmtDirty_.store(false);
    work_.assign(size_t(nch_) * size_t(maxBlock_), 0.f);
    ptr_.assign(size_t(nch_), nullptr);
    for (int c = 0; c < nch_; ++c) ptr_[size_t(c)] = work_.data() + size_t(c) * size_t(maxBlock_);
    ringIn_.assign(size_t(nch_) * kRing, 0.f);
    ringOut_.assign(size_t(nch_) * kRing, 0.f);
    ringR_ = ringW_.load();
    wMin_.assign(size_t(nch_) * 2, 1e9f); wMax_.assign(size_t(nch_) * 2, -1e9f); wCount_ = 0;
    mapEng_ = nullptr;
    appliedGen_ = gen_.load();
    curveGen_ = 0;
    layoutPending_.store(true);  // lo manda l'orologio: qui il lucchetto cfgMx_ e' gia' preso
}

void NavataCore::reset() { if (engine_) engine_->reset(); }

void NavataCore::process(const float* const* in, float* const* out, int nch, int n) {
    if (n <= 0) return;
    if (nch != nch_ || work_.empty() || !engine_) {
        for (int c = 0; c < nch; ++c) if (out[c] != in[c]) std::memmove(out[c], in[c], size_t(n) * sizeof(float));
        return;
    }
    if (offline_.load(std::memory_order_relaxed)) syncOffline();
    // motore nuovo (cambio di formato): scambio al volo, il vecchio lo libera il thread del nucleo
    if (oldEngine_.load(std::memory_order_acquire) == nullptr) {
        if (Reverb* ne = nextEngine_.exchange(nullptr)) {
            Reverb* old = engine_.release();
            engine_.reset(ne);
            oldEngine_.store(old, std::memory_order_release);
            appliedGen_ = 0;
        }
    }
    Reverb& eng = *engine_;
    {
        const int oi = inOrder_.load(std::memory_order_relaxed), oo = outOrder_.load(std::memory_order_relaxed);
        if (oi != mapInKey_ || oo != mapOutKey_ || mapEng_ != &eng) {
            IoMap a, b;
            buildMap(oi, eng.layout(), nch_, a);
            buildMap(oo, eng.layout(), nch_, b);
            for (int c = 0; c < kMaxCh; ++c) { permIn_[c] = a.perm[c]; gainIn_[c] = a.gain[c]; permOut_[c] = b.perm[c]; gainOut_[c] = 1.f / b.gain[c]; }
            idIn_ = a.identity; idOut_ = b.identity;
            mapInKey_ = oi; mapOutKey_ = oo; mapEng_ = &eng;
        }
    }
    const bool scope = uiOpen_.load(std::memory_order_relaxed) && scopeOn_.load(std::memory_order_relaxed) && !ringIn_.empty();
    for (int done = 0; done < n;) {
        const int len = std::min(n - done, maxBlock_);
        const unsigned g = gen_.load(std::memory_order_acquire);
        if (g != appliedGen_) { eng.setParams(snapshot()); appliedGen_ = g; }
        const bool locked = !account::unlocked();
        locked_.store(locked, std::memory_order_relaxed);
        for (int c = 0; c < nch_; ++c) {
            float* d = ptr_[size_t(c)];
            const float* s = in[permIn_[c]] + done;
            if (idIn_ || gainIn_[c] == 1.f) std::memcpy(d, s, size_t(len) * sizeof(float));
            else { const float k = gainIn_[c]; for (int i = 0; i < len; ++i) d[i] = s[i] * k; }
        }
        const unsigned long long w0 = ringW_.load(std::memory_order_relaxed);
        if (scope)
            for (int c = 0; c < nch_; ++c) {
                float* r = ringIn_.data() + size_t(c) * kRing;
                const float* x = ptr_[size_t(c)];
                for (int i = 0; i < len; ++i) r[(w0 + unsigned(i)) & (kRing - 1)] = x[i];
            }
        eng.setBypass(locked || hostBypass_.load(std::memory_order_relaxed));
        eng.setTempo(bpm_.load(std::memory_order_relaxed));
        eng.process(ptr_.data(), len);
        if (scope) {
            for (int c = 0; c < nch_; ++c) {
                float* r = ringOut_.data() + size_t(c) * kRing;
                const float* x = ptr_[size_t(c)];
                for (int i = 0; i < len; ++i) r[(w0 + unsigned(i)) & (kRing - 1)] = x[i];
            }
            ringW_.store(w0 + unsigned(len), std::memory_order_release);
        }
        for (int c = 0; c < nch_; ++c) {
            float* d = out[permOut_[c]] + done;
            const float* s = ptr_[size_t(c)];
            if (idOut_ || gainOut_[c] == 1.f) std::memcpy(d, s, size_t(len) * sizeof(float));
            else { const float k = gainOut_[c]; for (int i = 0; i < len; ++i) d[i] = s[i] * k; }
        }
        const RevMeters m = eng.meters();
        atomicMax(inPk_, std::pow(10.0, m.inPeakDb / 20.0));
        atomicMax(outPk_, std::pow(10.0, m.outPeakDb / 20.0));
        atomicMax(wetPk_, std::pow(10.0, m.wetPeakDb / 20.0));
        duck_.store(m.duckDb, std::memory_order_relaxed);
        conv_.store(m.convActive, std::memory_order_relaxed);
        done += len;
    }
}

// ---------------------------------------------------------------- parametri
void NavataCore::setParamFromHost(int i, double v) {
    if (i < 0 || i >= kNumParams || !std::isfinite(v)) return;
    const ParamInfo& pi = paramInfo(i);
    v = std::clamp(v, pi.min, pi.max);
    if (pi.steps > 1) v = std::round(v);
    if (vals_[i].load(std::memory_order_relaxed) == v) return;
    vals_[i].store(v, std::memory_order_relaxed);
    gen_.fetch_add(1, std::memory_order_release);
    hostGen_.fetch_add(1, std::memory_order_relaxed);
}

void NavataCore::setFromUi(int i, double v) {
    if (i < 0 || i >= kNumParams || !std::isfinite(v)) return;
    const ParamInfo& pi = paramInfo(i);
    v = std::clamp(v, pi.min, pi.max);
    if (pi.steps > 1) v = std::round(v);
    vals_[i].store(v, std::memory_order_relaxed);
    gen_.fetch_add(1, std::memory_order_release);
    if (onParamFromUi) onParamFromUi(i, v);
}

// ---------------------------------------------------------------- stato
std::string NavataCore::saveState() const {
    std::string s = std::string("{\"product\":\"navata\",\"version\":\"") + kNavataVersion + "\",\"params\":{";
    for (int i = 0; i < kNumParams; ++i) {
        char b[80];
        std::snprintf(b, sizeof b, "%s\"%s\":%.10g", i ? "," : "", paramInfo(i).id, vals_[i].load());
        s += b;
    }
    s += std::string("},\"inOrder\":\"") + orderKey(inOrder_.load()) + "\",\"outOrder\":\"" + orderKey(outOrder_.load()) + "\",\"bypass\":" +
         (hostBypass_.load() ? "true" : "false");
    {
        std::lock_guard<std::mutex> g(cfgMx_);
        s += ",\"format\":" + q(fmtKey_);
        if (!irPath_.empty()) s += ",\"ir\":{\"path\":" + q(irPath_) + ",\"name\":" + q(ir_ ? ir_->name : std::string());
        if (!irPath_.empty()) {
            if (irChannels_ != "auto") s += ",\"channels\":" + q(irChannels_);
            const IrData::Place& pl = ir_ && ir_->place.count > 0 ? ir_->place : irPlace_;
            if (pl.count > 0) {
                char b[160];
                std::snprintf(b, sizeof b, ",\"place\":{\"count\":%d,\"loud\":%.10g,\"start\":%.10g}", pl.count, pl.loud, pl.start);
                s += b;
            }
            s += "}";
        }
    }
    {
        std::lock_guard<std::mutex> g(mx_);
        if (!uiJson_.empty()) s += ",\"ui\":" + uiJson_;
    }
    return s + "}";
}

bool NavataCore::loadState(const std::string& json) {
    JsonValue v;
    std::string err;
    if (!JsonValue::parse(json, v, err) || v.type != JsonValue::Object) return false;
    const JsonValue* ps = v.get("params");
    RevParams def;
    for (int i = 0; i < kNumParams; ++i) {
        double x = def[i];
        if (ps && ps->type == JsonValue::Object) x = ps->number(paramInfo(i).id, def[i]);
        const ParamInfo& pi = paramInfo(i);
        x = std::clamp(x, pi.min, pi.max);
        if (pi.steps > 1) x = std::round(x);
        vals_[i].store(x);
    }
    inOrder_.store(orderFromKey(v.string("inOrder", "smpte")));
    outOrder_.store(orderFromKey(v.string("outOrder", "smpte")));
    if (const JsonValue* b = v.get("bypass")) hostBypass_.store(b->type == JsonValue::Bool && b->b);
    {
        std::lock_guard<std::mutex> g(mx_);
        const JsonValue* ui = v.get("ui");
        uiJson_ = ui && ui->type == JsonValue::Object ? jsonDump(*ui) : std::string();
    }
    {
        // risposta e formato subito (un bounce puo' partire appena caricato il progetto)
        std::lock_guard<std::mutex> g(cfgMx_);
        const std::string fk = v.string("format", "auto");
        if (fk != fmtKey_) { fmtKey_ = fk; if (engine_) fmtDirty_.store(true); }
        std::string path, channels = "auto";
        IrData::Place place;
        if (const JsonValue* ir = v.get("ir"); ir && ir->type == JsonValue::Object) {
            path = ir->string("path");
            channels = ir->string("channels", "auto");
            if (const JsonValue* pl = ir->get("place"); pl && pl->type == JsonValue::Object) {
                place.count = int(pl->number("count", 0)); place.loud = pl->number("loud", 0); place.start = pl->number("start", 0);
            }
        }
        const bool samePlace = place.count == irPlace_.count && place.loud == irPlace_.loud && place.start == irPlace_.start;
        irPlace_ = place;
        if (path != irPath_ || channels != irChannels_ || !samePlace) {
            irPath_ = path;
            irChannels_ = channels;
            ir_.reset();
            irError_.clear();
            if (!path.empty()) {
                std::string e2;
                ir_ = loadIr(path, e2, channels);
                if (!ir_) irError_ = e2.empty() ? "missing" : e2;
            }
        }
        if (engine_ && !fmtDirty_.load()) {
            refreshIr(latestLayout_);
            const RevParams p = snapshot();
            const std::string key = Reverb::buildKey(p, ir_.get(), fs_, latestLayout_);
            if (key != builtKey_ && latest_) {
                if (key.empty()) { latest_->dropConvolver(); builtKey_ = key; }
                else if (auto c = Reverb::build(p, ir_.get(), fs_, latestLayout_, true)) { latest_->replacePending(std::move(c)); builtKey_ = key; }
            }
        }
    }
    gen_.fetch_add(1, std::memory_order_release);
    hostGen_.fetch_add(1);
    if (uiOpen_.load()) { emitUi(); emitLayout(); emitIr(); }
    return true;
}

// ---------------------------------------------------------------- interfaccia
void NavataCore::emit(const std::string& json) {
    std::lock_guard<std::mutex> g(emitMx_);
    if (emit_) emit_(json);
}

void NavataCore::emitParams() {
    std::string s = "{\"type\":\"params\",\"values\":{";
    for (int i = 0; i < kNumParams; ++i) {
        char b[80];
        std::snprintf(b, sizeof b, "%s\"%s\":%.10g", i ? "," : "", paramInfo(i).id, vals_[i].load());
        s += b;
    }
    emit(s + "}}");
}

void NavataCore::emitLayout() {
    std::string key, fk;
    int nch;
    {
        std::lock_guard<std::mutex> g(cfgMx_);
        key = latestLayout_.key; fk = fmtKey_; nch = nch_;
    }
    std::string s = std::string("{\"type\":\"layout\",\"key\":") + q(key) + ",\"name\":" + q(layoutName(key)) + ",\"chosen\":" + q(fk) +
                    ",\"channels\":" + std::to_string(nch) + ",\"choices\":[";
    bool first = true;
    for (const auto& k : layoutKeys(nch)) { s += std::string(first ? "" : ",") + "{\"key\":" + q(k) + ",\"name\":" + q(layoutName(k)) + "}"; first = false; }
    // ordini possibili per questo formato, con la sequenza dei canali sul bus
    int nlay;
    Layout lay;
    {
        std::lock_guard<std::mutex> g(cfgMx_);
        lay = latestLayout_; nlay = nch_;
    }
    const int fam = famOf(lay), ei = effectiveOrder(inOrder_.load(), fam), eo = effectiveOrder(outOrder_.load(), fam);
    const auto names = channelNames(lay, nlay);
    auto mapJson = [&](int o) {
        IoMap m; buildMap(o, lay, nlay, m);
        std::string r = "[";
        for (int c = 0; c < nlay; ++c) r += (c ? "," : "") + std::to_string(m.perm[c]);
        return r + "]";
    };
    s += std::string("],\"inOrder\":\"") + (ei >= 0 ? orderKey(ei) : "") + "\",\"outOrder\":\"" + (eo >= 0 ? orderKey(eo) : "") + "\",\"names\":[";
    for (int c = 0; c < nlay; ++c) s += (c ? "," : "") + q(names[size_t(c)]);
    s += "],\"inMap\":" + mapJson(inOrder_.load()) + ",\"outMap\":" + mapJson(outOrder_.load()) + ",\"orders\":[";
    bool firstO = true;
    for (int o = 0; o < kNumOrders; ++o) {
        if (kOrderDefs[o].fam != fam) continue;
        IoMap m; buildMap(o, lay, nlay, m);
        std::vector<std::string> bus(static_cast<size_t>(nlay));
        for (int c = 0; c < nlay; ++c) if (m.perm[c] >= 0 && m.perm[c] < nlay) bus[size_t(m.perm[c])] = names[size_t(c)];
        std::string seq;
        for (int c = 0; c < nlay; ++c) seq += (c ? " " : "") + bus[size_t(c)];
        s += std::string(firstO ? "" : ",") + "{\"key\":\"" + kOrderDefs[o].key + "\",\"name\":" + q(kOrderDefs[o].name) + ",\"seq\":" + q(seq) + "}";
        firstO = false;
    }
    emit(s + "]}");
}

void NavataCore::emitUi() {
    std::string ui;
    {
        std::lock_guard<std::mutex> g(mx_);
        ui = uiJson_;
    }
    if (!ui.empty()) emit("{\"type\":\"ui\",\"data\":" + ui + "}");
}

void NavataCore::emitIr() {
    std::string s;
    {
        std::lock_guard<std::mutex> g(cfgMx_);
        s = "{\"type\":\"ir\",\"loaded\":" + std::string(ir_ ? "true" : "false") + ",\"path\":" + q(irPath_) + ",\"error\":" + q(irError_);
        if (ir_) {
            char b[300];
            std::snprintf(b, sizeof b, ",\"rt\":%.3f,\"sources\":%d,\"mics\":%d,\"seconds\":%.3f,\"fs\":%.0f,\"rtBand\":[", ir_->rt, ir_->sources,
                          ir_->mics, ir_->ch.empty() ? 0.0 : double(ir_->ch[0].size()) / ir_->fs, ir_->fs);
            s += b;
            for (int k = 0; k < kBands; ++k) { std::snprintf(b, sizeof b, "%s%.3f", k ? "," : "", ir_->rtBand[k]); s += b; }
            const auto& pl = ir_->place;
        std::snprintf(b, sizeof b, "],\"mixMs\":%.1f,\"onsetMs\":%.2f,\"placeCount\":%d,\"placeMs\":%.2f,\"placeDb\":%.2f", ir_->mixMs, ir_->onsetMs, pl.count,
                      pl.count > 0 ? ir_->onsetMs + 1000.0 * (pl.lead - pl.start) : 0.0, pl.count > 0 ? pl.ownDb : 0.0);
        s += b;
        s += ",\"fileChannels\":" + std::to_string(ir_->fileChannels) + ",\"routing\":" + q(ir_->routing) + ",\"channels\":" + q(irChannels_) +
             ",\"ambisonic\":" + (ir_->ambisonic ? "true" : "false") + ",\"name\":" + q(ir_->name);
        } else if (!irPath_.empty()) {
            std::string base = irPath_;
            const size_t sl = base.find_last_of("/\\");
            if (sl != std::string::npos) base = base.substr(sl + 1);
            s += ",\"name\":" + q(base);
        }
    }
    emit(s + "}");
}

void NavataCore::attachUi(std::function<void(const std::string&)> fn) {
    {
        std::lock_guard<std::mutex> g(emitMx_);
        emit_ = std::move(fn);
    }
    hostGenSent_ = hostGen_.load();
    emitParams();
    emitUi();
    emitLayout();
    emitIr();
    curveGen_ = 0;
    uiOpen_.store(true);
}

void NavataCore::detachUi() {
    uiOpen_.store(false);
    std::lock_guard<std::mutex> g(emitMx_);
    emit_ = nullptr;
}

void NavataCore::handle(const std::string& json) {
    JsonValue v;
    std::string err;
    if (!JsonValue::parse(json, v, err) || v.type != JsonValue::Object) return;
    const std::string type = v.string("type");
    if (type == "set") {
        setFromUi(paramIndex(v.string("id")), v.number("value", 0));
    } else if (type == "begin" || type == "end") {
        const int i = paramIndex(v.string("id"));
        if (i >= 0 && onGesture) onGesture(i, type == "begin");
    } else if (type == "ui") {
        const JsonValue* d = v.get("data");
        if (d && d->type == JsonValue::Object) {
            std::lock_guard<std::mutex> g(mx_);
            uiJson_ = jsonDump(*d);
        }
    } else if (type == "scope") {
        scopeOn_.store(v.get("on") ? (v.get("on")->type == JsonValue::Bool ? v.get("on")->b : v.number("on", 1) > 0.5) : true);
    } else if (type == "order") {
        if (v.get("in")) inOrder_.store(orderFromKey(v.string("in")));
        if (v.get("out")) outOrder_.store(orderFromKey(v.string("out")));
        emitLayout();
    } else if (type == "format") {
        const std::string k = v.string("key", "auto");
        std::lock_guard<std::mutex> g(cfgMx_);
        const auto ks = layoutKeys(nch_);
        if (k == "auto" || std::find(ks.begin(), ks.end(), k) != ks.end()) { fmtKey_ = k; fmtDirty_.store(true); }
    } else if (type == "loadIr") {
        std::lock_guard<std::mutex> g(mx_);
        irPending_ = v.string("path");
        irPendingCh_ = v.string("channels", "auto");
        irRequest_.store(true);
    } else if (type == "irChannels") {   // canali di un file a 4: si rilegge lo stesso file con la scelta fatta
        std::string path;
        { std::lock_guard<std::mutex> g(cfgMx_); path = irPath_; }
        if (path.empty()) return;
        std::lock_guard<std::mutex> g(mx_);
        irPending_ = path;
        irPendingCh_ = v.string("key", "auto");
        irRequest_.store(true);
    } else if (type == "clearIr") {
        clearRequest_.store(true);
    } else if (type == "listIrs") {
        listRequest_.store(true);
    } else if (type == "curve") {
        curveGen_ = 0;
    }
}

bool NavataCore::waitIdle(double seconds) {
    const double end = nowSec() + seconds;
    while (nowSec() < end) {
        bool idle = !irRequest_.load() && !fmtDirty_.load() && !clearRequest_.load() && !busy_.load();
        if (idle) {
            std::lock_guard<std::mutex> g(cfgMx_);
            idle = Reverb::buildKey(snapshot(), ir_.get(), fs_, latestLayout_) == builtKey_;
        }
        if (idle) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

// ---------------------------------------------------------------- lavoro del nucleo
void NavataCore::listIrs() {
    namespace fs = std::filesystem;
    std::string s = "{\"type\":\"irs\",\"items\":[";
    int count = 0;
    auto add = [&](const std::string& group, const std::string& name, const std::string& path) {
        if (count >= 800) return;
        s += std::string(count ? "," : "") + "{\"group\":" + q(group) + ",\"name\":" + q(name) + ",\"path\":" + q(path) + "}";
        ++count;
    };
    auto scan = [&](const std::string& root, const std::string& group, bool measures) {
        std::error_code ec;
        const fs::path rp = platform::fsPath(root);
        if (!fs::is_directory(rp, ec)) return;
        std::vector<std::pair<std::string, std::string>> found;
        for (auto it = fs::recursive_directory_iterator(rp, fs::directory_options::skip_permission_denied, ec);
             it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            if (it.depth() > 4) { it.disable_recursion_pending(); continue; }
            if (!it->is_regular_file(ec)) continue;
            std::string fn = it->path().filename().u8string();
            std::string low = fn;
            for (auto& c : low) c = char(std::tolower((unsigned char)c));
            if (measures ? low != "ir.wav" : !navata::isAudioPath(low)) continue;
            const fs::path rel = fs::relative(it->path(), rp, ec);
            std::string name = rel.u8string();
            if (measures) name = rel.parent_path().u8string();
            else name = name.substr(0, name.size() - it->path().extension().u8string().size());
            for (auto& c : name) if (c == '\\') c = '/';
            size_t p;
            while ((p = name.find('/')) != std::string::npos) name.replace(p, 1, " - ");
            found.push_back({name, it->path().u8string()});
        }
        std::sort(found.begin(), found.end());
        for (auto& f : found) add(group, f.first, f.second);
    };
    const std::string docs = documentsDir() + "/FCP NAVATA";
    // libreria NAVATA: stanze calcolate dal plugin (navata:<id>), per categoria
    for (const auto& it : libraryItems()) {
        if (count >= 800) break;
        s += std::string(count ? "," : "") + "{\"group\":\"NAVATA\",\"name\":" + q(it.name) + ",\"nameIt\":" + q(it.nameIt) + ",\"cat\":" + q(it.cat) +
             ",\"catIt\":" + q(it.catIt) + ",\"info\":" + q(it.info) + ",\"infoIt\":" + q(it.infoIt) + ",\"path\":" + q("navata:" + it.id) + "}";
        ++count;
    }
    scan(docs + "/Misure", "MISURA", true);
    scan(docs + "/IR", "IR", false);
    // libreria di fabbrica accanto all'interfaccia del plugin (Resources/ir)
    const std::string mod = platform::modulePath((const void*)&anchor);
    if (!mod.empty()) {
        std::string res = platform::dirOf(platform::dirOf(mod)) + "/Resources/ir";
        scan(res, "NAVATA", false);
    }
    emit(s + "]}");
}

void NavataCore::computeCurve(const RevParams& p0) {
    RevParams p = p0;
    p[rMix] = 100; p[rActive] = 1; p[rFreeze] = 0; p[rDuck] = 0; p[rOutput] = 0; p[rSpecFreeze] = 0; p[rEchoDuck] = 0;
    std::vector<float> h;
    double fs = 32000;
    if (int(p[rEngine]) != kAlgo) {
        const bool hybrid = int(p[rEngine]) == kHybrid;
        std::shared_ptr<IrData> ir;
        {
            std::lock_guard<std::mutex> g(cfgMx_);
            ir = ir_;
        }
        if (!ir) { emit("{\"type\":\"curve\",\"empty\":true}"); return; }
        fs = ir->fs;
        if (hybrid || p[rEchoOn] > 0.5 || p[rSpecOn] > 0.5) {   // HYBRID, eco o spectral: la risposta completa, calcolata
            const double irS = (ir->ch.empty() ? 1.0 : double(ir->ch[0].size()) / ir->fs * p[rIrLength] / 100.0 * std::max(1.0, p[rIrDecay])) * p[rIrSize] / 100.0;
            const double len = std::clamp(irS + (hybrid ? p[rDecay] * 1.4 : 0.0) + p[rPreDelay] / 1000.0 + 0.2 + fxTailSeconds(p, bpm_.load()) * 0.5, 0.6, 12.0);
            std::vector<std::vector<float>> ch(2, std::vector<float>(size_t(len * fs), 0.f));
            ch[0][0] = ch[1][0] = 1.f;
            renderReverb(ch, fs, p, layoutFor(2), ir.get(), 512, bpm_.load());
            h = ch[0];
            for (size_t i = 0; i < h.size(); ++i) h[i] = 0.5f * (h[i] + ch[1][i]);
            h[0] = 0;
        } else {
            auto m = Reverb::shapedIr(p, ir.get(), fs, layoutFor(2));
            for (auto& row : m) for (auto& c : row) if (h.empty() && !c.empty()) h = c;
            const size_t pre = size_t(p[rPreDelay] / 1000.0 * fs);
            h.insert(h.begin(), pre, 0.f);
            if (h.size() > size_t(12 * fs)) h.resize(size_t(12 * fs));
        }
    } else {
        const double len = std::clamp(p[rDecay] * 1.6 + p[rPreDelay] / 1000.0 + 0.3 + fxTailSeconds(p, bpm_.load()) * 0.5, 0.6, 12.0);
        std::vector<std::vector<float>> ch(2, std::vector<float>(size_t(len * fs), 0.f));
        ch[0][0] = ch[1][0] = 1.f;
        renderReverb(ch, fs, p, layoutFor(2), nullptr, 512, bpm_.load());
        h = ch[0];
        for (size_t i = 0; i < h.size(); ++i) h[i] = 0.5f * (h[i] + ch[1][i]);
        h[0] = 0;  // il dry (mix 100 %: niente, ma per sicurezza)
    }
    if (h.empty()) { emit("{\"type\":\"curve\",\"empty\":true}"); return; }
    auto bands = octaveSplit(h, fs);
    const size_t blk = size_t(0.02 * fs);
    const size_t nb = h.size() / blk;
    std::vector<double> e[3];
    for (auto& v : e) v.assign(nb, 0.0);
    static const int grp[kBands] = {0, 0, 0, 0, 1, 1, 1, 2, 2, 2};
    for (int b = 1; b < kBands && b < int(bands.size()); ++b)
        for (size_t k = 0; k < nb * blk; ++k) e[grp[b]][k / blk] += double(bands[size_t(b)][k]) * bands[size_t(b)][k];
    double mx = 1e-30;
    for (auto& v : e) for (double x : v) mx = std::max(mx, x);
    std::string s = "{\"type\":\"curve\",\"dt\":0.02";
    const char* names[3] = {"low", "mid", "high"};
    for (int g = 0; g < 3; ++g) {
        s += std::string(",\"") + names[g] + "\":[";
        for (size_t k = 0; k < nb; ++k) {
            char b[32];
            std::snprintf(b, sizeof b, "%s%.1f", k ? "," : "", std::max(-90.0, 10 * std::log10(e[g][k] / mx + 1e-30)));
            s += b;
        }
        s += "]";
    }
    char b[96];
    std::snprintf(b, sizeof b, ",\"seconds\":%.3f}", double(h.size()) / fs);
    emit(s + b);
}

// La stanza giusta per il formato e per il livello scelto: in Ambisonics con Ambi Reflections su Directional le stanze della
// libreria si calcolano in 3o ordine; con IR Level su Place si cercano le altre posizioni dello stesso luogo.
bool NavataCore::refreshIr(const Layout& lay) {
    if (!ir_) return false;
    const RevParams p = snapshot();
    if (int(p[rEngine]) == kAlgo) return false;
    bool changed = false;
    if (libraryIsRoom(irPath_)) {
        const bool want = p[rErDir] > 0.5 && (lay.fmt == Fmt::Ambi1 || lay.fmt == Fmt::Ambi2 || lay.fmt == Fmt::Ambi3);
        if (want != ir_->ambisonic) {
            std::string e;
            if (auto n = loadIr(irPath_, e, "auto", want)) { ir_ = n; changed = true; }
        }
    }
    if (int(p[rIrLevel]) == lvPlace && ir_->place.count == 0) {
        auto n = std::make_shared<IrData>(*ir_);   // una copia: chi sta disegnando la curva puo' avere ancora l'altra
        findPlace(*n, &irPlace_);
        if (n->place.count > 0) { ir_ = n; changed = true; }
    }
    return changed;
}

NavataCore::Done NavataCore::applyPending(bool offline) {
    Done done;
    delete oldEngine_.exchange(nullptr);
    if (latest_) latest_->collect();
    if (clearRequest_.exchange(false)) { ir_.reset(); irPath_.clear(); irError_.clear(); irChannels_ = "auto"; irPlace_ = {}; done.ir = true; }
    if (irRequest_.exchange(false)) {
        std::string path, channels;
        {
            std::lock_guard<std::mutex> g2(mx_);
            path = irPending_; channels = irPendingCh_;
        }
        std::string e2;
        auto ir = loadIr(path, e2, channels);
        if (ir) { ir_ = ir; irPath_ = path; irChannels_ = channels; irPlace_ = {}; irError_.clear(); }
        else irError_ = e2.empty() ? "unreadable" : e2;
        done.ir = true;
    }
    if (engine_ && fmtDirty_.exchange(false)) {
        const Layout lay = fmtKey_ == "auto" ? layoutFor(nch_) : layoutFromKey(fmtKey_, nch_);
        if (refreshIr(lay)) done.ir = true;
        const RevParams p = snapshot();
        auto ne = std::make_unique<Reverb>();
        ne->setParams(p);
        ne->prepare(fs_, lay, maxBlock_);
        builtKey_ = Reverb::buildKey(p, ir_.get(), fs_, lay);
        if (auto c = Reverb::build(p, ir_.get(), fs_, lay, true)) ne->offer(std::move(c));
        latest_ = ne.get();
        latestLayout_ = lay;
        delete nextEngine_.exchange(ne.release());
        done.layout = true;
    }
    if (engine_ && latest_) {
        if (refreshIr(latestLayout_)) done.ir = true;
        const RevParams p = snapshot();
        const std::string key = Reverb::buildKey(p, ir_.get(), fs_, latestLayout_);
        // offline: si costruisce solo quando il motore puo' prenderlo subito (durante una dissolvenza si aspetta che finisca),
        // cosi' ogni render fa gli stessi passaggi negli stessi istanti
        if (key != builtKey_ && (offline ? latest_->canSwap() : !latest_->convolverPending())) {
            if (key.empty()) { latest_->dropConvolver(); builtKey_ = key; }
            else {
                auto c = Reverb::build(p, ir_.get(), fs_, latestLayout_, true);
                if (!c) { latest_->dropConvolver(); builtKey_ = key; }
                else if (offline) { latest_->replacePending(std::move(c)); builtKey_ = key; }
                else if (latest_->offer(std::move(c))) builtKey_ = key;
            }
        }
    }
    return done;
}

void NavataCore::syncOffline() {
    std::lock_guard<std::mutex> g(cfgMx_);
    offlineAt_.store(nowSec());
    const Done d = applyPending(true);
    if (d.ir) irChanged_.store(true);
    if (d.layout) layoutPending_.store(true);
}

void NavataCore::work() {
    busy_.store(true);
    bool sendIr = irChanged_.exchange(false), sendLayout = false;
    const bool doList = listRequest_.exchange(false);
    // durante un render offline ci pensa process(); se la DAW lascia il segno "offline" ma non sta esportando, si lavora qui
    if (!offline_.load() || nowSec() - offlineAt_.load() > 0.5) {
        std::lock_guard<std::mutex> g(cfgMx_);
        const Done d = applyPending(false);
        sendIr = sendIr || d.ir;
        sendLayout = d.layout;
    }
    if (sendLayout) curveGen_ = 0;
    if (sendIr) { emitIr(); curveGen_ = 0; }
    if (sendLayout) emitLayout();
    if (doList) listIrs();
    // curva di decadimento per il display (dopo 150 ms senza cambi)
    if (uiOpen_.load()) {
        const unsigned g = gen_.load();
        if (g != curveGen_) {
            if (curveAt_ == 0) curveAt_ = nowSec() + 0.15;
            else if (nowSec() >= curveAt_) {
                curveAt_ = 0;
                curveGen_ = g;
                computeCurve(snapshot());
            }
        }
    }
    busy_.store(false);
}

// ---------------------------------------------------------------- NAVATA SCOPE
// Ogni 33 ms, per ogni canale (ordine canonico) e per ingresso e uscita: colonne nuove della forma d'onda (10 s su
// 880 colonne), spettro attuale (160 righe da 20 Hz a 20 kHz, 0-255 = -110..0 dB), matrice di covarianza dei campioni
// nuovi (campo, correlazioni, diffusione), e gli ultimi campioni dei primi due canali per il goniometro.
void NavataCore::emitScope() {
    std::unique_lock<std::mutex> lk(cfgMx_, std::try_to_lock);
    if (!lk.owns_lock() || ringIn_.empty()) return;
    const int nch = nch_;
    const double fs = fs_;
    const unsigned long long w = ringW_.load(std::memory_order_acquire);
    if (w - ringR_ > (unsigned long long)(kRing / 2)) ringR_ = w - kRing / 4;
    const size_t n = size_t(std::min<unsigned long long>(w - ringR_, (unsigned long long)(fs * 0.5)));
    if (n == 0) return;
    const size_t mask = kRing - 1;
    const float* R[2] = {ringIn_.data(), ringOut_.data()};
    // forma d'onda: minimo e massimo per colonna
    const double spc = fs * 10.0 / 880.0;
    std::vector<float> wave;
    int cols = 0;
    if (wMin_.size() != size_t(nch) * 2) { wMin_.assign(size_t(nch) * 2, 1e9f); wMax_.assign(size_t(nch) * 2, -1e9f); wCount_ = 0; }
    for (size_t i = 0; i < n; ++i) {
        const size_t k = size_t(ringR_ + i) & mask;
        for (int sidx = 0; sidx < 2; ++sidx)
            for (int c = 0; c < nch; ++c) {
                const float x = R[sidx][size_t(c) * kRing + k];
                float& mn = wMin_[size_t(sidx * nch + c)];
                float& mx = wMax_[size_t(sidx * nch + c)];
                if (x < mn) mn = x;
                if (x > mx) mx = x;
            }
        if (++wCount_ >= spc) {
            wCount_ -= spc;
            for (size_t j = 0; j < wMin_.size(); ++j) { wave.push_back(wMin_[j]); wave.push_back(wMax_[j]); wMin_[j] = 1e9f; wMax_[j] = -1e9f; }
            ++cols;
        }
    }
    // covarianza dei campioni nuovi
    std::vector<float> cov(size_t(2 * nch * nch), 0.f);
    for (int sidx = 0; sidx < 2; ++sidx)
        for (int a = 0; a < nch; ++a)
            for (int b = a; b < nch; ++b) {
                const float* xa = R[sidx] + size_t(a) * kRing;
                const float* xb = R[sidx] + size_t(b) * kRing;
                double acc = 0;
                for (size_t i = 0; i < n; ++i) { const size_t k = size_t(ringR_ + i) & mask; acc += double(xa[k]) * xb[k]; }
                const float v = float(acc / double(n));
                cov[size_t(sidx * nch * nch + a * nch + b)] = v;
                cov[size_t(sidx * nch * nch + b * nch + a)] = v;
            }
    // spettri (finestra di Hann, ultimi N campioni)
    constexpr int kRows = 160;
    const size_t N = fs > 100000 ? 8192 : fs > 50000 ? 4096 : 2048;
    if (fftWin_.size() != N) {
        fftWin_.resize(N);
        for (size_t i = 0; i < N; ++i) fftWin_[i] = float(0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(N - 1)));
    }
    fftBuf_.resize(N);
    std::vector<unsigned char> spec(size_t(2 * nch * kRows), 0);
    const double norm = 4.0 / (double(N) * double(N) * 0.25);
    for (int sidx = 0; sidx < 2; ++sidx)
        for (int c = 0; c < nch; ++c) {
            const float* x = R[sidx] + size_t(c) * kRing;
            for (size_t i = 0; i < N; ++i) fftBuf_[i] = std::complex<double>(x[size_t(w - N + i) & mask] * fftWin_[i], 0.0);
            fft(fftBuf_, false);
            for (int row = 0; row < kRows; ++row) {
                const double f0 = 20.0 * std::pow(1000.0, double(row) / kRows), f1 = 20.0 * std::pow(1000.0, double(row + 1) / kRows);
                size_t b0 = size_t(f0 / fs * double(N)), b1 = std::max(b0 + 1, size_t(std::ceil(f1 / fs * double(N))));
                b1 = std::min(b1, N / 2);
                double pk = 0;
                for (size_t b = b0; b < b1; ++b) pk = std::max(pk, std::norm(fftBuf_[b]));
                const double db = 10.0 * std::log10(pk * norm + 1e-14);
                spec[size_t((sidx * nch + c) * kRows + row)] = (unsigned char)std::clamp((db + 110.0) / 110.0 * 255.0, 0.0, 255.0);
            }
        }
    // goniometro: primi due canali, al massimo 512 punti
    const int gc = std::min(2, nch);
    const size_t step = std::max<size_t>(1, n / 512);
    const size_t gm = n / step;
    std::vector<float> gon(size_t(2 * gc) * gm);
    for (int sidx = 0; sidx < 2; ++sidx)
        for (int c = 0; c < gc; ++c)
            for (size_t i = 0; i < gm; ++i) gon[(size_t(sidx * gc + c)) * gm + i] = R[sidx][size_t(c) * kRing + (size_t(ringR_ + i * step) & mask)];
    ringR_ = w;
    lk.unlock();
    std::string s = "{\"type\":\"scope\",\"sr\":" + std::to_string(int(fs)) + ",\"n\":" + std::to_string(nch) + ",\"rows\":" + std::to_string(kRows) +
                    ",\"cols\":" + std::to_string(cols) + ",\"gc\":" + std::to_string(gc) + ",\"gm\":" + std::to_string(gm) +
                    ",\"w\":\"" + b64(reinterpret_cast<const unsigned char*>(wave.data()), wave.size() * 4) +
                    "\",\"s\":\"" + b64(spec.data(), spec.size()) +
                    "\",\"c\":\"" + b64(reinterpret_cast<const unsigned char*>(cov.data()), cov.size() * 4) +
                    "\",\"g\":\"" + b64(reinterpret_cast<const unsigned char*>(gon.data()), gon.size() * 4) + "\"}";
    emit(s);
}

void NavataCore::timerLoop() {
    using clock = std::chrono::steady_clock;
    auto next = clock::now();
    while (running_.load()) {
        next += std::chrono::milliseconds(33);
        std::this_thread::sleep_until(next);
        if (clock::now() > next + std::chrono::milliseconds(200)) next = clock::now();
        work();
        if (!uiOpen_.load()) { inPk_.store(0); outPk_.store(0); wetPk_.store(0); continue; }
        const unsigned hg = hostGen_.load();
        if (hg != hostGenSent_) { hostGenSent_ = hg; emitParams(); }
        if (layoutPending_.exchange(false)) emitLayout();
        if (scopeOn_.load()) emitScope();
        char b[400];
        std::snprintf(b, sizeof b,
                      "{\"type\":\"meters\",\"m\":{\"inPeakDb\":%.2f,\"outPeakDb\":%.2f,\"wetPeakDb\":%.2f,\"duckDb\":%.2f,\"sr\":%d,"
                      "\"conv\":%s,\"locked\":%s}}",
                      toDb(inPk_.exchange(0)), toDb(outPk_.exchange(0)), toDb(wetPk_.exchange(0)), duck_.load(), int(fs_),
                      conv_.load() ? "true" : "false", locked_.load() ? "true" : "false");
        emit(b);
    }
}

}  // namespace navata
