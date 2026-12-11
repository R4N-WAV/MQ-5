// 0.3.0 conventional EQ (sound revision 1): D3.2-D3.5 static shape, precision and owner-case fixtures (EQ1/EQ2).
#include "mq5_test.h"
#include "dsp/eq.h"
#include "math/transfer.h"
#include "oracle/fft.h"
#include <complex>
#include <vector>

using namespace mq5;
using cd = std::complex<double>;

namespace {
cd analogBell(double f, double f0, double Qe, double d) {
    const double A = std::pow(10.0, d / 40.0); const cd s(0.0, f / f0);
    return (1.0 + s * A / Qe + s * s) / (1.0 + s / (A * Qe) + s * s);
}
cd analogLowShelf(double f, double f0, double K, double d) {
    const double A = std::pow(10.0, d / 40.0), sA = std::sqrt(A); const cd s(0.0, f / f0);
    return (s * s + K * sA * s + A) / (s * s + K * s / sA + 1.0 / A);
}
cd analogHighShelf(double f, double f0, double K, double d) { return std::pow(10.0, d / 20.0) / analogLowShelf(f, f0, K, d); }
cd evalM(double f, double R, const dsp::MatchedCoef& m) { return xfer::matched(f, R, m.g, m.k, m.mLow, m.mBand, m.mHigh); }
double dB(cd v) { return 20.0 * std::log10(std::max(std::abs(v), 1e-300)); }
std::vector<double> grid(double top) {   // 1200 log points 20 Hz..top plus 700 linear above 5 kHz
    std::vector<double> f;
    for (int i = 0; i < 1200; ++i) f.push_back(20.0 * std::pow(top / 20.0, i / 1199.0));
    for (int i = 0; i < 700; ++i) f.push_back(5000.0 + (top - 5000.0) * i / 699.0);
    return f;
}
dsp::MatchedCoef bellWithLaw(double fc, double R, double Qe, double d, bool match) {
    const double A = std::pow(10.0, d / 40.0);
    const double N[3] = {1.0, A / Qe, 1.0}, D[3] = {1.0, 1.0 / (A * Qe), 1.0};
    return dsp::matchedFromAnalog(N, D, fc, R, match);
}
} // namespace

MQ5_TEST("EQ1", "rev 0 descriptor (b=0) reproduces the beta.2 centre-prewarped bell and shelves exactly") {
    double worst = 0;
    for (double F : {44100.0, 48000.0, 96000.0}) {
        const double R = 2 * F;
        for (double fc : {30.0, 400.0, 6000.0, 0.475 * F})
            for (double q : {0.2, 0.7, 5.0})
                for (double d : {-18.0, -1.0, 0.25, 12.0}) {
                    const auto bc = dsp::bellCoef(fc, R, q, d);
                    const auto mb = dsp::matchedBell(fc, R, q, d, dsp::kSoundRevLegacy);
                    const auto lc = dsp::shelfCoef(dsp::ShelfSide::Low, fc, R, q, d);
                    const auto ml = dsp::matchedShelf(dsp::ShelfSide::Low, fc, R, q, d, dsp::kSoundRevLegacy);
                    const auto hc = dsp::shelfCoef(dsp::ShelfSide::High, fc, R, q, d);
                    const auto mh = dsp::matchedShelf(dsp::ShelfSide::High, fc, R, q, d, dsp::kSoundRevLegacy);
                    for (double f : {20.0, 97.0, 1000.0, 7777.0, 0.45 * F}) {
                        worst = std::max(worst, std::abs(evalM(f, R, mb) / xfer::bell(f, R, fc, bc.k, bc.G) - 1.0));
                        worst = std::max(worst, std::abs(evalM(f, R, ml) / xfer::lowShelf(f, R, fc, lc.K, lc.A) - 1.0));
                        worst = std::max(worst, std::abs(evalM(f, R, mh) / xfer::highShelf(f, R, fc, hc.K, hc.A) - 1.0));
                    }
                }
    }
    mq5test::note("worst relative complex difference legacy cell vs b=0 descriptor: %.3g", worst);
    CHECK_LE(worst, 1e-11);
}

