#pragma once
// D03.2 reduced reversible magnetizing branch with linear comparison winding.
#include "math/core.h"

namespace mq5::dsp {
/// Bounded drive conditioning: identity to +-16, tanh shoulder to +-32.
inline double conditionDrive(double x) noexcept {
    const double a = std::fabs(x);
    if (a <= 16.0) return x;
    return std::copysign(16.0 + 16.0 * std::tanh((a - 16.0) / 16.0), x);
}
/// Unique real root of (1+h)u + h beta u^3 = c (analytic sinh form).
inline double magneticSolve(double c, double h, double beta) noexcept {
    const double p = 1.0 + h, b = h * beta;
    if (b <= 0.0) return c / p;
    const double s = std::sqrt(3.0 * b / p);
    return 2.0 / s * std::sinh(std::asinh(1.5 * c / p * s) / 3.0);
}
/// Oracle: bracketed safeguarded Newton (D03.2 stop rule, 8 Newton/48 bracket).
inline double magneticSolveNewton(double c, double h, double beta, int* iters = nullptr) noexcept {
    const double p = 1.0 + h, b = h * beta;
    const double sgn = c < 0 ? -1.0 : 1.0, ac = std::fabs(c);
    double lo = 0.0, hi = ac / p, u = hi;
    int it = 0;
    const double tol = 2e-13 * (1.0 + ac);
    for (int n = 0; n < 8 + 48; ++n, ++it) {
        const double r = p * u + b * u * u * u - ac;
        if (std::fabs(r) <= tol) break;
        if (r > 0) hi = u; else lo = u;
        double un = u - r / (p + 3.0 * b * u * u);
        if (n >= 8 || !(un > lo && un < hi)) un = 0.5 * (lo + hi);
        u = un;
    }
    if (iters) *iters = it;
    return sgn * u;
}

struct MagneticParams { double h{}, beta{0.24}, m{0.08}; };
inline MagneticParams magneticParams(double rate, double fCorner = 35.0, double beta = 0.24, double m = 0.08) noexcept {
    // omega=Rs/L = 2 pi 35, h = omega/(2R).
    return {2.0 * kPi * fCorner / (2.0 * rate), beta, m};
}

struct Magnetic {
    double u{}, z{}, xprev{};
    unsigned excursions{};
    double tick(double x, const MagneticParams& P) noexcept {
        const double xc = conditionDrive(x);
        if (xc != x) ++excursions;
        const double h = P.h, B = P.beta;
        const double phiPrev = u + B * u * u * u;
        const double c = u - h * phiPrev + h * (xc + xprev);
        u = magneticSolve(c, h, B);
        z = ((1.0 - h) * z + h * (xc + xprev)) / (1.0 + h);
        xprev = xc;
        const double phi = u + B * u * u * u;
        return x + P.m * (z - phi);
    }
    void reset() noexcept { u = z = xprev = 0.0; }
    void flush() noexcept { u = flushDenormal(u); z = flushDenormal(z); xprev = flushDenormal(xprev); }
};
} // namespace mq5::dsp
