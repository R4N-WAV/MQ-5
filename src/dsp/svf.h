#pragma once
// D04.1 trapezoidal RLC cell, exactly as specified (signs included).
#include "math/core.h"

namespace mq5::dsp {
struct Outputs { double lo, bp, hi; };

struct Cell {
    double s1{}, s2{};
    Outputs tick(double x, double g, double k) noexcept {
        const double b = (s1 + g * (x - s2)) / (1.0 + g * (g + k));
        const double l = s2 + g * b;
        const double h = x - k * b - l;
        s1 = 2 * b - s1;
        s2 = 2 * l - s2;
        return {l, b, h};
    }
    /// Variant with the reciprocal precomputed once per stationary segment.
    Outputs tickR(double x, double g, double k, double recip) noexcept {
        const double b = (s1 + g * (x - s2)) * recip;
        const double l = s2 + g * b;
        const double h = x - k * b - l;
        s1 = 2 * b - s1;
        s2 = 2 * l - s2;
        return {l, b, h};
    }
    void flush() noexcept { s1 = flushDenormal(s1); s2 = flushDenormal(s2); }
    void reset() noexcept { s1 = s2 = 0.0; }
};

/// D04.2 first-order complementary taps: u=g/(1+g), low=z+u(x-z), z<-2low-z, high=x-low.
struct OnePole {
    double z{};
    struct LH { double lo, hi; };
    LH tick(double x, double u) noexcept {
        const double low = z + u * (x - z);
        z = 2 * low - z;
        return {low, x - low};
    }
    void flush() noexcept { z = flushDenormal(z); }
    void reset() noexcept { z = 0.0; }
};
} // namespace mq5::dsp
