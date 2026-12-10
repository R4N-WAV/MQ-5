#pragma once
// D10 parameter contract. Stable unsigned 32-bit ParamIDs; never assigned by widget order.
#include <array>
#include <cstdint>
#include "math/param_maps.h"

namespace mq5 {
enum class MapKind : uint8_t { Linear, Expo, Discrete, Bool, Bipolar };
enum class PClass : uint8_t { G, FQ, I, P, X, B };

struct ParamDesc {
    uint32_t id;
    const char* name;      // host name (band prefix added by table)
    MapKind map;
    double a, b;           // range (Linear/Expo), B for Bipolar, count for Discrete
    double defPhysical;    // default physical value (index for Discrete, 0/1 for Bool)
    PClass cls;
    const char* unit;
};

namespace pid {
inline constexpr uint32_t Input = 1, Output = 2, AutoGain = 3, Bypass = 4;
inline constexpr uint32_t band(int i) { return 1000u + 100u * uint32_t(i); } // i = 1..5
enum Off : uint32_t {
    Mode = 0, Shape = 1, Freq = 2, Q = 3, Slope = 4, Channel = 5, BandBypass = 6,
    EqGain = 10, PumpDepth = 11, CompExpand = 12, ClipDeclip = 13,
    Rate = 20, Timing = 21, Attack = 22, Release = 23, Offset = 24,
    Makeup = 30, Softness = 40, Containment = 41
};
} // namespace pid

inline constexpr int kBands = 5;
inline constexpr double kDefaultFreq[kBands] = {70.0, 200.0, 400.0, 3500.0, 12000.0};
inline constexpr bool bandHasShape(int b /*0-based*/) { return b == 0 || b == 4; }

struct BandOffsetDesc { uint32_t off; const char* name; MapKind map; double a, b, def; PClass cls; const char* unit; bool edgeOnly; };
inline constexpr BandOffsetDesc kBandParams[] = {
    {pid::Mode, "Mode", MapKind::Discrete, 4, 0, 0, PClass::X, "", false},
    {pid::Shape, "Shape", MapKind::Discrete, 2, 0, 0, PClass::X, "", true},
    {pid::Freq, "Frequency", MapKind::Expo, 10, 24000, 0 /*per band*/, PClass::FQ, "Hz", false},
    {pid::Q, "Q", MapKind::Expo, 0.2, 5, 0.70, PClass::FQ, "", false},
    {pid::Slope, "Slope", MapKind::Discrete, 4, 0, 1, PClass::X, "dB/oct", true},
    {pid::Channel, "Channel", MapKind::Discrete, 5, 0, 0, PClass::X, "", false},
    {pid::BandBypass, "Bypass", MapKind::Bool, 0, 1, 0, PClass::B, "", false},
    {pid::EqGain, "EQ Gain", MapKind::Bipolar, 18, 0, 0, PClass::G, "dB", false},
    {pid::PumpDepth, "Pump Depth", MapKind::Bipolar, 18, 0, 0, PClass::P, "dB", false},
    {pid::CompExpand, "Comp/Expand", MapKind::Bipolar, 100, 0, 0, PClass::I, "%", false},
    {pid::ClipDeclip, "Clip/Declip", MapKind::Bipolar, 100, 0, 0, PClass::I, "%", false},
    {pid::Rate, "Pump Rate", MapKind::Discrete, 7, 0, 2, PClass::P, "", false},
    {pid::Timing, "Pump Timing", MapKind::Discrete, 3, 0, 0, PClass::P, "", false},
    {pid::Attack, "Pump Attack", MapKind::Expo, 0.5, 100, 5, PClass::P, "%", false},
    {pid::Release, "Pump Release", MapKind::Expo, 0.5, 100, 75, PClass::P, "%", false},
    {pid::Offset, "Pump Offset", MapKind::Linear, -50, 50, 0, PClass::P, "%", false},
    {pid::Makeup, "Comp Makeup", MapKind::Linear, -12, 18, 0, PClass::G, "dB", false},
    {pid::Softness, "Clip Softness", MapKind::Linear, 0, 100, 50, PClass::G, "%", false},
    {pid::Containment, "Clip Containment", MapKind::Linear, 0, 100, 50, PClass::G, "%", false},
};
inline constexpr int kBandOffsetCount = int(sizeof(kBandParams) / sizeof(kBandParams[0]));
inline constexpr int kGlobalCount = 4;
/// Registered parameters: 4 globals + 19 offsets for B1/B5 + 17 for B2..B4.
inline constexpr int kParamCount = kGlobalCount + 2 * kBandOffsetCount + 3 * (kBandOffsetCount - 2);

struct ParamInfo {
    uint32_t id; int band; // band -1 for globals, else 0..4
    uint32_t off; MapKind map; double a, b, def; PClass cls; const char* name; const char* unit;
};

/// Physical value from normalized.
inline double toPhysical(const ParamInfo& p, double n) noexcept {
    switch (p.map) {
    case MapKind::Linear: return maps::linear(n, p.a, p.b);
    case MapKind::Expo: return maps::expo(n, p.a, p.b);
    case MapKind::Discrete: return double(maps::discrete(n, int(p.a)));
    case MapKind::Bool: return maps::boolean(n) ? 1.0 : 0.0;
    case MapKind::Bipolar: return maps::bipolar(n, p.a);
    }
    return 0.0;
}
inline double toNormalized(const ParamInfo& p, double v) noexcept {
    switch (p.map) {
    case MapKind::Linear: return maps::linearInv(v, p.a, p.b);
    case MapKind::Expo: return maps::expoInv(v, p.a, p.b);
    case MapKind::Discrete: return maps::discreteInv(int(std::lround(v)), int(p.a));
    case MapKind::Bool: return v >= 0.5 ? 1.0 : 0.0;
    case MapKind::Bipolar: return maps::bipolarInv(v, p.a);
    }
    return 0.0;
}

/// Static parameter table (built once).
const std::array<ParamInfo, kParamCount>& paramTable();
/// Index of a ParamID in paramTable(), or -1.
int paramIndex(uint32_t id) noexcept;
} // namespace mq5
