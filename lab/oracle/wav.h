#pragma once
// Minimal WAV I/O for the lab renderer (PCM 16/24/32 and IEEE float 32/64).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace mq5lab {
struct Wav { double rate{48000}; std::vector<std::vector<double>> ch; };

inline bool readWav(const std::string& path, Wav& w) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> d;
    uint8_t buf[65536]; size_t k;
    while ((k = std::fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + k);
    std::fclose(f);
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) return false;
    auto u16 = [&](size_t i) { return uint16_t(d[i] | (d[i + 1] << 8)); };
    auto u32 = [&](size_t i) { return uint32_t(d[i] | (d[i + 1] << 8) | (d[i + 2] << 16) | (uint32_t(d[i + 3]) << 24)); };
    int fmt = 0, nc = 0, bits = 0; size_t data = 0, dlen = 0;
    for (size_t i = 12; i + 8 <= d.size();) {
        const uint32_t len = u32(i + 4);
        if (!std::memcmp(d.data() + i, "fmt ", 4)) { fmt = u16(i + 8); nc = u16(i + 10); w.rate = u32(i + 12); bits = u16(i + 22); if (fmt == 0xFFFE) fmt = u16(i + 32); }
        if (!std::memcmp(d.data() + i, "data", 4)) { data = i + 8; dlen = std::min<size_t>(len, d.size() - data); }
        i += 8 + len + (len & 1);
    }
    if (!data || nc <= 0) return false;
    const int bps = bits / 8; const size_t frames = dlen / size_t(bps * nc);
    w.ch.assign(size_t(nc), std::vector<double>(frames));
    for (size_t n = 0; n < frames; ++n) for (int c = 0; c < nc; ++c) {
        const uint8_t* p = d.data() + data + (n * size_t(nc) + size_t(c)) * size_t(bps);
        double v = 0;
        if (fmt == 3 && bits == 32) { float x; std::memcpy(&x, p, 4); v = x; }
        else if (fmt == 3 && bits == 64) { std::memcpy(&v, p, 8); }
        else if (bits == 16) v = int16_t(p[0] | (p[1] << 8)) / 32768.0;
        else if (bits == 24) { int32_t x = (p[0] << 8) | (p[1] << 16) | (p[2] << 24); v = (x >> 8) / 8388608.0; }
        else if (bits == 32) { int32_t x; std::memcpy(&x, p, 4); v = x / 2147483648.0; }
        w.ch[size_t(c)][n] = v;
    }
    return true;
}
/// Writes IEEE float 32 (default) or 64.
inline bool writeWav(const std::string& path, const Wav& w, bool f64 = false) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint16_t nc = uint16_t(w.ch.size()), bits = f64 ? 64 : 32;
    const uint32_t frames = uint32_t(w.ch.empty() ? 0 : w.ch[0].size());
    const uint32_t dlen = frames * nc * (bits / 8u), rate = uint32_t(w.rate);
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dlen); std::fwrite("WAVEfmt ", 1, 8, f);
    w32(16); w16(3); w16(nc); w32(rate); w32(rate * nc * (bits / 8u)); w16(uint16_t(nc * (bits / 8u))); w16(bits);
    std::fwrite("data", 1, 4, f); w32(dlen);
    for (uint32_t n = 0; n < frames; ++n) for (uint16_t c = 0; c < nc; ++c) {
        if (f64) { const double v = w.ch[c][n]; std::fwrite(&v, 8, 1, f); }
        else { const float v = float(w.ch[c][n]); std::fwrite(&v, 4, 1, f); }
    }
    std::fclose(f);
    return true;
}
} // namespace mq5lab
