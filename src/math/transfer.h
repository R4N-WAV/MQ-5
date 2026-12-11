#pragma once
// Analytic bilinear responses (independent oracle for T01). Evaluate the
// continuous prototype at the prewarped bilinear frequency p=(1/g)(1-z^-1)/(1+z^-1).
#include <complex>
#include "core.h"

namespace mq5::xfer {
using cd = std::complex<double>;
/// Normalized prototype variable p at frequency f for corner g=tan(pi fc/R).
inline cd pAt(double f, double rate, double g) noexcept {
    const cd zi = std::polar(1.0, -2.0 * kPi * f / rate);
    return (1.0 - zi) / (g * (1.0 + zi));
}
struct SVF { cd lo, bp, hi; };
inline SVF svf(cd p, double k) noexcept {
    const cd D = p * p + k * p + 1.0;
    return {1.0 / D, p / D, p * p / D};
}
inline cd bell(double f, double rate, double fc, double k, double G) noexcept {
    const auto s = svf(pAt(f, rate, std::tan(kPi * fc / rate)), k);
    return 1.0 + (G - 1.0) * k * s.bp;
}
inline cd lowShelf(double f, double rate, double fc, double K, double A) noexcept {
    const auto s = svf(pAt(f, rate, std::tan(kPi * fc / rate) / std::sqrt(A)), K);
    return s.hi + K * A * s.bp + A * A * s.lo;
}
inline cd highShelf(double f, double rate, double fc, double K, double A) noexcept {
    const auto s = svf(pAt(f, rate, std::tan(kPi * fc / rate) * std::sqrt(A)), K);
    return A * A * s.hi + K * A * s.bp + s.lo;
}
/// Section y = mLow lo + mBand bp + mHigh hi on an SVF at (g,k): the 0.3.0 conventional EQ descriptor.
inline cd matched(double f, double rate, double g, double k, double mLow, double mBand, double mHigh) noexcept {
    const auto s = svf(pAt(f, rate, g), k);
    return mLow * s.lo + mBand * s.bp + mHigh * s.hi;
}
inline cd onePoleLow(double f, double rate, double fc) noexcept {
    const cd p = pAt(f, rate, std::tan(kPi * fc / rate));
    return 1.0 / (1.0 + p);
}
inline cd onePoleHigh(double f, double rate, double fc) noexcept {
    const cd p = pAt(f, rate, std::tan(kPi * fc / rate));
    return p / (1.0 + p);
}
} // namespace mq5::xfer
