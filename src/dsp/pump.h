#pragma once
// D06 tempo PUMP envelope.
#include "math/core.h"

namespace mq5::dsp {
inline constexpr int kRateDenoms[7] = {1, 2, 4, 8, 16, 32, 64};
inline double timingModifier(int idx) noexcept { return idx == 1 ? 1.5 : (idx == 2 ? 2.0 / 3.0 : 1.0); }
/// Period in quarter notes: P=4m/n.
inline double pumpPeriodQuarters(int rateIdx, int timingIdx) noexcept {
    return 4.0 * timingModifier(timingIdx) / kRateDenoms[std::clamp(rateIdx, 0, 6)];
}
struct PumpShape { double a, r; };
/// a,r as fractions of the period; normalize if a+r>1.
inline PumpShape pumpShape(double attackPct, double releasePct) noexcept {
    double a = attackPct / 100.0, r = releasePct / 100.0;
    const double s = a + r;
    if (s > 1.0) { a /= s; r /= s; }
    return {a, r};
}
/// Envelope E(p) in [0,1] for phase p in [0,1).
inline double pumpEnvelope(double p, const PumpShape& s) noexcept {
    if (p < s.a) return smoothS(p / s.a);
    if (p < s.a + s.r) return 1.0 - smoothS((p - s.a) / s.r);
    return 0.0;
}
/// Phase p=fract(Qn/P - o) using floor (handles negative pre-roll).
inline double pumpPhase(double quarters, double periodQ, double offsetFrac) noexcept {
    const double v = quarters / periodQ - offsetFrac;
    return v - std::floor(v);
}
} // namespace mq5::dsp
