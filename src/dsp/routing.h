#pragma once
// D05 channel projections. Orthonormal M/S; projection v=a^T x, write back x += a (y - v).
#include "math/core.h"

namespace mq5::dsp {
enum class Route { Stereo = 0, Mid, Side, Left, Right };
struct Vec2 { double l, r; };
inline constexpr double kInvSqrt2 = 0.70710678118654752440;
inline Vec2 routeVector(Route r) noexcept {
    switch (r) {
    case Route::Mid: return {kInvSqrt2, kInvSqrt2};
    case Route::Side: return {kInvSqrt2, -kInvSqrt2};
    case Route::Left: return {1.0, 0.0};
    case Route::Right: return {0.0, 1.0};
    default: return {0.0, 0.0};
    }
}
/// Detector normalization: M/S projected amplitude scaled by 1/sqrt2 to match dual-mono calibration.
inline double detectorScale(Route r) noexcept { return (r == Route::Mid || r == Route::Side) ? kInvSqrt2 : 1.0; }
/// Mono bus availability: Right and Side are silent projections on mono.
inline bool routeAvailableMono(Route r) noexcept { return !(r == Route::Right || r == Route::Side); }
} // namespace mq5::dsp
