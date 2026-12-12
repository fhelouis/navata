// FCP NAVATA - lettura dei file audio da usare come impulso (vedi Wav.h): WAV, AIFF/AIFC, e su macOS CAF, FLAC, MP3, M4A.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "navata/Wav.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

#ifdef __APPLE__
#include <AudioToolbox/ExtendedAudioFile.h>
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace navata {

static std::string extOf(const std::string& path) {
    const size_t d = path.find_last_of('.'), s = path.find_last_of("/\\");
    if (d == std::string::npos || (s != std::string::npos && d < s)) return "";
    std::string e = path.substr(d + 1);
    for (auto& c : e) c = char(std::tolower((unsigned char)c));
    return e;
}

bool isAudioPath(const std::string& path) {
    const std::string e = extOf(path);
    if (e == "wav" || e == "wave" || e == "aif" || e == "aiff" || e == "aifc") return true;
#ifdef __APPLE__
    if (e == "caf" || e == "flac" || e == "mp3" || e == "m4a" || e == "aac") return true;
#endif
    return false;
}

static uint32_t be32(const unsigned char* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]); }
static uint16_t be16(const unsigned char* p) { return uint16_t(p[0] << 8 | p[1]); }
static double ieeeExt(const unsigned char* p) {  // 80 bit IEEE 754 esteso (frequenza nei file AIFF)
    const int e = ((p[0] & 0x7F) << 8 | p[1]) - 16383;
    uint64_t m = 0;
    for (int i = 0; i < 8; ++i) m = m << 8 | p[2 + i];
    const double v = std::ldexp(double(m), e - 63);
    return (p[0] & 0x80) ? -v : v;
}

static bool readAiff(const std::vector<unsigned char>& d, WavData& out, std::string& err) {
    const bool aifc = !std::memcmp(d.data() + 8, "AIFC", 4);
    int nch = 0, bits = 0;
    double rate = 0;
    char comp[5] = "NONE";
    const unsigned char* data = nullptr;
    size_t dataLen = 0;
    for (size_t pos = 12; pos + 8 <= d.size();) {
        const uint32_t len = be32(&d[pos + 4]);
        const unsigned char* c = &d[pos + 8];
        const size_t avail = std::min<size_t>(len, d.size() - pos - 8);
        if (!std::memcmp(&d[pos], "COMM", 4) && avail >= 18) {
            nch = be16(c); bits = be16(c + 6); rate = ieeeExt(c + 8);
            if (aifc && avail >= 22) std::memcpy(comp, c + 18, 4);
        } else if (!std::memcmp(&d[pos], "SSND", 4) && avail >= 8) {
            const uint32_t off = be32(c);
            if (8 + size_t(off) <= avail) { data = c + 8 + off; dataLen = avail - 8 - off; }
        }
        pos += 8 + len + (len & 1);
    }
    if (!data || nch <= 0 || rate <= 0) { err = "AIFF senza formato o dati"; return false; }
    const std::string cs(comp, 4);
    const bool le = cs == "sowt", f32 = cs == "fl32" || cs == "FL32", f64 = cs == "fl64" || cs == "FL64";
    if (!(cs == "NONE" || le || f32 || f64)) { err = "AIFF compresso non gestito (" + cs + ")"; return false; }
    if (f32) bits = 32;
    if (f64) bits = 64;
    if (!(f32 || f64) && !(bits == 8 || bits == 16 || bits == 24 || bits == 32)) { err = "AIFF a " + std::to_string(bits) + " bit non gestito"; return false; }
    const int bps = (bits + 7) / 8;
    const size_t frames = dataLen / size_t(bps * nch);
    out.sampleRate = rate; out.mask = 0; out.bits = bits; out.isFloat = f32 || f64;
    out.ch.assign(size_t(nch), std::vector<float>(frames));
    for (size_t i = 0; i < frames; ++i)
        for (int ch = 0; ch < nch; ++ch) {
            const unsigned char* q = data + (i * size_t(nch) + size_t(ch)) * size_t(bps);
            unsigned char b[8];
            for (int k = 0; k < bps; ++k) b[k] = le ? q[bps - 1 - k] : q[k];  // in ordine big-endian
            double v;
            if (f32) { uint32_t u = be32(b); float x; std::memcpy(&x, &u, 4); v = x; }
            else if (f64) { uint64_t u = 0; for (int k = 0; k < 8; ++k) u = u << 8 | b[k]; double x; std::memcpy(&x, &u, 8); v = x; }
            else if (bps == 1) v = int8_t(b[0]) / 128.0;
            else if (bps == 2) v = int16_t(be16(b)) / 32768.0;
            else if (bps == 3) v = double(int32_t(uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8) >> 8) / 8388608.0;
            else v = int32_t(be32(b)) / 2147483648.0;
            out.ch[size_t(ch)][i] = std::isfinite(v) ? float(v) : 0.f;
        }
    return true;
}