MQ5_TEST("EQ1", "D3.4 reproduction: slope matching on the 48 kHz/2x 12 kHz +12 dB/Q .7 bell (beta.2 Q law)") {
    const double R = 96000.0, fc = 12000.0, d = 12.0, Qe = dsp::bellEffectiveQ(0.7, d);
    double eRef = 0, eCand = 0;
    const auto ref = bellWithLaw(fc, R, Qe, d, false), cand = bellWithLaw(fc, R, Qe, d, true);
    for (double f : grid(20000.0)) {
        const double t = dB(analogBell(f, fc, Qe, d));
        eRef = std::max(eRef, std::fabs(dB(evalM(f, R, ref)) - t));
        eCand = std::max(eCand, std::fabs(dB(evalM(f, R, cand)) - t));
    }
    mq5test::note("worst |dB| vs analog: centre-prewarped %.5f, slope-matched %.5f (pack: 1.07311 / .03059)", eRef, eCand);
    CHECK_NEAR(eRef, 1.07311, 2e-3);
    CHECK_NEAR(eCand, 0.03059, 2e-3);
    mq5test::note("gain at 18 kHz: centre-prewarped %.2f dB, slope-matched %.2f dB (pack: 7.25 / 8.12)",
                  dB(evalM(18000.0, R, ref)), dB(evalM(18000.0, R, cand)));
    CHECK_NEAR(dB(evalM(18000.0, R, cand)), 8.12, 0.01);
}

MQ5_TEST("EQ1", "rev 1 qualification grid: bells and shelves within .10 dB of the analog target at 2x (44.1/48 kHz)") {
    for (double F : {44100.0, 48000.0, 96000.0}) {
        const double R = 2 * F, top = std::min(20000.0, 0.475 * F);
        const auto fr = grid(top);
        double wBell = 0, wShelf = 0, wBellRef = 0, wShelfRef = 0;
        for (double fc : {50.0, 120.0, 400.0, 1500.0, 4000.0, 8000.0, 12000.0, std::min(20000.0, 0.475 * F)})
            for (double q : {0.2, 0.7, 1.4, 3.0, 5.0})
                for (double d : {-18.0, -6.0, -1.0, 1.0, 6.0, 18.0}) {
                    const double Qe = dsp::bellQe(q, d, 1), K = dsp::shelfK(q);
                    const auto mb = dsp::matchedBell(fc, R, q, d, 1);
                    const auto rb = bellWithLaw(fc, R, Qe, d, false);
                    const auto ml = dsp::matchedShelf(dsp::ShelfSide::Low, fc, R, q, d, 1);
                    const auto mh = dsp::matchedShelf(dsp::ShelfSide::High, fc, R, q, d, 1);
                    const auto rl = dsp::matchedShelf(dsp::ShelfSide::Low, fc, R, q, d, 0);
                    const auto rh = dsp::matchedShelf(dsp::ShelfSide::High, fc, R, q, d, 0);
                    for (double f : fr) {
                        const double tb = dB(analogBell(f, fc, Qe, d)), tl = dB(analogLowShelf(f, fc, K, d)), th = dB(analogHighShelf(f, fc, K, d));
                        wBell = std::max(wBell, std::fabs(dB(evalM(f, R, mb)) - tb));
                        wBellRef = std::max(wBellRef, std::fabs(dB(evalM(f, R, rb)) - tb));
                        wShelf = std::max({wShelf, std::fabs(dB(evalM(f, R, ml)) - tl), std::fabs(dB(evalM(f, R, mh)) - th)});
                        wShelfRef = std::max({wShelfRef, std::fabs(dB(evalM(f, R, rl)) - tl), std::fabs(dB(evalM(f, R, rh)) - th)});
                    }
                }
        std::printf("      · F=%.1f kHz R=2F: bells worst %.4f dB (centre-prewarp %.4f), shelves worst %.4f dB (centre-prewarp %.4f)\n",
                    F / 1000, wBell, wBellRef, wShelf, wShelfRef);
        CHECK_LE(wBell, 0.10);
        CHECK_LE(wShelf, 0.10);
        CHECK_LE(wBell, 0.2 * wBellRef + 1e-3);   // >= 80 % reduction of the worst case
    }
}

