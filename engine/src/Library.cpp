// FCP NAVATA - libreria di stanze NAVATA (vedi Library.h). Tutto calcolato qui: nessun file, nessuna misura di altri.
//
// Stanze: parallelepipedo L x W x H con un materiale per pavimento, soffitto e pareti (o una miscela di due).
//  - suono diretto e prime riflessioni con le sorgenti immagine (Allen e Berkley, 1979): ogni immagine ha, per banda
//    d'ottava, il prodotto dei coefficienti di riflessione delle pareti incontrate, 1/r e l'assorbimento dell'aria;
//    una parte dell'energia si diffonde a ogni riflessione (scatter) e i tempi si spostano un poco (superfici non lisce);
//  - coda diffusa: rumore per banda con la densita' di energia della teoria statistica, (4 pi c / V) e^(-13,8 t / T),
//    T di Eyring dai materiali e dall'aria. Le immagini lasciano il posto alla coda attorno al tempo di mescolamento
//    (circa sqrt(V) ms dopo il diretto), con energia costante;
//  - due microfoni omni distanziati: le immagini sono calcolate per ciascuno, la coda ha la coerenza di un campo
//    diffuso (sin(kd)/kd) fra i due.
// Piastre e molle: risposte degli algoritmi di NAVATA. Texture: rumore, grani e modi sintetici.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Library.h"
#include "navata/Acoustics.h"
#include "navata/Reverb.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <thread>

