#include "engine/state.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <unordered_set>

namespace mq5 {
namespace {
enum Tag : uint16_t { TBankA = 1, TBankB = 2, TActive = 3, TView = 4, TSoundRev = 5, TViewSize = 6, TPresetMeta = 16, TPresetSound = 17, TPresetRev = 18 };
constexpr uint16_t kOptional = 1;
constexpr uint32_t kSchema = 1;
constexpr uint32_t kMaxPayload = 1u << 20;

struct Writer {
    std::vector<uint8_t> b;
    void u8(uint8_t v) { b.push_back(v); }
    void u16(uint16_t v) { for (int i = 0; i < 2; ++i) b.push_back(uint8_t(v >> (8 * i))); }
    void u32(uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); }
    void f64(double v) { uint64_t u; std::memcpy(&u, &v, 8); for (int i = 0; i < 8; ++i) b.push_back(uint8_t(u >> (8 * i))); }
    void str(const std::string& s) { u32(uint32_t(s.size())); b.insert(b.end(), s.begin(), s.end()); }
    size_t beginRecord(uint16_t tag, uint16_t flags) { u16(tag); u16(flags); const size_t at = b.size(); u32(0); return at; }
    void endRecord(size_t at) { const uint32_t len = uint32_t(b.size() - at - 4); for (int i = 0; i < 4; ++i) b[at + size_t(i)] = uint8_t(len >> (8 * i)); }
};
struct Reader {
    const uint8_t* p; size_t n, i{0}; bool ok{true};
    bool need(size_t k) { if (!ok || n - i < k || i > n) { ok = false; return false; } return true; }
    uint8_t u8() { if (!need(1)) return 0; return p[i++]; }
    uint16_t u16() { if (!need(2)) return 0; uint16_t v = uint16_t(p[i] | (p[i + 1] << 8)); i += 2; return v; }
    uint32_t u32() { if (!need(4)) return 0; uint32_t v = 0; for (int k = 0; k < 4; ++k) v |= uint32_t(p[i + size_t(k)]) << (8 * k); i += 4; return v; }
    double f64() { if (!need(8)) return 0; uint64_t u = 0; for (int k = 0; k < 8; ++k) u |= uint64_t(p[i + size_t(k)]) << (8 * k); i += 8; double v; std::memcpy(&v, &u, 8); return v; }
    std::string str() { const uint32_t len = u32(); if (!need(len)) return {}; std::string s(reinterpret_cast<const char*>(p + i), len); i += len; return s; }
};

void writeSound(Writer& w, uint16_t tag, const SoundSnapshot& s) {
    const auto& T = paramTable();
    const size_t at = w.beginRecord(tag, 0);
    w.u32(uint32_t(kParamCount));
    for (int k = 0; k < kParamCount; ++k) { w.u32(T[size_t(k)].id); w.f64(s.norm[size_t(k)]); }
    w.endRecord(at);
}
bool readSound(Reader& r, uint32_t len, SoundSnapshot& s, std::string* err, std::vector<std::string>* mig) {
    const size_t end = r.i + len;
    const uint32_t count = r.u32();
    if (!r.ok || uint64_t(count) * 12u + 4u != len) { if (err) *err = "malformed parameter record length"; return false; }
    s = defaultSound();
    std::unordered_set<uint32_t> seen;
    for (uint32_t k = 0; k < count; ++k) {
        const uint32_t id = r.u32(); const double v = r.f64();
        if (!r.ok) { if (err) *err = "truncated parameter record"; return false; }
        if (!seen.insert(id).second) { if (err) *err = "duplicate parameter id " + std::to_string(id); return false; }
        if (!std::isfinite(v) || v < 0.0 || v > 1.0) { if (err) *err = "invalid value for id " + std::to_string(id); return false; }
        const int idx = paramIndex(id);
        if (idx < 0) { if (mig) mig->push_back("skipped unknown parameter id " + std::to_string(id)); continue; }
        s.norm[size_t(idx)] = v;
    }
    if (mig && seen.size() < size_t(kParamCount)) mig->push_back("missing parameters set to defaults");
    return r.i == end;
}
std::vector<uint8_t> frame(const std::vector<uint8_t>& payload) {
    Writer w;
    w.u8('M'); w.u8('Q'); w.u8('5'); w.u8('S');
    w.u32(kSchema); w.u32(uint32_t(payload.size())); w.u32(crc32(payload.data(), payload.size()));
    w.b.insert(w.b.end(), payload.begin(), payload.end());
    return w.b;
}
bool unframe(const uint8_t* d, size_t n, const uint8_t*& payload, uint32_t& len, std::string* err) {
    if (n < 16 || std::memcmp(d, "MQ5S", 4) != 0) { if (err) *err = "bad magic"; return false; }
    Reader r{d, n}; r.i = 4;
    const uint32_t schema = r.u32(); len = r.u32(); const uint32_t crc = r.u32();
    if (schema != kSchema) { if (err) *err = "unsupported schema " + std::to_string(schema); return false; }
    if (len > kMaxPayload || size_t(len) != n - 16) { if (err) *err = "bad payload length"; return false; }
    payload = d + 16;
    if (crc32(payload, len) != crc) { if (err) *err = "CRC mismatch"; return false; }
    return true;
}
} // namespace

