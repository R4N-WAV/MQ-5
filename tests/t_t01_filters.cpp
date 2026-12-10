#include "mq5_test.h"
#include "dsp/eq.h"
#include "math/transfer.h"
#include "oracle/fft.h"
#include <complex>
#include <vector>

using namespace mq5;
using cd = std::complex<double>;

namespace {
// Measure a section's response by impulse + exact DFT at chosen frequencies.
template <class F>
std::vector<double> impulse(F&& step, size_t n) {
    // Run until the tail is below 1e-15 for 8192 consecutive samples (>=12 decay
    // constants for every pole used here) or the cap n is reached.
    std::vector<double> h;
    h.reserve(65536);
    size_t quiet = 0;
    for (size_t i = 0; i < n; ++i) {
        const double y = step(i == 0 ? 1.0 : 0.0);
        h.push_back(y);
        quiet = std::fabs(y) < 1e-15 ? quiet + 1 : 0;
        if (quiet > 8192 && i > 64) break;
    }
    return h;
}
size_t decayLen(double fc, double rate, double q) {
    // >= 12 decay constants of the slowest pole, bounded
    (void)fc; (void)q;
    return size_t(rate * 8.0);
}
struct Err { double db{}, deg{}; };
void accumulate(Err& e, cd meas, cd ref) {
    const double rm = std::abs(ref);
    if (mq5lab::db(rm) < -80.0) return;
    e.db = std::max(e.db, std::fabs(mq5lab::db(std::abs(meas)) - mq5lab::db(rm)));
    e.deg = std::max(e.deg, std::fabs(std::arg(meas / ref)) * 180.0 / kPi);
}
std::vector<double> testFreqs(double F) {
    std::vector<double> f;
    const double top = std::min(20000.0, 0.45 * F);
    for (int i = 0; i < 24; ++i) f.push_back(10.0 * std::pow(top / 10.0, i / 23.0));
    return f;
}
}

MQ5_TEST("T01", "bell/shelf impulse responses match independent bilinear analytic response (.01 dB, .1 deg)") {
    Err bellE, lsE, hsE;
    for (double F : {44100.0, 48000.0, 96000.0}) {
        const double R = 2 * F;
        for (double fc : {30.0, 400.0, 3500.0, 0.475 * F}) {
            for (double q : {0.2, 0.7, 5.0}) {
                for (double d : {-18.0, -5.0, 6.0, 18.0}) {
                    const auto bc = dsp::bellCoef(fc, R, q, d);
                    dsp::Bell bell;
                    const auto n = decayLen(fc, R, q);
                    const auto h = impulse([&](double x) { return bell.tick(x, bc); }, n);
                    const auto lc = dsp::shelfCoef(dsp::ShelfSide::Low, fc, R, q, d);
                    const auto hc = dsp::shelfCoef(dsp::ShelfSide::High, fc, R, q, d);
                    dsp::Shelf ls, hs;
                    const auto hl = impulse([&](double x) { return ls.tick(x, lc); }, n);
                    const auto hh = impulse([&](double x) { return hs.tick(x, hc); }, n);
                    const double A = std::pow(10.0, d / 40.0);
                    for (double f : testFreqs(F)) {
                        accumulate(bellE, mq5lab::dftAt(h, f, R), xfer::bell(f, R, fc, bc.k, bc.G));
                        accumulate(lsE, mq5lab::dftAt(hl, f, R), xfer::lowShelf(f, R, fc, lc.K, A));
                        accumulate(hsE, mq5lab::dftAt(hh, f, R), xfer::highShelf(f, R, fc, hc.K, A));
                    }
                }
            }
        }
    }
    mq5test::note("bell worst %.2e dB %.2e deg", bellE.db, bellE.deg);
    mq5test::note("low shelf worst %.2e dB %.2e deg", lsE.db, lsE.deg);
    mq5test::note("high shelf worst %.2e dB %.2e deg", hsE.db, hsE.deg);
    CHECK_LE(bellE.db, 0.01); CHECK_LE(bellE.deg, 0.1);
    CHECK_LE(lsE.db, 0.01); CHECK_LE(lsE.deg, 0.1);
    CHECK_LE(hsE.db, 0.01); CHECK_LE(hsE.deg, 0.1);
}

MQ5_TEST("T01", "bell centre gain, shelf midpoint |H|=A, reciprocity of opposite bells (<1e-10)") {
    double worstCenter = 0, worstMid = 0, worstRecip = 0;
    for (double F : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0}) {
        const double R = 2 * F;
        for (double fc : {10.0, 200.0, 400.0, 16000.0, 0.475 * F}) {
            for (double q : {0.2, 0.7, 5.0}) {
                for (double d : {-18.0, -5.0, 0.0, 5.0, 18.0}) {
                    const auto bc = dsp::bellCoef(fc, R, q, d);
                    worstCenter = std::max(worstCenter, std::fabs(mq5lab::db(std::abs(xfer::bell(fc, R, fc, bc.k, bc.G))) - d));
                    const double A = std::pow(10.0, d / 40.0);
                    const auto lc = dsp::shelfCoef(dsp::ShelfSide::Low, fc, R, q, d);
                    worstMid = std::max(worstMid, std::fabs(mq5lab::db(std::abs(xfer::lowShelf(fc, R, fc, lc.K, A))) - d / 2));
                    // opposite gain pair, same q, impulse cascade (compiled recurrence)
                    const auto b1 = dsp::bellCoef(fc, R, q, d), b2 = dsp::bellCoef(fc, R, q, -d);
                    dsp::Bell x1, x2;
                    for (int i = 0; i < 5000; ++i) {
                        const double x = i == 0 ? 1.0 : 0.0;
                        worstRecip = std::max(worstRecip, std::fabs(x2.tick(x1.tick(x, b1), b2) - x));
                    }
                }
            }
        }
    }
    mq5test::note("centre %.2e dB, shelf midpoint %.2e dB, reciprocal residual %.2e", worstCenter, worstMid, worstRecip);
    CHECK_LE(worstCenter, 1e-9);
    CHECK_LE(worstMid, 1e-9);
    CHECK_LE(worstRecip, 1e-10);
}