namespace navata {
namespace {

constexpr double kC = 343.0;        // m/s a 20 gradi
constexpr double kFs = 48000.0;
constexpr double kPiL = 3.14159265358979323846;

// ---------------------------------------------------------------- materiali (coefficienti di assorbimento 125 Hz-4 kHz)
enum Mat { mConcrete, mBrick, mPlaster, mStone, mMarble, mWoodThin, mWoodThick, mGlass, mTile, mCarpet, mCurtain,
           mAudience, mPews, mPanel, mMetal, mWater, mBooks, mSofa, kMats };
const double kAbs[kMats][6] = {
    {0.01, 0.01, 0.02, 0.02, 0.02, 0.03},   // cemento verniciato
    {0.03, 0.03, 0.03, 0.04, 0.05, 0.07},   // mattoni a vista
    {0.02, 0.02, 0.03, 0.04, 0.05, 0.05},   // intonaco su muratura
    {0.02, 0.02, 0.03, 0.04, 0.05, 0.05},   // pietra squadrata
    {0.01, 0.01, 0.01, 0.01, 0.02, 0.02},   // marmo
    {0.25, 0.15, 0.10, 0.08, 0.07, 0.07},   // pannelli di legno sottili (risuonano nei bassi)
    {0.12, 0.09, 0.07, 0.06, 0.06, 0.06},   // legno spesso, palco
    {0.30, 0.22, 0.17, 0.12, 0.07, 0.04},   // vetri
    {0.01, 0.01, 0.01, 0.01, 0.02, 0.02},   // piastrelle
    {0.02, 0.06, 0.14, 0.37, 0.60, 0.65},   // moquette
    {0.07, 0.31, 0.49, 0.75, 0.70, 0.60},   // tende pesanti
    {0.39, 0.57, 0.80, 0.94, 0.92, 0.87},   // pubblico seduto
    {0.10, 0.14, 0.17, 0.19, 0.19, 0.19},   // banchi di legno vuoti
    {0.30, 0.70, 0.90, 0.95, 0.90, 0.85},   // pannelli fonoassorbenti
    {0.02, 0.02, 0.03, 0.03, 0.03, 0.03},   // lamiera, acciaio
    {0.01, 0.01, 0.01, 0.015, 0.02, 0.025}, // acqua
    {0.30, 0.40, 0.40, 0.30, 0.30, 0.20},   // librerie piene
    {0.25, 0.35, 0.50, 0.60, 0.60, 0.55},   // divani, poltrone
};
// assorbimento dell'aria (dB/km, 20 gradi, 50 % di umidita') per le bande 31,5 Hz-16 kHz
const double kAirDbKm[kBands] = {0.02, 0.1, 0.44, 1.3, 2.7, 4.7, 8.2, 20, 69, 220};

struct Surf {
    Mat a, b = mConcrete;
    double fb = 0;   // parte del secondo materiale
    double alpha(int band) const {
        const int k = std::max(0, std::min(5, band - 2));
        return std::min(0.99, kAbs[a][k] * (1 - fb) + kAbs[b][k] * fb);
    }
};
struct Room {
    double L, W, H;
    Surf floor, ceil, walls;
    double sx, sy, sz;      // sorgente (frazioni di L, W, H)
    double mx, my, mz;      // centro della coppia di microfoni
    double spacing;         // m fra i microfoni (lungo W)
    double scatter;         // energia diffusa a ogni riflessione (0-0,6)
    double target;          // T a 500 Hz-1 kHz voluto (s): arredi, aperture e irregolarita' aggiungono assorbimento
};

enum Kind { kRoom, kAlgoCap, kTexture };
enum Tex { xSwell, xHaze, xSteel, xCloud };
struct AlgoCap { int type, machine; double decay, size, bass, treble, diffusion, attack, chorus; };
struct Recipe {
    const char* id; int cat; const char* name; const char* nameIt;
    Kind kind; Room room; AlgoCap algo; int tex;
};
const char* kCats[][2] = {{"Small Rooms", "Stanze piccole"}, {"Chambers", "Camere"}, {"Halls", "Sale"}, {"Churches", "Chiese"},
                          {"Large Spaces", "Grandi spazi"}, {"Plates & Springs", "Piastre e molle"}, {"Textures", "Texture"}};

constexpr AlgoCap kNoAlgo = {0, 0, 0, 0, 0, 0, 0, 0, 0};
constexpr Room kNoRoom = {1, 1, 1, {mConcrete}, {mConcrete}, {mConcrete}, .5, .5, .5, .5, .5, .5, 0, 0, 0};
#define ROOM(id, cat, en, it, L, W, H, fl, ce, wa, src, mic, sp, sc, T) {id, cat, en, it, kRoom, {L, W, H, fl, ce, wa, src, mic, sp, sc, T}, kNoAlgo, 0}
#define P3(a, b, c) a, b, c

const Recipe kRecipes[] = {
    // --- stanze piccole
    ROOM("vocal-booth", 0, "Vocal Booth", "Cabina voce", 2.2, 1.8, 2.4, (Surf{mCarpet}), (Surf{mPanel}), (Surf{mPanel, mWoodThin, 0.3}),
         P3(.35, .5, .62), P3(.62, .5, .62), 0.2, 0.3, 0.16),
    ROOM("wood-studio", 0, "Wood Studio", "Studio in legno", 7.5, 5.8, 3.4, (Surf{mWoodThick}), (Surf{mWoodThin, mPanel, 0.35}),
         (Surf{mWoodThin, mPanel, 0.25}), P3(.3, .45, .4), P3(.62, .52, .45), 0.4, 0.35, 0.5),
    ROOM("drum-room", 0, "Drum Room", "Sala batteria", 6.2, 5.0, 3.8, (Surf{mWoodThick}), (Surf{mPlaster, mPanel, 0.1}),
         (Surf{mBrick, mPanel, 0.12}), P3(.35, .5, .3), P3(.7, .5, .55), 1.2, 0.3, 0.75),
    ROOM("living-room", 0, "Living Room", "Soggiorno", 6.0, 4.5, 2.8, (Surf{mWoodThick, mCarpet, 0.4}), (Surf{mPlaster}),
         (Surf{mPlaster, mSofa, 0.22}), P3(.3, .4, .45), P3(.68, .55, .45), 0.35, 0.4, 0.5),
    ROOM("tiled-bathroom", 0, "Tiled Bathroom", "Bagno piastrellato", 3.2, 2.4, 2.7, (Surf{mTile}), (Surf{mPlaster}), (Surf{mTile, mGlass, 0.08}),
         P3(.3, .4, .55), P3(.65, .6, .5), 0.25, 0.15, 1.3),
    ROOM("stairwell", 0, "Stairwell", "Tromba delle scale", 4.0, 3.0, 14.0, (Surf{mStone}), (Surf{mPlaster}), (Surf{mPlaster, mConcrete, 0.4}),
         P3(.4, .4, .1), P3(.55, .55, .7), 0.4, 0.35, 2.6),
    // --- camere
    ROOM("echo-chamber", 1, "Echo Chamber", "Camera d'eco", 7.6, 4.9, 3.6, (Surf{mConcrete}), (Surf{mPlaster}), (Surf{mPlaster, mConcrete, 0.5}),
         P3(.15, .3, .5), P3(.85, .65, .55), 0.5, 0.45, 2.8),
    ROOM("stone-cellar", 1, "Stone Cellar", "Cantina in pietra", 12.0, 6.0, 3.6, (Surf{mStone}), (Surf{mStone}), (Surf{mStone, mWoodThick, 0.15}),
         P3(.25, .45, .4), P3(.7, .55, .45), 0.6, 0.5, 1.9),
    ROOM("concrete-bunker", 1, "Concrete Bunker", "Bunker di cemento", 10.0, 8.0, 4.0, (Surf{mConcrete}), (Surf{mConcrete}), (Surf{mConcrete}),
         P3(.3, .35, .4), P3(.72, .6, .45), 0.8, 0.25, 4.2),
    // --- sale
    ROOM("recital-hall", 2, "Recital Hall", "Sala da recital", 24.0, 15.0, 9.5, (Surf{mWoodThick, mAudience, 0.55}), (Surf{mPlaster}),
         (Surf{mWoodThick, mPlaster, 0.4}), P3(.12, .5, .2), P3(.55, .5, .3), 0.8, 0.45, 1.6),
    ROOM("concert-hall", 2, "Concert Hall", "Sala da concerto", 44.0, 25.0, 17.0, (Surf{mWoodThick, mAudience, 0.62}), (Surf{mPlaster, mWoodThick, 0.3}),
         (Surf{mWoodThick, mPlaster, 0.5}), P3(.1, .5, .15), P3(.5, .5, .25), 1.0, 0.5, 2.1),
    ROOM("large-hall", 2, "Large Hall", "Grande sala", 60.0, 34.0, 22.0, (Surf{mWoodThick, mAudience, 0.55}), (Surf{mPlaster}),
         (Surf{mPlaster, mWoodThick, 0.35}), P3(.1, .5, .15), P3(.55, .5, .2), 1.2, 0.5, 2.6),
    ROOM("opera-house", 2, "Opera House", "Teatro d'opera", 32.0, 24.0, 20.0, (Surf{mAudience, mWoodThick, 0.2}), (Surf{mPlaster, mWoodThin, 0.3}),
         (Surf{mWoodThin, mCurtain, 0.3}), P3(.12, .5, .1), P3(.6, .5, .3), 0.8, 0.55, 1.35),
    ROOM("wooden-theatre", 2, "Wooden Theatre", "Teatro in legno", 20.0, 14.0, 12.0, (Surf{mWoodThick, mAudience, 0.4}), (Surf{mWoodThin}),
         (Surf{mWoodThin, mCurtain, 0.12}), P3(.15, .5, .15), P3(.6, .5, .3), 0.7, 0.45, 1.2),
    // --- chiese
    ROOM("chapel", 3, "Chapel", "Cappella", 14.0, 7.0, 8.0, (Surf{mMarble, mPews, 0.3}), (Surf{mPlaster}), (Surf{mPlaster, mGlass, 0.12}),
         P3(.1, .5, .25), P3(.6, .5, .3), 0.6, 0.4, 2.4),
    ROOM("parish-church", 3, "Parish Church", "Chiesa parrocchiale", 34.0, 16.0, 14.0, (Surf{mMarble, mPews, 0.4}), (Surf{mPlaster}),
         (Surf{mPlaster, mGlass, 0.08}), P3(.08, .5, .2), P3(.55, .5, .25), 1.0, 0.45, 3.6),
    ROOM("stone-nave", 3, "Stone Nave", "Navata di pietra", 55.0, 18.0, 22.0, (Surf{mStone, mPews, 0.25}), (Surf{mStone}),
         (Surf{mStone, mGlass, 0.05}), P3(.06, .5, .15), P3(.5, .5, .2), 1.2, 0.5, 5.2),
    ROOM("cathedral", 3, "Cathedral", "Cattedrale", 95.0, 36.0, 30.0, (Surf{mMarble, mPews, 0.25}), (Surf{mStone}),
         (Surf{mStone, mGlass, 0.06}), P3(.08, .5, .15), P3(.55, .5, .2), 1.5, 0.55, 8),
    ROOM("crypt", 3, "Crypt", "Cripta", 16.0, 10.0, 4.5, (Surf{mStone}), (Surf{mStone}), (Surf{mStone}), P3(.2, .5, .35), P3(.7, .5, .4), 0.6, 0.6, 2.8),
    // --- grandi spazi
    ROOM("warehouse", 4, "Warehouse", "Magazzino", 40.0, 25.0, 9.0, (Surf{mConcrete}), (Surf{mMetal, mWoodThin, 0.3}),
         (Surf{mBrick, mGlass, 0.15}), P3(.2, .4, .2), P3(.6, .55, .25), 1.2, 0.35, 3),
    ROOM("parking-garage", 4, "Parking Garage", "Parcheggio sotterraneo", 60.0, 40.0, 2.8, (Surf{mConcrete}), (Surf{mConcrete}),
         (Surf{mConcrete}), P3(.3, .4, .4), P3(.55, .5, .45), 1.2, 0.3, 3.2),
    ROOM("hangar", 4, "Hangar", "Hangar", 80.0, 60.0, 20.0, (Surf{mConcrete}), (Surf{mMetal}), (Surf{mMetal, mGlass, 0.1}),
         P3(.2, .4, .1), P3(.55, .55, .15), 2.0, 0.4, 6.5),
    ROOM("cistern", 4, "Cistern", "Cisterna", 30.0, 20.0, 9.0, (Surf{mWater}), (Surf{mStone}), (Surf{mStone, mBrick, 0.3}),
         P3(.2, .4, .5), P3(.7, .6, .55), 1.0, 0.6, 6),
    ROOM("tunnel", 4, "Tunnel", "Galleria", 160.0, 6.0, 5.0, (Surf{mConcrete}), (Surf{mConcrete}), (Surf{mConcrete, mStone, 0.5}),
         P3(.05, .5, .3), P3(.12, .5, .35), 1.0, 0.3, 4),
    // --- piastre e molle (algoritmi di NAVATA)
    {"bright-plate", 5, "Bright Plate", "Piastra brillante", kAlgoCap, kNoRoom, {1, 0, 2.0, 50, 0.8, 1.35, 80, 0, 10}, 0},
    {"dark-plate", 5, "Dark Plate", "Piastra scura", kAlgoCap, kNoRoom, {1, 0, 3.2, 60, 1.1, 0.5, 85, 0, 10}, 0},
    {"short-plate", 5, "Short Plate", "Piastra corta", kAlgoCap, kNoRoom, {1, 0, 0.9, 30, 0.8, 1.1, 75, 0, 5}, 0},
    {"lahr-plate", 5, "LAHR 76 Plate", "Piastra LAHR 76", kAlgoCap, kNoRoom, {1, 1, 2.4, 55, 1.0, 0.9, 80, 0, 15}, 0},
    {"spring-tank", 5, "Spring Tank", "Vasca a molle", kAlgoCap, kNoRoom, {6, 0, 2.4, 50, 1.0, 1.0, 70, 0, 0}, 0},
    {"long-spring", 5, "Long Spring", "Molla lunga", kAlgoCap, kNoRoom, {6, 0, 4.0, 80, 1.2, 0.8, 70, 0, 0}, 0},
    // --- texture
    {"swell", 6, "Swell", "Onda", kTexture, kNoRoom, kNoAlgo, xSwell},
    {"grain-haze", 6, "Grain Haze", "Foschia di grani", kTexture, kNoRoom, kNoAlgo, xHaze},
    {"steel-tank", 6, "Steel Tank", "Serbatoio d'acciaio", kTexture, kNoRoom, kNoAlgo, xSteel},
    {"air-cloud", 6, "Air Cloud", "Nuvola d'aria", kTexture, kNoRoom, kNoAlgo, xCloud},
};
constexpr int kNumRecipes = int(sizeof(kRecipes) / sizeof(kRecipes[0]));

// ---------------------------------------------------------------- rumore (sempre uguale: la stanza non cambia)
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 1) {}
    double uni() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return double(s >> 11) * (1.0 / 9007199254740992.0); }
    double gauss() {
        const double u = std::max(1e-12, uni()), v = uni();
        return std::sqrt(-2 * std::log(u)) * std::cos(2 * kPiL * v);
    }
};
uint64_t hashId(const char* id) { uint64_t h = 1469598103934665603ull; for (; *id; ++id) h = (h ^ uint64_t(*id)) * 1099511628211ull; return h; }

