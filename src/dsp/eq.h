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

// ---------------------------------------------------------------- 0.3.0 conventional EQ (sound revision 1)
// Sound revisions: 0 = legacy beta.2 law (proportional gain-Q bell, centre-prewarped bell/shelf, absolute CLIP
// ceiling), kept for recall of sessions and presets saved before 0.3.0. 1 = this release (see below).
inline constexpr int kSoundRevLegacy = 0;
inline constexpr int kSoundRevCurrent = 1;

/// Effective analog bell Q for the conventional EQ.
/// rev 0: beta.2 proportional law Qe = q + .32 q (1-(q-.2)/4.8)(d/18)^2.
/// rev 1: sign-symmetric constant bandwidth Qe = q/sqrt2. Calibrated on R4N's -18 dB/200 Hz/Q .7 reference render
///        (best-fit bell Q .493, this law .495; 60-700 Hz shape RMS .045 dB). Cut/boost stay exact reciprocals.
inline double bellQe(double q, double d, int rev) noexcept {
    return rev >= 1 ? q * 0.70710678118654752440 : bellEffectiveQ(q, d);
}

/// D3.3 slope-matched frequency map parameter b = 2θ/sin2θ - 1 (series below |2θ| < .01).
inline double slopeMatchB(double theta) noexcept {
    const double z = 2.0 * theta;
    if (std::fabs(z) < 0.01) { const double z2 = z * z; return z2 / 6.0 + 7.0 * z2 * z2 / 360.0 + 31.0 * z2 * z2 * z2 / 15120.0; }
    return z / std::sin(z) - 1.0;
}
/// Minimum-phase quadratic (n0,n1,n2) whose |.|^2 at v=j sqrt(u) equals |c0+c1 s+c2 s^2|^2 at X = (1+b)u/(1+bu),
/// up to the common factor (1+bu)^2 (guarded form of D3.3; at b = 0 returns c unchanged).
inline void slopeMatchFactor(const double c[3], double b, double n[3]) noexcept {
    const double a = 1.0 + b;
    const double w = b * c[0] - a * c[2];
    const double j = a * b * c[1] * c[1];
    const double n2 = std::hypot(w, std::sqrt(j));
    const double J = w >= 0.0 ? w + n2 : j / (n2 - w);
    n[0] = c[0];
    n[1] = std::sqrt(a * c[1] * c[1] + 2.0 * c[0] * J);
    n[2] = n2;
}
/// Descriptor for one TPT section realising (n0+n1 v+n2 v^2)/(d0+d1 v+d2 v^2), v = j tan(πν/R)/tanθ:
/// y = x + (mLow-1) lo + (mBand-k) bp + (mHigh-1) hi on a cell at (g,k).
struct MatchedCoef { double g{}, k{1.0}, u{}, mLow{1.0}, mBand{1.0}, mHigh{1.0}; };
inline MatchedCoef matchedFromAnalog(const double N[3], const double Dd[3], double fc, double rate, bool slopeMatch) noexcept {
    const double theta = kPi * fc / rate;
    const double b = slopeMatch ? slopeMatchB(theta) : 0.0;
    double n[3], d[3];
    slopeMatchFactor(N, b, n);
    slopeMatchFactor(Dd, b, d);
    MatchedCoef m;
    const double sq = std::sqrt(d[0] * d[2]);
    m.g = std::tan(theta) * std::sqrt(d[0] / d[2]);
    m.k = d[1] / sq;
    m.u = m.g / (1.0 + m.g * (m.g + m.k));
    m.mLow = n[0] / d[0]; m.mBand = n[1] / sq; m.mHigh = n[2] / d[2];
    return m;
}
/// Conventional bell (analog H = (1 + sA/Qe + s^2)/(1 + s/(A Qe) + s^2)).
inline MatchedCoef matchedBell(double fc, double rate, double q, double d, int rev) noexcept {
    const double A = std::pow(10.0, d / 40.0), Qe = bellQe(q, d, rev);
    const double N[3] = {1.0, A / Qe, 1.0}, Dd[3] = {1.0, 1.0 / (A * Qe), 1.0};
    return matchedFromAnalog(N, Dd, fc, rate, rev >= 1);
}
/// Conventional shelves (original second-order law; high = G / low).
inline MatchedCoef matchedShelf(ShelfSide side, double fc, double rate, double q, double d, int rev) noexcept {
    const double A = std::pow(10.0, d / 40.0), K = shelfK(q), sA = std::sqrt(A);
    if (side == ShelfSide::Low) {
        const double N[3] = {A, K * sA, 1.0}, Dd[3] = {1.0 / A, K / sA, 1.0};
        return matchedFromAnalog(N, Dd, fc, rate, rev >= 1);
    }
    const double N[3] = {A, K * A * sA, A * A}, Dd[3] = {A, K * sA, 1.0};
    return matchedFromAnalog(N, Dd, fc, rate, rev >= 1);
}
/// Section on the existing cell state (s1,s2), updated in state-increment form (D3: no subtraction of nearly
/// equal states at bass frequencies). Same state coordinates as Cell, so DC priming and warm state carry over.
struct MatchedSection {
    static double tick(Cell& c, double x, const MatchedCoef& m) noexcept {
        const double db = m.u * ((x - c.s2) - (m.g + m.k) * c.s1);
        const double bp = c.s1 + db;
        const double dl = m.g * bp;
        const double lo = c.s2 + dl;
        const double hi = x - m.k * bp - lo;
        c.s1 += 2.0 * db;
        c.s2 += 2.0 * dl;
        return x + (m.mLow - 1.0) * lo + (m.mBand - m.k) * bp + (m.mHigh - 1.0) * hi;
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