MQ5_TEST("EQ2", "state-increment section matches its own digital transfer (impulse, .01 dB/.1 deg) down to 10 Hz at 384 kHz") {
    double eDb = 0, eDeg = 0;
    for (double R : {88200.0, 96000.0, 384000.0})
        for (double fc : {10.0, 70.0, 400.0, 12000.0})
            for (double q : {0.2, 0.7, 5.0})
                for (double d : {-18.0, -0.1, 0.1, 6.0}) {
                    for (int shape = 0; shape < 3; ++shape) {
                        const auto m = shape == 0 ? dsp::matchedBell(fc, R, q, d, 1)
                                                  : dsp::matchedShelf(shape == 1 ? dsp::ShelfSide::Low : dsp::ShelfSide::High, fc, R, q, d, 1);
                        dsp::Cell c;
                        // long impulse: >= 15 time constants of the slowest pole at 10 Hz
                        // slowest pole of the digital prototype: rate w0 = 2R g; overdamped (k >= 2) -> w0 (k/2 - sqrt(k^2/4 - 1)),
                        // otherwise w0 k/2. Run >= 15 such time constants.
                        const double w0 = 2.0 * R * m.g;
                        const double sig = m.k >= 2.0 ? w0 * (0.5 * m.k - std::sqrt(0.25 * m.k * m.k - 1.0)) : 0.5 * w0 * m.k;
                        const size_t n = size_t(65536.0 + 15.0 * R / sig);
                        std::vector<double> h(std::min<size_t>(n, size_t(1) << 25));
                        for (size_t i = 0; i < h.size(); ++i) h[i] = dsp::MatchedSection::tick(c, i == 0 ? 1.0 : 0.0, m);
                        for (double f : {fc * 0.5, fc, std::min(fc * 2, 0.45 * R / 2)}) {
                            const cd meas = mq5lab::dftAt(h, f, R), ref = evalM(f, R, m);
                            if (dB(ref) < -80) continue;
                            if (std::fabs(dB(meas) - dB(ref)) > 0.01) std::printf("      ! R=%.0f fc=%.0f q=%.1f d=%.1f shape=%d f=%.1f err=%.3g dB n=%zu\n", R, fc, q, d, shape, f, dB(meas) - dB(ref), h.size());
                            eDb = std::max(eDb, std::fabs(dB(meas) - dB(ref)));
                            eDeg = std::max(eDeg, std::fabs(std::arg(meas / ref)) * 180.0 / kPi);
                        }
                    }
                }
    mq5test::note("worst impulse vs digital law: %.2e dB, %.2e deg", eDb, eDeg);
    CHECK_LE(eDb, 0.01);
    CHECK_LE(eDeg, 0.1);
}

MQ5_TEST("EQ2", "rev 1 cut/boost are complex reciprocals; exact centre gain; small edits near the detent") {
    double worst = 0, centre = 0;
    for (double R : {88200.0, 96000.0, 384000.0})
        for (double fc : {10.0, 200.0, 3500.0, 20000.0})
            for (double q : {0.2, 0.7, 5.0})
                for (double d : {0.01, 0.1, 0.25, 0.5, 3.0, 18.0}) {
                    const auto p = dsp::matchedBell(fc, R, q, d, 1), m = dsp::matchedBell(fc, R, q, -d, 1);
                    const auto pl = dsp::matchedShelf(dsp::ShelfSide::Low, fc, R, q, d, 1), ml = dsp::matchedShelf(dsp::ShelfSide::Low, fc, R, q, -d, 1);
                    for (double f : {5.0, fc, 1000.0, 0.45 * R / 2}) {
                        worst = std::max(worst, std::abs(evalM(f, R, p) * evalM(f, R, m) - 1.0));
                        worst = std::max(worst, std::abs(evalM(f, R, pl) * evalM(f, R, ml) - 1.0));
                    }
                    centre = std::max(centre, std::fabs(dB(evalM(fc, R, p)) - d));
                }
    mq5test::note("worst |H(+d)H(-d)-1| = %.2e; worst centre gain error %.2e dB", worst, centre);
    CHECK_LE(worst, 1e-12);
    CHECK_LE(centre, 1e-9);
}

MQ5_TEST("EQ1", "owner case -18 dB/200 Hz/Q .7 at 48 kHz: rev 1 matches the reference shape, rev 0 keeps beta.2") {
    const double R = 96000.0;
    const auto n1 = dsp::matchedBell(200.0, R, 0.7, -18.0, 1), n0 = dsp::matchedBell(200.0, R, 0.7, -18.0, 0);
    // measured beta.2 render (lab/listening): -6.95 dB @ 100 Hz, -6.94 dB @ 400 Hz; Pro-Q 4 reference: -10.43 / -10.44 dB
    mq5test::note("rev0 100/200/400 Hz: %.2f / %.2f / %.2f dB", dB(evalM(100, R, n0)), dB(evalM(200, R, n0)), dB(evalM(400, R, n0)));
    mq5test::note("rev1 100/200/400 Hz: %.2f / %.2f / %.2f dB", dB(evalM(100, R, n1)), dB(evalM(200, R, n1)), dB(evalM(400, R, n1)));
    CHECK_NEAR(dB(evalM(200, R, n1)), -18.0, 1e-9);
    CHECK_NEAR(dB(evalM(100, R, n0)), -7.00, 0.05);
    CHECK_NEAR(dB(evalM(100, R, n1)), -10.98, 0.05);
    CHECK_NEAR(dB(evalM(400, R, n1)), -10.98, 0.05);
}