struct RoomAc {
    double V, S, rt[kBands], beta[3][kBands], air[kBands];   // beta: pavimento, soffitto, pareti (ampiezza)
};
RoomAc acoustics(const Room& r) {
    RoomAc a{};
    const double Af = r.L * r.W, Aw = 2 * (r.L * r.H + r.W * r.H);
    a.V = r.L * r.W * r.H; a.S = 2 * Af + Aw;
    // assorbimento in piu' (arredi, porte, aperture, superfici irregolari) per arrivare al T voluto, piu' forte nei bassi
    static const double shape[kBands] = {1.6, 1.5, 1.35, 1.15, 1.0, 1.0, 0.95, 0.9, 0.9, 0.9};
    double extra = 0;
    if (r.target > 0) {
        double mid = 0;
        for (int b = 4; b <= 5; ++b) mid += 0.5 * (Af * r.floor.alpha(b) + Af * r.ceil.alpha(b) + Aw * r.walls.alpha(b)) / a.S;
        const double mAir = 0.5 * (kAirDbKm[4] + kAirDbKm[5]) / 4343.0;
        const double x = (0.161 * a.V / r.target - 4 * mAir * a.V) / a.S;
        const double need = 1 - std::exp(-std::max(1e-4, x));
        extra = std::max(0.0, need - mid);
    }
    for (int b = 0; b < kBands; ++b) {
        const double ex = extra * shape[b];
        const double af = std::min(0.97, r.floor.alpha(b) + ex), ac = std::min(0.97, r.ceil.alpha(b) + ex), aw = std::min(0.97, r.walls.alpha(b) + ex);
        const double mean = (Af * af + Af * ac + Aw * aw) / a.S;
        const double m = kAirDbKm[b] / 4343.0;   // 1/m (energia)
        a.rt[b] = 0.161 * a.V / (-a.S * std::log(1 - mean) + 4 * m * a.V);
        a.beta[0][b] = std::sqrt(1 - af); a.beta[1][b] = std::sqrt(1 - ac); a.beta[2][b] = std::sqrt(1 - aw);
        a.air[b] = kAirDbKm[b] / 1000.0;  // dB/m (ampiezza in dB)
    }
    return a;
}