#ifdef __APPLE__
static bool readCoreAudio(const std::string& path, WavData& out, std::string& err) {
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8*)path.c_str(), CFIndex(path.size()), false);
    if (!url) { err = "percorso non valido"; return false; }
    ExtAudioFileRef f = nullptr;
    OSStatus st = ExtAudioFileOpenURL(url, &f);
    CFRelease(url);
    if (st || !f) { err = "impossibile aprire il file audio"; return false; }
    AudioStreamBasicDescription in{};
    UInt32 sz = sizeof(in);
    st = ExtAudioFileGetProperty(f, kExtAudioFileProperty_FileDataFormat, &sz, &in);
    SInt64 frames = 0; sz = sizeof(frames);
    if (!st) st = ExtAudioFileGetProperty(f, kExtAudioFileProperty_FileLengthFrames, &sz, &frames);
    const UInt32 nch = in.mChannelsPerFrame;
    if (st || nch == 0 || nch > 64 || in.mSampleRate <= 0) { ExtAudioFileDispose(f); err = "formato audio non leggibile"; return false; }
    AudioStreamBasicDescription cl{};
    cl.mSampleRate = in.mSampleRate; cl.mFormatID = kAudioFormatLinearPCM;
    cl.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    cl.mBitsPerChannel = 32; cl.mChannelsPerFrame = nch; cl.mFramesPerPacket = 1;
    cl.mBytesPerFrame = cl.mBytesPerPacket = 4 * nch;
    if (ExtAudioFileSetProperty(f, kExtAudioFileProperty_ClientDataFormat, sizeof(cl), &cl)) { ExtAudioFileDispose(f); err = "conversione non possibile"; return false; }
    out.sampleRate = in.mSampleRate; out.mask = 0; out.bits = 32; out.isFloat = true;
    out.ch.assign(nch, {});
    for (auto& c : out.ch) c.reserve(size_t(std::max<SInt64>(frames, 0)));
    std::vector<float> buf(size_t(4096) * nch);
    for (;;) {
        AudioBufferList bl; bl.mNumberBuffers = 1;
        bl.mBuffers[0].mNumberChannels = nch; bl.mBuffers[0].mDataByteSize = UInt32(buf.size() * 4); bl.mBuffers[0].mData = buf.data();
        UInt32 n = 4096;
        if (ExtAudioFileRead(f, &n, &bl)) { ExtAudioFileDispose(f); err = "errore di lettura"; return false; }
        if (n == 0) break;
        for (UInt32 i = 0; i < n; ++i)
            for (UInt32 c = 0; c < nch; ++c) { const float x = buf[size_t(i) * nch + c]; out.ch[c].push_back(std::isfinite(x) ? x : 0.f); }
        if (out.ch[0].size() > size_t(60 * 192000)) break;  // oltre 60 s a 192 kHz non serve
    }
    ExtAudioFileDispose(f);
    if (out.ch[0].empty()) { err = "file audio vuoto"; return false; }
    return true;
}
#endif

bool readAudio(const std::string& path, WavData& out, std::string& err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { err = "impossibile aprire " + path; return false; }
    unsigned char h[12] = {};
    f.read((char*)h, 12);
    if (f.gcount() == 12 && !std::memcmp(h, "RIFF", 4) && !std::memcmp(h + 8, "WAVE", 4)) { f.close(); return readWav(path, out, err); }
    if (f.gcount() == 12 && !std::memcmp(h, "FORM", 4) && (!std::memcmp(h + 8, "AIFF", 4) || !std::memcmp(h + 8, "AIFC", 4))) {
        f.seekg(0);
        std::vector<unsigned char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        return readAiff(d, out, err);
    }
    f.close();
#ifdef __APPLE__
    return readCoreAudio(path, out, err);
#else
    err = "formato non gestito: usa WAV o AIFF";
    return false;
#endif
}

}  // namespace navata
