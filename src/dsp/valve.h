#pragma once
// D03.3 loaded output valve, reduced 3/2 law, normalized and polarity corrected.
#include "dsp/magnetic.h"

namespace mq5::dsp {
struct ValveLaw { double rho{0.55}, s{0.65}; };

/// Solve p + rho([p]+^1.5 - 1) = 1 + s x; return T(x).
inline double valveT(double x, const ValveLaw& V, int* iters = nullptr) noexcept {
    const double rho = V.rho, s = V.s;
    const double rhs = 1.0 + s * x;
    const double scale = (1.0 + 1.5 * rho) / (1.5 * s);
    if (rhs + rho <= 0.0) { if (iters) *iters = 0; return -scale; } // cutoff: zero current
    // f(p)=p + rho p^1.5 - rho - rhs on [0, rhs+rho], increasing, f(0)<=0... bracket:
    double lo = 0.0, hi = rhs + rho; // f(hi) >= 0, f(0) = -rho-rhs <0
    double p = std::clamp(1.0 + s * x / (1.0 + 1.5 * rho), lo, hi);
    const double tol = 2e-13 * (1.0 + std::fabs(rhs));
    int it = 0;
    for (int n = 0; n < 8 + 48; ++n, ++it) {
        const double sp = std::sqrt(p);
        const double r = p + rho * (p * sp - 1.0) - rhs;
        if (std::fabs(r) <= tol) break;
        if (r > 0) hi = p; else lo = p;
        double pn = p - r / (1.0 + 1.5 * rho * sp);
        if (n >= 8 || !(pn > lo && pn < hi)) pn = 0.5 * (lo + hi);
        p = pn;
    }
    if (iters) *iters = it;
    return (p * std::sqrt(p) - 1.0) * scale;
}

/// DC blocker HP4 on the correction only: g=tan(pi 4/R).
struct DcBlock {
    double b{}, a{}, ePrev{}, d{};
    void setup(double rate, double fc = 4.0) noexcept {
        const double g = std::tan(kPi * fc / rate);
        b = 1.0 / (1.0 + g);
        a = (1.0 - g) / (1.0 + g);
    }
    double tick(double e) noexcept {
        d = b * (e - ePrev) + a * d;
        ePrev = e;
        return d;
    }
    void reset() noexcept { ePrev = d = 0.0; }
    void flush() noexcept { d = flushDenormal(d); ePrev = flushDenormal(ePrev); }
};

struct Valve {
    ValveLaw law{};
    DcBlock hp;
    void setup(double rate) noexcept { hp.setup(rate); }
    /// output = x + HP4{ mix (T(xc) - xc) } with bounded drive applied to the correction only.
    double tick(double x, double mix) noexcept {
        const double xc = conditionDrive(x);
        return x + hp.tick(mix * (valveT(xc, law) - xc));
    }
    void reset() noexcept { hp.reset(); }
};
} // namespace mq5::dsp
