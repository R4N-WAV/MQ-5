#include "view/response.h"

#include <cmath>
#include "dsp/eq.h"
#include "dsp/routing.h"
#include "math/transfer.h"

namespace mq5::view {
namespace {
Mat2 mul(const Mat2& x, const Mat2& y) {
    return {x.a * y.a + x.b * y.c, x.a * y.b + x.b * y.d, x.c * y.a + x.d * y.c, x.c * y.b + x.d * y.d};
}
Mat2 routed(cd H, int route) {
    if (route == int(dsp::Route::Stereo)) return {H, 0, 0, H};
    const auto a = dsp::routeVector(dsp::Route(route));
    const cd g = H - 1.0;
    return {1.0 + g * a.l * a.l, g * a.l * a.r, g * a.r * a.l, 1.0 + g * a.r * a.r};
}
double phys(const std::array<double, kParamCount>& n, uint32_t id) {
    const int i = paramIndex(id); return toPhysical(paramTable()[size_t(i)], n[size_t(i)]);
}
} // namespace

Traces eqResponse(const std::array<double, kParamCount>& n, double F, int points, int rev) {
    const double R = 2.0 * F, fmax = std::min(24000.0, 0.475 * F);
    Traces t; t.f.resize(size_t(points)); t.dbL = t.dbR = t.dbM = t.dbS = std::vector<double>(size_t(points));
    for (int k = 0; k < points; ++k) {
        const double f = 10.0 * std::pow(fmax / 10.0, double(k) / (points - 1));
        t.f[size_t(k)] = f;
        Mat2 Htot;
        // group 1: pass filters (B1 HP, B5 LP), group 2: static EQ, in band order
        for (int group = 0; group < 2; ++group) {
            for (int b = 0; b < kBands; ++b) {
                const uint32_t base = pid::band(b + 1);
                if (phys(n, base + pid::BandBypass) >= 0.5) continue;
                const int mode = int(phys(n, base + pid::Mode));
                const int shape = bandHasShape(b) ? int(phys(n, base + pid::Shape)) : 0;
                const int route = int(phys(n, base + pid::Channel));
                const double fc = std::min(phys(n, base + pid::Freq), 0.475 * F), q = phys(n, base + pid::Q);
                cd H = 1.0;
                if (group == 0) {
                    if (!(bandHasShape(b) && shape == 1)) continue;
                    const auto c = dsp::passCoef(b == 0 ? dsp::PassType::HighPass : dsp::PassType::LowPass, int(phys(n, base + pid::Slope)), fc, R, q);
                    const auto p = xfer::pAt(f, R, c.g);
                    if (c.firstOrder) H *= b == 0 ? p / (1.0 + p) : 1.0 / (1.0 + p);
                    for (int s = 0; s < c.nSections; ++s) { const auto v = xfer::svf(p, c.k[s]); H *= b == 0 ? v.hi : v.lo; }
                } else {
                    if (mode != 0 || shape == 1) continue;   // EQ mode only; FILTER ONLY when Pass
                    const double d = phys(n, base + pid::EqGain);
                    if (d == 0.0) continue;
                    if (rev >= 1) {
                        const auto m = bandHasShape(b) ? dsp::matchedShelf(b == 0 ? dsp::ShelfSide::Low : dsp::ShelfSide::High, fc, R, q, d, rev)
                                                       : dsp::matchedBell(fc, R, q, d, rev);
                        H = xfer::matched(f, R, m.g, m.k, m.mLow, m.mBand, m.mHigh);
                    } else if (bandHasShape(b)) {
                        const auto c = dsp::shelfCoef(b == 0 ? dsp::ShelfSide::Low : dsp::ShelfSide::High, fc, R, q, d);
                        H = b == 0 ? xfer::lowShelf(f, R, fc, c.K, c.A) : xfer::highShelf(f, R, fc, c.K, c.A);
                    } else {
                        const auto c = dsp::bellCoef(fc, R, q, d);
                        H = xfer::bell(f, R, fc, c.k, c.G);
                    }
                }
                const Mat2 Hi = routed(H, route);
                Htot = mul(Hi, Htot);
                if (route != int(dsp::Route::Stereo)) t.crossfeed = true;
            }
        }
        // drive with L only / R only for the L and R traces; M and S unit vectors for the M/S traces
        const double s2 = std::sqrt(0.5);
        auto db = [](cd v) { return 20.0 * std::log10(std::max(std::abs(v), 1e-12)); };
        t.dbL[size_t(k)] = db(Htot.a); t.dbR[size_t(k)] = db(Htot.d);
        const cd mm = s2 * (s2 * (Htot.a + Htot.b) + s2 * (Htot.c + Htot.d));   // M -> M
        const cd ss = s2 * (s2 * (Htot.a - Htot.b) - s2 * (Htot.c - Htot.d));   // S -> S
        t.dbM[size_t(k)] = db(mm); t.dbS[size_t(k)] = db(ss);
    }
    return t;
}
} // namespace mq5::view