std::vector<std::vector<float>> synthRoom(const Room& r, uint64_t seed) {
    const RoomAc ac = acoustics(r);
    const double fs = kFs;
    double rtMax = 0;
    for (int b = 1; b < 9; ++b) rtMax = std::max(rtMax, ac.rt[b]);
    const double tmix = std::clamp(0.001 * std::sqrt(ac.V), 0.02, 0.22);
    const double Sx = r.sx * r.L, Sy = r.sy * r.W, Sz = r.sz * r.H;
    double rho[kBands];   // coerenza del campo diffuso fra i microfoni
    for (int b = 0; b < kBands; ++b) {
        const double kd = 2 * kPiL * bandCenter(b) * r.spacing / kC;
        rho[b] = kd < 1e-6 ? 1.0 : std::max(0.0, std::sin(kd) / kd);
    }
    Rng rng(seed);
    std::vector<std::vector<float>> out(2);
    // rumore della coda: uno per microfono, diviso in bande una volta sola
    double tDirMax = 0;
    double mxs[2], mys[2], mzs[2], tDir[2];
    for (int m = 0; m < 2; ++m) {
        mxs[m] = std::clamp(r.mx * r.L, 0.3, r.L - 0.3);
        mys[m] = std::clamp(r.my * r.W + (m ? 0.5 : -0.5) * r.spacing, 0.3, r.W - 0.3);
        mzs[m] = std::clamp(r.mz * r.H, 0.3, r.H - 0.3);
        tDir[m] = std::hypot(Sx - mxs[m], Sy - mys[m], Sz - mzs[m]) / kC;
        tDirMax = std::max(tDirMax, tDir[m]);
    }
    const size_t N = size_t((std::min(12.0, rtMax * 1.05) + tDirMax + tmix + 0.05) * fs);
    std::vector<float> w0(N), w1(N);
    for (auto& x : w0) x = float(rng.gauss());
    for (auto& x : w1) x = float(rng.gauss());
    const auto n0 = octaveSplit(w0, fs), n1 = octaveSplit(w1, fs);
    const double s = std::clamp(r.scatter, 0.0, 0.8);
    for (int m = 0; m < 2; ++m) {
        auto& h = out[size_t(m)];
        h.assign(N, 0.f);
        const double Mx = mxs[m], My = mys[m], Mz = mzs[m];
        const double t0 = tDir[m], tA = t0 + 0.7 * tmix, tB = t0 + 1.3 * tmix;   // passaggio immagini -> coda
        const size_t nE = std::min(N, size_t((tB + 0.02) * fs));
        std::vector<std::vector<float>> tr(kBands, std::vector<float>(nE, 0.f));
        const int Nx = int(std::ceil(kC * tB / (2 * r.L))) + 1, Ny = int(std::ceil(kC * tB / (2 * r.W))) + 1, Nz = int(std::ceil(kC * tB / (2 * r.H))) + 1;
        Rng jr(seed * 31 + uint64_t(m) + 7);
        double tFirst = tB;
        for (int ux = 0; ux < 2; ++ux)
            for (int uy = 0; uy < 2; ++uy)
                for (int uz = 0; uz < 2; ++uz)
                    for (int lx = -Nx; lx <= Nx; ++lx)
                        for (int ly = -Ny; ly <= Ny; ++ly)
                            for (int lz = -Nz; lz <= Nz; ++lz) {
                                const double px = (1 - 2 * ux) * Sx + 2 * lx * r.L, py = (1 - 2 * uy) * Sy + 2 * ly * r.W, pz = (1 - 2 * uz) * Sz + 2 * lz * r.H;
                                const double d = std::hypot(px - Mx, py - My, pz - Mz);
                                double t = d / kC;
                                if (t > tB) continue;
                                const int nw = std::abs(lx - ux) + std::abs(lx) + std::abs(ly - uy) + std::abs(ly);
                                const int nf = std::abs(lz - uz), nc = std::abs(lz);
                                const int n = nw + nf + nc;
                                if (n > 0) { t += jr.gauss() * s * 0.0006 * std::sqrt(double(n)); tFirst = std::min(tFirst, t); }
                                if (t < 0) continue;
                                // le immagini lasciano il posto alla coda (energia cos^2)
                                double wE = 1;
                                if (t > tA) { const double u = std::min(1.0, (t - tA) / (tB - tA)); wE = std::cos(0.5 * kPiL * u); }
                                const double spec = n > 0 ? std::pow(1 - s, 0.5 * n) : 1.0;
                                const double base = wE * spec / std::max(0.3, d);
                                const double pos = t * fs;
                                const size_t i0 = size_t(pos);
                                const float fr = float(pos - double(i0));
                                if (i0 + 1 >= nE) continue;
                                for (int b = 0; b < kBands; ++b) {
                                    double a = base * std::pow(ac.beta[2][b], nw) * std::pow(ac.beta[0][b], nf) * std::pow(ac.beta[1][b], nc) *
                                               std::pow(10.0, -ac.air[b] * d / 20.0);
                                    tr[size_t(b)][i0] += float(a) * (1 - fr);
                                    tr[size_t(b)][i0 + 1] += float(a) * fr;
                                }
                            }
        for (int b = 0; b < kBands; ++b) {
            auto sp = octaveSplit(tr[size_t(b)], fs);
            const auto& x = sp[size_t(b)];
            for (size_t i = 0; i < nE; ++i) h[i] += x[i];
        }
        // coda diffusa: energia (4 pi c / V) e^(-13,8 t / T) per secondo, dal tempo di emissione
        const double g0 = std::sqrt(4 * kPiL * kC / (ac.V * fs));
        const size_t iF = size_t(std::max(0.0, tFirst) * fs);
        const size_t ramp = size_t(0.004 * fs);
        for (int b = 0; b < kBands; ++b) {
            const double k = 6.907755 / ac.rt[b];
            const double c1 = m ? rho[b] : 1.0, c2 = m ? std::sqrt(std::max(0.0, 1 - rho[b] * rho[b])) : 0.0;
            const auto& a0 = n0[size_t(b)];
            const auto& a1 = n1[size_t(b)];
            for (size_t i = iF; i < N; ++i) {
                const double t = double(i) / fs;
                // parte diffusa: scatter subito dopo la prima riflessione, tutta dopo il mescolamento
                double wT = s;
                if (t > tA) { const double u = std::min(1.0, (t - tA) / (tB - tA)); const double sn = std::sin(0.5 * kPiL * u); wT = s + (1 - s) * sn * sn; }
                if (i - iF < ramp) wT *= double(i - iF) / double(ramp);
                const double env = g0 * std::sqrt(wT) * std::exp(-k * t);
                if (env < 1e-9 && t > tB) break;
                h[i] += float(env * (c1 * a0[i] + c2 * a1[i]));
            }
        }
    }
    return out;
}