MQ5_TEST("T01", "pass filters: match analytic cascade; Butterworth -3 dB at fc for q=.7; asymptotic slopes 6/12/18/24") {
    Err e;
    for (double F : {44100.0, 48000.0, 96000.0}) {
        const double R = 2 * F;
        for (double fc : {30.0, 1000.0, 12000.0}) for (double q : {0.2, 0.7, 5.0}) for (int slope = 0; slope < 4; ++slope)
        for (auto type : {dsp::PassType::HighPass, dsp::PassType::LowPass}) {
            const auto c = dsp::passCoef(type, slope, fc, R, q);
            dsp::PassFilter pf;
            const auto h = impulse([&](double x) { return pf.tick(x, c); }, size_t(R * 8));
            for (double f : testFreqs(F)) {
                // independent analytic cascade
                std::complex<double> H = 1.0;
                const auto p = xfer::pAt(f, R, c.g);
                if (c.firstOrder) H *= type == dsp::PassType::HighPass ? p / (1.0 + p) : 1.0 / (1.0 + p);
                for (int i = 0; i < c.nSections; ++i) {
                    const auto s = xfer::svf(p, c.k[i]);
                    H *= type == dsp::PassType::HighPass ? s.hi : s.lo;
                }
                accumulate(e, mq5lab::dftAt(h, f, R), H);
            }
        }
    }
    mq5test::note("pass cascade worst %.2e dB %.2e deg", e.db, e.deg);
    CHECK_LE(e.db, 0.01); CHECK_LE(e.deg, 0.1);
    const double R = 96000;
    for (int slope = 0; slope < 4; ++slope) {
        for (auto type : {dsp::PassType::HighPass, dsp::PassType::LowPass}) {
            const double fc = type == dsp::PassType::HighPass ? 1000.0 : 100.0;
            const auto c = dsp::passCoef(type, slope, fc, R, 0.7);
            dsp::PassFilter pf;
            const auto h = impulse([&](double x) { return pf.tick(x, c); }, 400000);
            const double atFc = mq5lab::db(std::abs(mq5lab::dftAt(h, fc, R)));
            const double fA = type == dsp::PassType::HighPass ? fc / 16 : fc * 16;
            const double fB = type == dsp::PassType::HighPass ? fc / 32 : fc * 32;
            const double sl = std::fabs(mq5lab::db(std::abs(mq5lab::dftAt(h, fA, R))) - mq5lab::db(std::abs(mq5lab::dftAt(h, fB, R))));
            mq5test::note("order %.0f type %.0f: |H(fc)| %.4f dB", slope + 1.0, double(type), atFc);
            mq5test::note("    asymptotic %.3f dB/oct", sl);
            CHECK_NEAR(atFc, -3.0103, 0.01);
            CHECK_NEAR(sl, 6.0 * (slope + 1), 0.25);
        }
    }
}

MQ5_TEST("T01", "creative shape C=k b: unity and real at fc; |1+(G-1)C|^2 = 1+(G^2-1)|C|^2") {
    double worst = 0, worstC = 0;
    for (double fc : {50.0, 400.0, 6000.0}) for (double q : {0.2, 0.8, 5.0}) {
        const double R = 96000;
        const double g = std::tan(kPi * fc / R);
        const auto C = [&](double f) { return (1.0 / q) * xfer::svf(xfer::pAt(f, R, g), 1.0 / q).bp; };
        worstC = std::max(worstC, std::abs(C(fc) - 1.0));
        for (double G : {0.1, 0.5, 2.0}) for (double f : {20.0, 300.0, 5000.0, 20000.0}) {
            const auto c = C(f);
            worst = std::max(worst, std::fabs(std::norm(1.0 + (G - 1.0) * c) - (1 + (G * G - 1) * std::norm(c))));
        }
    }
    CHECK_LE(worstC, 1e-12);
    CHECK_LE(worst, 1e-12);
}

MQ5_TEST("T01", "bell gain-Q law monotone in q, Qe<=5, relative rise <3.56% at +-6 dB") {
    double maxRise6 = 0; bool mono = true, bounded = true;
    for (double d : {-18.0, -12.0, -6.0, -3.0, 0.0, 6.0, 18.0}) {
        double prev = 0;
        for (int i = 0; i <= 1000; ++i) {
            const double q = 0.2 + 4.8 * i / 1000.0;
            const double Qe = dsp::bellEffectiveQ(q, d);
            if (Qe < prev) mono = false;
            if (Qe > 5.0 + 1e-12) bounded = false;
            prev = Qe;
            if (std::fabs(d) == 6.0) maxRise6 = std::max(maxRise6, Qe / q - 1.0);
        }
    }
    CHECK(mono); CHECK(bounded);
    CHECK_LE(maxRise6, 0.0356);
}
