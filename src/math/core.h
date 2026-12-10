#pragma once
// mq5_math: OS/SDK/editor independent math (D11).
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mq5 {
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kLn10 = 2.30258509299404568402;

inline double dbToGain(double db) noexcept { return std::exp(kLn10 * db / 20.0); }
inline double gainToDb(double g) noexcept { return 20.0 * std::log10(std::max(std::fabs(g), 1e-300)); }
inline double powToDb(double p) noexcept { return 10.0 * std::log10(std::max(p, 1e-15)); }
inline double clamp01(double x) noexcept { return std::clamp(x, 0.0, 1.0); }

/// D06 quintic smoothstep S(t)=t^3(10-15t+6t^2), zero slope and curvature at both ends.
inline double smoothS(double t) noexcept { t = clamp01(t); return t * t * t * (10.0 + t * (-15.0 + 6.0 * t)); }
/// D07 U(a,b,x)=S(clamp((x-a)/(b-a),0,1)).
inline double smoothU(double a, double b, double x) noexcept { return smoothS((x - a) / (b - a)); }

/// D07 one-pole coefficient alpha(tau)=-expm1(-1/(R tau)).
inline double onePoleAlpha(double tauSeconds, double rate) noexcept {
    if (!(tauSeconds > 0.0)) return 1.0;
    return -std::expm1(-1.0 / (rate * tauSeconds));
}

/// Flush values that would become subnormal in recursive state.
inline double flushDenormal(double x) noexcept { return std::fabs(x) < 1e-30 ? 0.0 : x; }

inline bool isFinite(double x) noexcept { return std::isfinite(x); }

/// D02 latency plan. M=ceil(0.006F), H=M+2, L0 main-stage taps, D=H+(L0-1)/2+15.
struct LatencyPlan {
    int M, H, L0, clipPad, D;
};
inline int mainStageTaps(double F) noexcept {
    if (F >= 88200.0) return 33;
    if (F >= 48000.0) return 97;
    return 161; // 44.1 <= F < 48 kHz
}
inline bool supportedRate(double F) noexcept { return F >= 44100.0 && F <= 192000.0; }
inline LatencyPlan latencyPlan(double F) noexcept {
    LatencyPlan p{};
    p.M = static_cast<int>(std::ceil(0.006 * F - 1e-9));
    p.H = p.M + 2;
    p.L0 = mainStageTaps(F);
    p.clipPad = 15; // 8+4+2 nested converter round trips + 1 padded 16F tick (host samples)
    p.D = p.H + (p.L0 - 1) / 2 + p.clipPad;
    return p;
}
} // namespace mq5