// La stessa stanza in Ambisonics di 3o ordine (AmbiX): un punto d'ascolto solo, rivolto verso la sorgente. Ogni immagine e'
// scritta una volta e distribuita sui 16 canali con le armoniche sferiche della sua direzione; la coda diffusa ha un rumore
// indipendente per canale con l'energia di un campo diffuso in SN3D, 1/(2l+1).
std::vector<std::vector<float>> synthRoomAmbi(const Room& r, uint64_t seed) {
    constexpr int kCh = 16;
    const RoomAc ac = acoustics(r);
    const double fs = kFs;
    double rtMax = 0;
    for (int b = 1; b < 9; ++b) rtMax = std::max(rtMax, ac.rt[b]);
    const double tmix = std::clamp(0.001 * std::sqrt(ac.V), 0.02, 0.22);
    const double Sx = r.sx * r.L, Sy = r.sy * r.W, Sz = r.sz * r.H;
    const double Mx = std::clamp(r.mx * r.L, 0.3, r.L - 0.3), My = std::clamp(r.my * r.W, 0.3, r.W - 0.3), Mz = std::clamp(r.mz * r.H, 0.3, r.H - 0.3);
    const double t0 = std::hypot(Sx - Mx, Sy - My, Sz - Mz) / kC;
    const double yaw = std::atan2(Sy - My, Sx - Mx), cy = std::cos(yaw), sy = std::sin(yaw);
    const size_t N = size_t((std::min(12.0, rtMax * 1.05) + t0 + tmix + 0.05) * fs);
    const double s = std::clamp(r.scatter, 0.0, 0.8);
    const double tA = t0 + 0.7 * tmix, tB = t0 + 1.3 * tmix;
    const size_t nE = std::min(N, size_t((tB + 0.02) * fs));
    std::vector<std::vector<float>> tr(size_t(kCh * kBands), std::vector<float>(nE, 0.f));
    const int Nx = int(std::ceil(kC * tB / (2 * r.L))) + 1, Ny = int(std::ceil(kC * tB / (2 * r.W))) + 1, Nz = int(std::ceil(kC * tB / (2 * r.H))) + 1;
    Rng jr(seed * 31 + 7);
    double tFirst = tB;
    for (int ux = 0; ux < 2; ++ux)
        for (int uy = 0; uy < 2; ++uy)
            for (int uz = 0; uz < 2; ++uz)
                for (int lx = -Nx; lx <= Nx; ++lx)
                    for (int ly = -Ny; ly <= Ny; ++ly)
                        for (int lz = -Nz; lz <= Nz; ++lz) {
                            const double dx = (1 - 2 * ux) * Sx + 2 * lx * r.L - Mx, dy = (1 - 2 * uy) * Sy + 2 * ly * r.W - My, dz = (1 - 2 * uz) * Sz + 2 * lz * r.H - Mz;
                            const double d = std::hypot(dx, dy, dz);
                            double t = d / kC;
                            if (t > tB) continue;
                            const int nw = std::abs(lx - ux) + std::abs(lx) + std::abs(ly - uy) + std::abs(ly), nf = std::abs(lz - uz), nc = std::abs(lz);
                            const int n = nw + nf + nc;
                            if (n > 0) { t += jr.gauss() * s * 0.0006 * std::sqrt(double(n)); tFirst = std::min(tFirst, t); }
                            if (t < 0) continue;
                            double wE = 1;
                            if (t > tA) { const double u = std::min(1.0, (t - tA) / (tB - tA)); wE = std::cos(0.5 * kPiL * u); }
                            const double base = wE * (n > 0 ? std::pow(1 - s, 0.5 * n) : 1.0) / std::max(0.3, d);
                            const double pos = t * fs;
                            const size_t i0 = size_t(pos);
                            const float fr = float(pos - double(i0));
                            if (i0 + 1 >= nE) continue;
                            double Y[kCh];
                            const double id = 1.0 / std::max(1e-6, d);
                            ambiGains((dx * cy + dy * sy) * id, (-dx * sy + dy * cy) * id, dz * id, Y);
                            for (int b = 0; b < kBands; ++b) {
                                const double a = base * std::pow(ac.beta[2][b], nw) * std::pow(ac.beta[0][b], nf) * std::pow(ac.beta[1][b], nc) * std::pow(10.0, -ac.air[b] * d / 20.0);
                                for (int c = 0; c < kCh; ++c) {
                                    auto& tc = tr[size_t(c * kBands + b)];
                                    tc[i0] += float(a * Y[c]) * (1 - fr);
                                    tc[i0 + 1] += float(a * Y[c]) * fr;
                                }
                            }
                        }
    const double g0 = std::sqrt(4 * kPiL * kC / (ac.V * fs));
    const size_t iF = size_t(std::max(0.0, tFirst) * fs), ramp = size_t(0.004 * fs);
    std::vector<std::vector<float>> out(kCh);
    auto channel = [&](int c) {
        auto& h = out[size_t(c)];
        h.assign(N, 0.f);
        for (int b = 0; b < kBands; ++b) {
            auto sp = octaveSplit(tr[size_t(c * kBands + b)], fs);
            const auto& x = sp[size_t(b)];
            for (size_t i = 0; i < nE; ++i) h[i] += x[i];
        }
        Rng rng(seed + 977 * uint64_t(c + 1));
        std::vector<float> w(N);
        for (auto& x : w) x = float(rng.gauss());
        const auto nb = octaveSplit(w, fs);
        const double order = 1.0 / std::sqrt(2.0 * std::floor(std::sqrt(c + 1e-9)) + 1.0);
        for (int b = 0; b < kBands; ++b) {
            const double k = 6.907755 / ac.rt[b];
            const auto& a0 = nb[size_t(b)];
            for (size_t i = iF; i < N; ++i) {
                const double t = double(i) / fs;
                double wT = s;
                if (t > tA) { const double u = std::min(1.0, (t - tA) / (tB - tA)); const double sn = std::sin(0.5 * kPiL * u); wT = s + (1 - s) * sn * sn; }
                if (i - iF < ramp) wT *= double(i - iF) / double(ramp);
                const double env = g0 * order * std::sqrt(wT) * std::exp(-k * t);
                if (env < 1e-9 && t > tB) break;
                h[i] += float(env * a0[i]);
            }
        }
    };
    std::vector<std::thread> pool;   // 4 thread: una cattedrale in Ambisonics in circa un secondo
    for (int k = 0; k < 4; ++k) pool.emplace_back([&, k] { for (int c = k; c < kCh; c += 4) channel(c); });
    for (auto& t : pool) t.join();
    return out;
}