uint32_t crc32(const uint8_t* data, size_t n) noexcept {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

SoundSnapshot defaultSound() {
    SoundSnapshot s;
    const auto& T = paramTable();
    for (int k = 0; k < kParamCount; ++k) s.norm[size_t(k)] = toNormalized(T[size_t(k)], T[size_t(k)].def);
    return s;
}
PluginState defaultState() { PluginState p; p.bank[0] = p.bank[1] = defaultSound(); return p; }

std::vector<uint8_t> serializeState(const PluginState& s, bool includeView) {
    Writer w;
    writeSound(w, TBankA, s.bank[0]);
    writeSound(w, TBankB, s.bank[1]);
    { const size_t at = w.beginRecord(TActive, 0); w.u8(uint8_t(s.activeBank)); w.endRecord(at); }
    // optional: beta.2 readers skip it; its absence identifies a pre-0.3.0 state (legacy laws)
    { const size_t at = w.beginRecord(TSoundRev, kOptional); w.u8(uint8_t(s.bank[0].rev)); w.u8(uint8_t(s.bank[1].rev)); w.endRecord(at); }
    if (includeView) {
        { const size_t at = w.beginRecord(TView, kOptional); w.u8(s.view.spectrumVisible ? 1 : 0); w.u8(uint8_t(s.view.rangeIdx)); w.f64(s.view.scale); w.endRecord(at); }
        if (s.view.width > 0 && s.view.height > 0) { const size_t at = w.beginRecord(TViewSize, kOptional); w.u32(uint32_t(s.view.width)); w.u32(uint32_t(s.view.height)); w.endRecord(at); }
    }
    return frame(w.b);
}

bool deserializeState(const uint8_t* data, size_t size, PluginState& out, std::string* error, std::vector<std::string>* mig) {
    const uint8_t* pl; uint32_t len;
    if (!unframe(data, size, pl, len, error)) return false;
    PluginState s = defaultState();
    bool haveA = false, haveB = false, haveActive = false, haveView = false, haveRev = false, haveSize = false;
    Reader r{pl, len};
    while (r.i < len) {
        const uint16_t tag = r.u16(), flags = r.u16(); const uint32_t rl = r.u32();
        if (!r.ok || rl > len - r.i) { if (error) *error = "malformed record header"; return false; }
        const size_t end = r.i + rl;
        switch (tag) {
        case TBankA: case TBankB: {
            bool& have = tag == TBankA ? haveA : haveB;
            if (have) { if (error) *error = "duplicate bank record"; return false; }
            if (!readSound(r, rl, s.bank[tag == TBankA ? 0 : 1], error, mig)) return false;
            have = true; break;
        }
        case TActive:
            if (haveActive || rl != 1) { if (error) *error = "bad active bank record"; return false; }
            s.activeBank = r.u8(); haveActive = true;
            if (s.activeBank > 1) { if (error) *error = "bad active bank"; return false; }
            break;
        case TView: {
            if (haveView || rl < 10) { if (error) *error = "bad view record"; return false; }
            s.view.spectrumVisible = r.u8() != 0;
            const int ri = r.u8(); const double sc = r.f64();
            if (ri > 4 || !std::isfinite(sc) || sc < 0.5 || sc > 4.0) { if (error) *error = "bad view values"; return false; }
            s.view.rangeIdx = ri; s.view.scale = sc; haveView = true;
            r.i = end; break;
        }
        case TSoundRev: {
            if (haveRev || rl < 2) { if (error) *error = "bad sound revision record"; return false; }
            const int a = r.u8(), b = r.u8();
            // a newer, unknown law falls back to the newest one this build implements
            s.bank[0].rev = std::min(a, kSoundRevisionCurrent); s.bank[1].rev = std::min(b, kSoundRevisionCurrent);
            haveRev = true; r.i = end; break;
        }
        case TViewSize: {
            if (haveSize || rl < 8) { if (error) *error = "bad view size record"; return false; }
            const int w = int(r.u32()), h = int(r.u32());
            if (w >= 200 && w <= 16384 && h >= 150 && h <= 16384) { s.view.width = w; s.view.height = h; }
            else if (mig) mig->push_back("ignored implausible saved editor size");
            haveSize = true; r.i = end; break;
        }
        default:
            if (!(flags & kOptional)) { if (error) *error = "unknown required record " + std::to_string(tag); return false; }
            if (mig) mig->push_back("skipped optional record " + std::to_string(tag));
            r.i = end;
        }
        if (!r.ok || r.i != end) { if (error) *error = "record length mismatch"; return false; }
    }
    if (!haveA) { if (error) *error = "missing bank A"; return false; }
    if (!haveRev) {   // saved before 0.3.0: keep the beta.2 EQ and CLIP laws so existing mixes do not change
        s.bank[0].rev = s.bank[1].rev = 0;
        if (mig) mig->push_back("no sound revision: legacy (beta.2) EQ/CLIP laws");
    }
    if (!haveB) { s.bank[1] = s.bank[0]; if (mig) mig->push_back("bank B missing: copied from A"); }
    if (!haveView && mig) mig->push_back("view missing: defaults (spectrum visible, +-6 dB)");
    out = s;  // publish complete snapshot only after full validation
    return true;
}

std::vector<uint8_t> serializePreset(const Preset& p) {
    Writer w;
    { const size_t at = w.beginRecord(TPresetMeta, 0); w.str(p.uuid); w.str(p.name); w.u8(p.factory ? 1 : 0); w.u8(p.approved ? 1 : 0); w.endRecord(at); }
    writeSound(w, TPresetSound, p.sound);
    { const size_t at = w.beginRecord(TPresetRev, kOptional); w.u8(uint8_t(p.sound.rev)); w.endRecord(at); }
    return frame(w.b);
}
bool deserializePreset(const uint8_t* data, size_t size, Preset& out, std::string* error) {
    const uint8_t* pl; uint32_t len;
    if (!unframe(data, size, pl, len, error)) return false;
    Preset p; bool meta = false, snd = false, rev = false; int revValue = 0;
    Reader r{pl, len};
    while (r.i < len) {
        const uint16_t tag = r.u16(), flags = r.u16(); const uint32_t rl = r.u32();
        if (!r.ok || rl > len - r.i) { if (error) *error = "malformed record header"; return false; }
        const size_t end = r.i + rl;
        if (tag == TPresetMeta && !meta) {
            p.uuid = r.str(); p.name = r.str(); p.factory = r.u8() != 0; p.approved = r.u8() != 0; meta = true;
        } else if (tag == TPresetSound && !snd) {
            if (!readSound(r, rl, p.sound, error, nullptr)) return false;
            snd = true;
        } else if (tag == TPresetRev && !rev && rl >= 1) {
            revValue = std::min<int>(r.u8(), kSoundRevisionCurrent); rev = true; r.i = end;
        } else if (tag == TView) {
            r.i = end;  // presets never carry view state; ignore if present
        } else if (flags & kOptional) {
            r.i = end;
        } else { if (error) *error = "unexpected record"; return false; }
        if (!r.ok || r.i != end) { if (error) *error = "record length mismatch"; return false; }
    }
    if (!meta || !snd) { if (error) *error = "incomplete preset"; return false; }
    p.sound.rev = rev ? revValue : 0;   // user presets saved before 0.3.0 recall the legacy laws
    out = p;
    return true;
}

bool writeFileAtomic(const std::string& path, const std::vector<uint8_t>& bytes, std::string* error) {
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) { if (error) *error = "cannot open temporary file"; return false; }
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() && std::fflush(f) == 0;
    std::fclose(f);
    if (!ok) { std::remove(tmp.c_str()); if (error) *error = "write failed"; return false; }
#ifdef _WIN32
    // MoveFileEx(REPLACE_EXISTING) in the Windows adapter; std::rename fails if target exists.
    std::remove(path.c_str());
#endif
    if (std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); if (error) *error = "rename failed"; return false; }
    return true;
}
bool readFile(const std::string& path, std::vector<uint8_t>& bytes) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    bytes.clear();
    uint8_t buf[4096]; size_t k;
    while ((k = std::fread(buf, 1, sizeof buf, f)) > 0) { bytes.insert(bytes.end(), buf, buf + k); if (bytes.size() > kMaxPayload + 16) break; }
    std::fclose(f);
    return true;
}
std::string makeUuid() {
    std::random_device rd;
    uint8_t u[16];
    for (auto& v : u) v = uint8_t(rd());
    u[6] = uint8_t((u[6] & 0x0F) | 0x40); u[8] = uint8_t((u[8] & 0x3F) | 0x80);
    char s[37];
    std::snprintf(s, sizeof s, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
    return s;
}

std::vector<Preset> factoryPresets() {
    struct Set { int band; uint32_t off; double phys; };
    auto make = [](const char* uuid, const char* name, std::initializer_list<Set> sets) {
        Preset p; p.uuid = uuid; p.name = name; p.factory = true; p.approved = false; p.sound = defaultSound();
        const auto& T = paramTable();
        for (const auto& s : sets) {
            const int idx = paramIndex(pid::band(s.band) + s.off);
            p.sound.norm[size_t(idx)] = toNormalized(T[size_t(idx)], s.phys);
        }
        return p;
    };
    // Stable UUIDs for factory entries (generated once). Listening candidates per D10.2.
    return {
        // S6: immutable Init (always first): five conventional EQ bands at zero, edge shelves, Stereo route,
        // default F/Q/slopes, neutral trims, Auto Gain off, not bypassed. Current sound revision.
        make("6f0b8f2e-6a11-4c5e-9d0b-1a5e2a7f0000", "Init", {}),
        make("6f0b8f2e-6a11-4c5e-9d0b-1a5e2a7f0001", "Air Lift (B5 EQ +1.5 dB @12 kHz)", {{5, pid::EqGain, 1.5}}),
        make("6f0b8f2e-6a11-4c5e-9d0b-1a5e2a7f0002", "Low-Mid Optical (B3 COMP -25% @400 Hz)", {{3, pid::Mode, 2}, {3, pid::CompExpand, -25}}),
        make("6f0b8f2e-6a11-4c5e-9d0b-1a5e2a7f0003", "Bass Clip (B1 CLIP -18% @90 Hz, soft 80%)",
             {{1, pid::Mode, 3}, {1, pid::Freq, 90}, {1, pid::ClipDeclip, -18}, {1, pid::Softness, 80}}),
        make("6f0b8f2e-6a11-4c5e-9d0b-1a5e2a7f0004", "Detail (B4 EXPAND +22% @7.5 kHz)",
             {{4, pid::Mode, 2}, {4, pid::Freq, 7500}, {4, pid::CompExpand, 22}}),
        make("6f0b8f2e-6a11-4c5e-9d0b-1a5e2a7f0005", "Quarter Pump (B2 PUMP -5 dB @200 Hz)", {{2, pid::Mode, 1}, {2, pid::PumpDepth, -5}}),
        make("6f0b8f2e-6a11-4c5e-9d0b-1a5e2a7f0006", "Repair 3k (B4 DECLIP +55% @3 kHz)",
             {{4, pid::Mode, 3}, {4, pid::Freq, 3000}, {4, pid::ClipDeclip, 55}}),
        make("6f0b8f2e-6a11-4c5e-9d0b-1a5e2a7f0007", "Bus (B1 +0.8 dB / B5 +0.7 dB)", {{1, pid::EqGain, 0.8}, {5, pid::EqGain, 0.7}}),
    };
}
} // namespace mq5
