#pragma once
// D04.2-04.3 static sections, creative shapes and pass filters.
#include "dsp/svf.h"

namespace mq5::dsp {

/// Bell gain-Q interaction (ordinary EQ bells only). q in [.2,5], d signed dB.
inline double bellEffectiveQ(double q, double d) noexcept {
    const double w = (q - 0.2) / 4.8;
    const double r = (d / 18.0) * (d / 18.0);
    return q + 0.32 * q * (1.0 - w) * r;
}
/// Shelf shape: K=sqrt2 (.7/q)^.18 clamped [1.18,1.9].
inline double shelfK(double q) noexcept {
    return std::clamp(std::sqrt(2.0) * std::pow(0.7 / q, 0.18), 1.18, 1.9);
}

struct BellCoef { double g, k, recip, G; };
inline BellCoef bellCoef(double fc, double rate, double q, double d, bool interaction = true) noexcept {
    const double A = std::pow(10.0, d / 40.0);
    const double Qe = interaction ? bellEffectiveQ(q, d) : q;
    BellCoef c{};
    c.g = std::tan(kPi * fc / rate);
    c.k = 1.0 / (A * Qe);
    c.recip = 1.0 / (1.0 + c.g * (c.g + c.k));
    c.G = A * A;
    return c;
}
struct Bell {
    Cell cell;
    double tick(double x, const BellCoef& c) noexcept {
        const auto o = cell.tickR(x, c.g, c.k, c.recip);
        return x + (c.G - 1.0) * c.k * o.bp;
    }
};

enum class ShelfSide { Low, High };
struct ShelfCoef { double g, K, recip, A; ShelfSide side; };
inline ShelfCoef shelfCoef(ShelfSide side, double fc, double rate, double q, double d) noexcept {
    ShelfCoef c{};
    c.A = std::pow(10.0, d / 40.0);
    const double g0 = std::tan(kPi * fc / rate);
    c.g = side == ShelfSide::Low ? g0 / std::sqrt(c.A) : g0 * std::sqrt(c.A);
    c.K = shelfK(q);
    c.recip = 1.0 / (1.0 + c.g * (c.g + c.K));
    c.side = side;
    return c;
}
struct Shelf {
    Cell cell;
    /// At d=0 (A==1) the caller may skip and return x, keeping state warm via tick.
    double tick(double x, const ShelfCoef& c) noexcept {
        const auto o = cell.tickR(x, c.g, c.K, c.recip);
        if (c.side == ShelfSide::Low) return o.hi + c.K * c.A * o.bp + c.A * c.A * o.lo;
        return c.A * c.A * o.hi + c.K * c.A * o.bp + o.lo;
    }
};

/// Creative shape C=k b with k=1/q at frequency fc (unity, real at fc).
struct CreativeCoef { double g, k, recip; };
inline CreativeCoef creativeCoef(double fc, double rate, double q) noexcept {
    CreativeCoef c{};
    c.g = std::tan(kPi * fc / rate);
    c.k = 1.0 / q;
    c.recip = 1.0 / (1.0 + c.g * (c.g + c.k));
    return c;
}
struct CreativeTap {
    Cell cell;
    double tick(double x, const CreativeCoef& c) noexcept { return c.k * cell.tickR(x, c.g, c.k, c.recip).bp; }
};

// ---------------------------------------------------------------- pass filters
enum class PassType { HighPass, LowPass };
/// Slopes index 0..3 -> 6/12/18/24 dB/oct.
struct PassCoef {
    PassType type{};
    int slope{};
    bool firstOrder{};
    double u{};                 // first order coefficient g/(1+g)
    int nSections{};
    double g{};
    double k[2]{}, recip[2]{};
};
inline PassCoef passCoef(PassType type, int slope, double fc, double rate, double q) noexcept {
    PassCoef c{};
    c.type = type;
    c.slope = slope;
    c.g = std::tan(kPi * fc / rate);
    double Qs[2]{};
    switch (slope) {
    case 0: c.firstOrder = true; c.nSections = 0; break;
    case 1: c.nSections = 1; Qs[0] = 0.70710678; break;
    case 2: c.firstOrder = true; c.nSections = 1; Qs[0] = 1.0; break;
    default: c.nSections = 2; Qs[0] = 0.54119610; Qs[1] = 1.30656296; break;
    }
    if (c.nSections > 0) Qs[c.nSections - 1] *= std::clamp(std::pow(q / 0.7, 0.55), 0.48, 1.9);
    c.u = c.g / (1.0 + c.g);
    for (int i = 0; i < c.nSections; ++i) {
        c.k[i] = 1.0 / Qs[i];
        c.recip[i] = 1.0 / (1.0 + c.g * (c.g + c.k[i]));
    }
    return c;
}
struct PassFilter {
    OnePole p1;
    Cell s[2];
    double tick(double x, const PassCoef& c) noexcept {
        double y = x;
        if (c.firstOrder) {
            const auto o = p1.tick(y, c.u);
            y = c.type == PassType::HighPass ? o.hi : o.lo;
        }
        for (int i = 0; i < c.nSections; ++i) {
            const auto o = s[i].tickR(y, c.g, c.k[i], c.recip[i]);
            y = c.type == PassType::HighPass ? o.hi : o.lo;
        }
        return y;
    }
    void reset() noexcept { p1.reset(); s[0].reset(); s[1].reset(); }
    void flush() noexcept { p1.flush(); s[0].flush(); s[1].flush(); }
};
} // namespace mq5::dsp
