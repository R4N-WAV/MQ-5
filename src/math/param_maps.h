#pragma once
// D10.1 normalized <-> physical maps. Normalized values are canonical state.
#include "core.h"

namespace mq5::maps {
inline double linear(double n, double a, double b) noexcept { return a + (b - a) * n; }
inline double linearInv(double v, double a, double b) noexcept { return clamp01((v - a) / (b - a)); }
inline double expo(double n, double a, double b) noexcept { return a * std::pow(b / a, n); }
inline double expoInv(double v, double a, double b) noexcept { return clamp01(std::log(v / a) / std::log(b / a)); }
/// D(v): index into a fixed v-element list.
inline int discrete(double n, int count) noexcept {
    return std::clamp(static_cast<int>(std::lround(clamp01(n) * (count - 1))), 0, count - 1);
}
inline double discreteInv(int idx, int count) noexcept { return count > 1 ? double(idx) / (count - 1) : 0.0; }
inline bool boolean(double n) noexcept { return n >= 0.5; }
/// A(B) bipolar: t=2n-1, value=B t(.45+.55|t|). Exact center at n=.5, no dead band.
inline double bipolar(double n, double B) noexcept {
    const double t = 2.0 * clamp01(n) - 1.0;
    return B * t * (0.45 + 0.55 * std::fabs(t));
}
inline double bipolarInv(double v, double B) noexcept {
    const double av = std::min(std::fabs(v) / B, 1.0);
    const double at = (std::sqrt(0.45 * 0.45 + 2.2 * av) - 0.45) / 1.1;
    return clamp01(0.5 + 0.5 * std::copysign(at, v));
}
} // namespace mq5::maps