std::vector<std::vector<float>> captureAlgo(const AlgoCap& a) {
    RevParams p;
    p[rEngine] = kAlgo; p[rType] = a.type; p[rMachine] = a.machine; p[rDecay] = a.decay; p[rSize] = a.size;
    p[rBass] = a.bass; p[rTreble] = a.treble; p[rDiffusion] = a.diffusion; p[rAttack] = a.attack; p[rChorus] = a.chorus;
    p[rPreDelay] = 0; p[rMix] = 100; p[rWidth] = 100; p[rEarly] = 0; p[rLate] = 0; p[rOutput] = 0; p[rActive] = 1;
    const size_t n = size_t((a.decay * 1.25 + 0.3) * kFs);
    std::vector<std::vector<float>> ch(2, std::vector<float>(n, 0.f));
    ch[0][0] = ch[1][0] = 1.f;
    renderReverb(ch, kFs, p, layoutFor(2), nullptr, 512, 120);
    return ch;
}

std::vector<std::vector<float>> synthTexture(int tex, uint64_t seed) {
    const double fs = kFs;
    Rng rng(seed);
    std::vector<std::vector<float>> out(2);
    auto envNoise = [&](double len, double att, double rtMid, double tiltDbOct, double hfRt) {
        const size_t N = size_t(len * fs);
        for (int c = 0; c < 2; ++c) {
            std::vector<float> w(N);
            for (auto& x : w) x = float(rng.gauss());
            auto bands = octaveSplit(w, fs);
            auto& h = out[size_t(c)];
            h.assign(N, 0.f);
            for (int b = 0; b < kBands; ++b) {
                const double oct = std::log2(bandCenter(b) / 1000.0);
                const double g = std::pow(10.0, tiltDbOct * oct / 20.0);
                const double rt = rtMid * std::pow(hfRt, std::max(0.0, oct));
                const double k = 6.907755 / rt;
                for (size_t i = 0; i < N; ++i) {
                    const double t = double(i) / fs;
                    const double a = t < att ? std::pow(t / att, 2.0) : 1.0;
                    h[i] += float(bands[size_t(b)][i] * g * a * std::exp(-k * std::max(0.0, t - att)));
                }
            }
        }
    };
    if (tex == xSwell) envNoise(5.5, 1.2, 3.0, -1.5, 0.8);
    else if (tex == xCloud) envNoise(10.0, 0.35, 7.0, 1.0, 0.9);
    else if (tex == xHaze) {   // grani: brevi colpi di seno con frequenza e posizione a caso, densita' che cala
        const double len = 5.0;
        const size_t N = size_t(len * fs);
        for (int c = 0; c < 2; ++c) {
            auto& h = out[size_t(c)];
            h.assign(N, 0.f);
            const int grains = 1400;
            for (int g = 0; g < grains; ++g) {
                const double t = -std::log(std::max(1e-6, 1 - rng.uni() * 0.995)) * 1.1;   // piu' grani all'inizio
                if (t > len - 0.06) continue;
                const double f = 250.0 * std::pow(2.0, rng.uni() * 4.5);
                const double dur = 0.008 + rng.uni() * 0.03;
                const double amp = (rng.uni() * 2 - 1) * std::exp(-t / 1.4) * 0.25;
                const size_t i0 = size_t(t * fs), L = size_t(dur * fs);
                const double ph = rng.uni() * 2 * kPiL;
                for (size_t i = 0; i < L && i0 + i < N; ++i) {
                    const double win = 0.5 - 0.5 * std::cos(2 * kPiL * double(i) / double(L));
                    h[i0 + i] += float(amp * win * std::sin(ph + 2 * kPiL * f * double(i) / fs));
                }
            }
        }
    } else {   // serbatoio d'acciaio: modi con decadimento lungo, piu' corto in alto
        const double len = 6.0;
        const size_t N = size_t(len * fs);
        const int modes = 700;
        std::vector<double> f(modes), d(modes), a(modes), p0(modes), p1(modes);
        for (int k = 0; k < modes; ++k) {
            f[k] = 70.0 * std::pow(2.0, rng.uni() * 7.0);
            d[k] = 6.907755 / (5.0 * std::pow(f[k] / 300.0, -0.45));
            a[k] = (0.4 + rng.uni()) / std::sqrt(f[k] / 70.0);
            p0[k] = rng.uni() * 2 * kPiL; p1[k] = rng.uni() * 2 * kPiL;
        }
        for (int c = 0; c < 2; ++c) {
            auto& h = out[size_t(c)];
            h.assign(N, 0.f);
            for (int k = 0; k < modes; ++k) {
                // oscillatore ricorsivo: y = 2 r cos(w) y1 - r^2 y2
                const double w = 2 * kPiL * f[k] / fs, rr = std::exp(-d[k] / fs);
                const double cw = 2 * rr * std::cos(w), r2 = rr * rr;
                const double ph = c ? p1[k] : p0[k];
                double y2 = a[k] * std::sin(ph - w) / rr, y1 = a[k] * std::sin(ph);
                h[0] += float(y1);
                for (size_t i = 1; i < N; ++i) {
                    const double y = cw * y1 - r2 * y2;
                    h[i] += float(y);
                    y2 = y1; y1 = y;
                    if ((i & 1023) == 0 && std::fabs(y1) < 1e-7 && std::fabs(y2) < 1e-7) break;
                }
            }
            // attacco morbido di 2 ms (niente clic)
            for (size_t i = 0; i < size_t(0.002 * fs) && i < N; ++i) h[i] *= float(double(i) / (0.002 * fs));
        }
    }
    return out;
}

