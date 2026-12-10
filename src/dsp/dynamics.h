#pragma once
// D07 shared detector, optical COMP memory and EXPAND detail target.
#include <array>
#include "math/core.h"

namespace mq5::dsp {
struct Smoother {
    double s{};
    double tick(double target, double alpha) noexcept { s += alpha * (target - s); return s; }
    void reset(double v = 0.0) noexcept { s = v; }
};

/// D07.2 soft knee K(z), width W.
inline double softKnee(double z, double W) noexcept {
    if (z <= -0.5 * W) return 0.0;
    if (z >= 0.5 * W) return z;
    const double e = z + 0.5 * W;
    return e * e / (2.0 * W);
}

/// Requested potential reduction (dB, positive) for COMP left intensity c in [0,1].
inline double compRequestDb(double levelDb, double c) noexcept {
    if (c <= 0.0) return 0.0;
    const double theta = -10.0 - 32.0 * c;
    const double r = 3.5;
    return std::min(24.0, c * (1.0 - 1.0 / r) * softKnee(levelDb - theta, 10.0));
}

/// D07.2 light/exposure/trapped-state memory. All alphas precomputed at rate R.
struct OpticalCell {
    double f{}, e{}, t{};
    struct Alphas { double fUp, fDn, e, tUp, rate; };
    static Alphas alphas(double rate) noexcept {
        return {onePoleAlpha(0.009, rate), onePoleAlpha(0.070, rate), onePoleAlpha(0.35, rate),
                onePoleAlpha(0.25, rate), rate};
    }
    /// b = normalized target conductance; returns reduction in dB (>=0).
    double tick(double b, const Alphas& A) noexcept {
        f += (b > f ? A.fUp : A.fDn) * (b - f);
        e += A.e * (b / (1.0 + b) - e);
        const double aT = b > t ? A.tUp : onePoleAlpha(0.50 + 2.5 * e, A.rate);
        t += aT * (b - t);
        const double B = (1.0 - 0.38 * e) * f + 0.38 * e * t;
        return 20.0 * std::log10(1.0 + B);
    }
    void reset() noexcept { f = e = t = 0.0; }
    void flush() noexcept { f = flushDenormal(f); e = flushDenormal(e); t = flushDenormal(t); }
};

/// D07.3 EXPAND detail detector for one lane. Absolute tick counters at rate R.
struct ExpandDetector {
    // configuration
    double aF{}, aM{}, aB{}, aWide{}, aN{}, aRise{}, aFall{};
    int bucketLen{1};
    double fc{1000.0};
    // state
    double pf{}, pm{}, pb{}, pw{};
    double bucketMin{1e9};
    int bucketCount{}; long long tick_{};
    std::array<double, 32> buckets{};
    int nBuckets{}, head{};
    double N{-84.0}, Nsm{-84.0};
    double target{};

    void setup(double rate, double fcHz) noexcept {
        fc = fcHz;
        const double tf = std::max(0.003, 0.35 / fcHz), tm = std::max(0.032, 3.0 * tf);
        aF = onePoleAlpha(tf, rate); aM = onePoleAlpha(tm, rate); aB = onePoleAlpha(0.28, rate);
        aWide = aM; aN = onePoleAlpha(0.15, rate);
        aRise = onePoleAlpha(0.015, rate); aFall = onePoleAlpha(0.004, rate);
        bucketLen = std::max(1, int(std::lround(0.025 * rate)));
    }
    void setCorner(double rate, double fcHz) noexcept {
        // Retain histories; only recompute frequency-dependent times.
        fc = fcHz;
        const double tf = std::max(0.003, 0.35 / fcHz), tm = std::max(0.032, 3.0 * tf);
        aF = onePoleAlpha(tf, rate); aM = onePoleAlpha(tm, rate); aWide = aM;
    }
    void reset() noexcept {
        pf = pm = pb = pw = 0.0; bucketMin = 1e9; bucketCount = 0; tick_ = 0;
        nBuckets = head = 0; N = Nsm = -84.0; target = 0.0;
    }
    /// bandPower: projected band power; widePower: unfiltered bus power. Returns positive dB gain target (before u-engagement).
    double tick(double bandPower, double widePower, double u) noexcept {
        pf += aF * (bandPower - pf); pm += aM * (bandPower - pm); pb += aB * (bandPower - pb);
        pw += aWide * (widePower - pw);
        const double Lf = powToDb(pf), Lm = powToDb(pm), Lb = powToDb(pb), Lw = powToDb(pw);
        // background estimate from complete 25 ms buckets of minimum Lm
        bucketMin = std::min(bucketMin, Lm);
        if (++bucketCount >= bucketLen) {
            if (tick_ > 0) { // exclude the startup bucket
                buckets[head] = bucketMin; head = (head + 1) % 32; nBuckets = std::min(nBuckets + 1, 32);
                if (nBuckets >= 8) {
                    double m1 = 1e9, m2 = 1e9;
                    for (int i = 0; i < nBuckets; ++i) {
                        const double v = buckets[i];
                        if (v < m1) { m2 = m1; m1 = v; } else if (v < m2) m2 = v;
                    }
                    N = std::clamp(m2, -100.0, -48.0);
                }
            }
            bucketMin = 1e9; bucketCount = 0;
        }
        ++tick_;
        Nsm += aN * (N - Nsm);
        const double audible = smoothU(std::max(-78.0, Nsm + 4.0), std::max(-66.0, Nsm + 16.0), Lm);
        const double fine = smoothU(0.3, 3.0, std::fabs(Lf - Lm));
        const double quiet = smoothU(0.0, 12.0, Lb - Lm);
        const double attackGuard = 1.0 - smoothU(3.0, 12.0, Lf - Lm);
        const double hissGuard = 1.0 - smoothU(-6.0, 5.0, Lm - Lw) * smoothU(3500.0, 7500.0, fc);
        const double tgt = 6.0 * u * audible * (0.65 * quiet + 0.35 * fine) * attackGuard * hissGuard;
        target += (tgt > target ? aRise : aFall) * (tgt - target);
        return target * smoothS(u / 0.03);
    }
};
} // namespace mq5::dsp
