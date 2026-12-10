#pragma once
// D08.1 variable knee clip residual with closed-form even primitive (ADAA).
#include "math/core.h"

namespace mq5::dsp {
struct Knee {
    double w{}, l{1.0}, h{1.0};
    static Knee fromSoftness(double softness) noexcept {
        Knee k; k.w = 0.95 * clamp01(softness); k.l = 1.0 - k.w; k.h = 1.0 + k.w; return k;
    }
    /// clipped amplitude for r>=0
    double clipPos(double r) const noexcept {
        if (w <= 0.0) return std::min(r, 1.0);
        if (r <= l) return r;
        if (r >= h) return 1.0;
        return r - (r - l) * (r - l) / (4.0 * w);
    }
    double residual(double z) const noexcept { // f(z)=clip(z)-z, odd
        const double r = std::fabs(z);
        const double m = clipPos(r) - r;   // <= 0
        return z < 0 ? -m : m;
    }
    double J(double z) const noexcept { // even primitive, J(0)=0
        const double r = std::fabs(z);
        if (w <= 0.0) { const double e = std::max(0.0, r - 1.0); return -0.5 * e * e; }
        if (r <= l) return 0.0;
        if (r < h) { const double e = r - l; return -e * e * e / (12.0 * w); }
        return -2.0 * w * w / 3.0 + (r - h) * (1.0 - 0.5 * (r + h));
    }
    int region(double r) const noexcept { return r <= l ? 0 : (r < h ? 1 : 2); }
    /// Divided difference D(u,v)=(J(v)-J(u))/(v-u) with conditioned special cases.
    double D(double u, double v) const noexcept {
        const double au = std::fabs(u), av = std::fabs(v);
        const bool sameSign = (u >= 0) == (v >= 0);
        if (sameSign) {
            const int ru = region(au), rv = region(av);
            const double s = v >= 0 ? (u >= 0 ? 1.0 : -1.0) : -1.0;
            if (ru == rv) {
                if (ru == 0) return 0.0;
                if (ru == 2) return s * (1.0 - 0.5 * (au + av));            // exact midpoint
                if (w > 0.0) {                                               // quadratic knee
                    const double A = au - l, B = av - l;
                    return -s * (A * A + A * B + B * B) / (12.0 * w);
                }
            }
        } else if (au <= l && av <= l) {
            return 0.0;
        }
        const double d = v - u;
        if (std::fabs(d) <= 1e-6 * (1.0 + std::max(au, av))) return residual(0.5 * (u + v));
        return (J(v) - J(u)) / d;
    }
};

/// Centered ADAA residual stream at 16F. tick(z[n+1]) returns c[n] (one tick latency).
struct ClipResidual {
    double zm1{}, z0{};
    double tick(double zNext, const Knee& k) noexcept {
        const double c = 0.5 * (k.D(zm1, z0) + k.D(z0, zNext));
        zm1 = z0; z0 = zNext;
        return c;
    }
    void reset() noexcept { zm1 = z0 = 0.0; }
};
} // namespace mq5::dsp