std::string fmt1(double x) { char b[32]; std::snprintf(b, sizeof b, "%.1f", x); return b; }
std::string fmt0(double x) { char b[32]; std::snprintf(b, sizeof b, "%.0f", x); return b; }

}  // namespace

const std::vector<LibItem>& libraryItems() {
    static const std::vector<LibItem> items = [] {
        std::vector<LibItem> v;
        for (const auto& r : kRecipes) {
            LibItem it;
            it.id = r.id; it.cat = kCats[r.cat][0]; it.catIt = kCats[r.cat][1]; it.name = r.name; it.nameIt = r.nameIt;
            if (r.kind == kRoom) {
                const RoomAc ac = acoustics(r.room);
                it.rtPredicted = 0.5 * (ac.rt[4] + ac.rt[5]);
                auto d = [](double x) { return x < 10 ? fmt1(x) : fmt0(x); };
                const std::string dims = d(r.room.L) + " x " + d(r.room.W) + " x " + d(r.room.H) + " m, " + fmt0(ac.V) + " m3";
                it.info = dims + ", RT " + fmt1(it.rtPredicted) + " s";
                it.infoIt = dims + ", RT " + fmt1(it.rtPredicted) + " s";
            } else if (r.kind == kAlgoCap) {
                it.info = std::string("NAVATA algorithm, decay ") + fmt1(r.algo.decay) + " s";
                it.infoIt = std::string("algoritmo di NAVATA, decay ") + fmt1(r.algo.decay) + " s";
            } else {
                it.info = "NAVATA texture"; it.infoIt = "texture di NAVATA";
            }
            v.push_back(it);
        }
        return v;
    }();
    return items;
}

void ambiGains(double x, double y, double z, double o[16]) {
    const double s3 = std::sqrt(3.0), s15 = std::sqrt(15.0), x2 = x * x, y2 = y * y, z2 = z * z;
    o[0] = 1;
    o[1] = y; o[2] = z; o[3] = x;
    o[4] = s3 * x * y; o[5] = s3 * y * z; o[6] = 0.5 * (3 * z2 - 1); o[7] = s3 * x * z; o[8] = 0.5 * s3 * (x2 - y2);
    o[9] = std::sqrt(5.0 / 8.0) * y * (3 * x2 - y2); o[10] = s15 * x * y * z; o[11] = std::sqrt(3.0 / 8.0) * y * (5 * z2 - 1);
    o[12] = 0.5 * z * (5 * z2 - 3);
    o[13] = std::sqrt(3.0 / 8.0) * x * (5 * z2 - 1); o[14] = 0.5 * s15 * z * (x2 - y2); o[15] = std::sqrt(5.0 / 8.0) * x * (x2 - 3 * y2);
}

std::vector<Reflection> shoeboxReflections(double L, double W, double H, int count) {
    // sorgente davanti, un poco a destra; ascolto oltre la meta' della stanza, un poco a sinistra (niente echi uguali dai lati)
    const double Sx = 0.86 * L, Sy = 0.44 * W, Sz = 0.42 * H, Mx = 0.37 * L, My = 0.57 * W, Mz = 0.36 * H;
    const double yaw = std::atan2(Sy - My, Sx - Mx), cy = std::cos(yaw), sy = std::sin(yaw), d0 = std::hypot(Sx - Mx, Sy - My, Sz - Mz);
    std::vector<Reflection> v;
    for (int ux = 0; ux < 2; ++ux) for (int uy = 0; uy < 2; ++uy) for (int uz = 0; uz < 2; ++uz)
        for (int lx = -3; lx <= 3; ++lx) for (int ly = -3; ly <= 3; ++ly) for (int lz = -3; lz <= 3; ++lz) {
            const int n = std::abs(lx - ux) + std::abs(lx) + std::abs(ly - uy) + std::abs(ly) + std::abs(lz - uz) + std::abs(lz);
            if (n == 0) continue;
            const double dx = (1 - 2 * ux) * Sx + 2 * lx * L - Mx, dy = (1 - 2 * uy) * Sy + 2 * ly * W - My, dz = (1 - 2 * uz) * Sz + 2 * lz * H - Mz;
            const double d = std::hypot(dx, dy, dz);
            v.push_back({d - d0, d / d0, n, (dx * cy + dy * sy) / d, (-dx * sy + dy * cy) / d, dz / d});
        }
    std::sort(v.begin(), v.end(), [](const Reflection& a, const Reflection& b) { return a.extra < b.extra; });
    if (int(v.size()) > count) v.resize(size_t(std::max(0, count)));
    return v;
}

bool libraryIsRoom(const std::string& path) {
    if (!isLibraryPath(path)) return false;
    for (const auto& r : kRecipes) if (path.substr(7) == r.id) return r.kind == kRoom;
    return false;
}

bool isLibraryPath(const std::string& path) { return path.rfind("navata:", 0) == 0; }

std::shared_ptr<IrData> libraryIr(const std::string& path, std::string& err, bool ambisonic) {
    const std::string id = isLibraryPath(path) ? path.substr(7) : path;
    for (int i = 0; i < kNumRecipes; ++i) {
        const Recipe& r = kRecipes[i];
        if (id != r.id) continue;
        const uint64_t seed = hashId(r.id);
        const bool amb = ambisonic && r.kind == kRoom;
        std::vector<std::vector<float>> ch = amb ? synthRoomAmbi(r.room, seed) : r.kind == kRoom ? synthRoom(r.room, seed) : r.kind == kAlgoCap ? captureAlgo(r.algo) : synthTexture(r.tex, seed);
        // sotto il primo modo della stanza (meta' della frequenza del modo assiale piu' basso, da 18 a 45 Hz) niente:
        // un altoparlante e un microfono veri non lo riproducono, e la somma delle riflessioni (tutte in fase) lascerebbe
        // una componente continua che gonfia i bassi e il livello (Butterworth del 4o ordine)
        double fHp = 18.0;
        if (r.kind == kRoom) fHp = std::max(18.0, std::min(45.0, 0.5 * 343.0 / (2.0 * std::max({r.room.L, r.room.W, r.room.H}))));
        for (auto& c : ch) {
            const double w = std::tan(3.14159265358979323846 * fHp / kFs);
            for (double q : {0.5412, 1.3066}) {
                const double n = 1 / (1 + w / q + w * w), b0 = n, b1 = -2 * n, b2 = n, a1 = 2 * (w * w - 1) * n, a2 = (1 - w / q + w * w) * n;
                double z1 = 0, z2 = 0;
                for (auto& x : c) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; x = float(y); }
            }
        }
        // picco a -6 dBFS (il plugin normalizza comunque sull'energia)
        float pk = 1e-9f;
        for (auto& c : ch) for (float x : c) pk = std::max(pk, std::fabs(x));
        for (auto& c : ch) for (auto& x : c) x *= 0.5f / pk;
        const int mics = int(ch.size());
        auto ir = irFromChannels(std::move(ch), kFs, 1, mics, r.name);
        ir->ambisonic = amb;
        ir->path = "navata:" + id;
        return ir;
    }
    err = "unknown room";
    return nullptr;
}

}  // namespace navata
