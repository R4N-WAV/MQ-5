#include "mq5_test.h"
#include "dsp/valve.h"
#include "oracle/circuit.h"
#include "oracle/fft.h"
#include <vector>

using namespace mq5;

MQ5_TEST("T03", "magnetic: analytic sinh root vs bracketed Newton; residual <=1e-10 rel") {
    double worst = 0, worstRes = 0; int maxIt = 0;
    for (double R : {88200.0, 96000.0, 384000.0}) {
        const auto P = dsp::magneticParams(R);
        for (int i = -4000; i <= 4000; ++i) {
            const double c = 40.0 * i / 4000.0 * std::fabs(i / 4000.0) ;
            int it = 0;
            const double a = dsp::magneticSolve(c, P.h, P.beta), n = dsp::magneticSolveNewton(c, P.h, P.beta, &it);
            maxIt = std::max(maxIt, it);
            worst = std::max(worst, std::fabs(a - n) / (1 + std::fabs(c)));
            worstRes = std::max(worstRes, std::fabs((1 + P.h) * a + P.h * P.beta * a * a * a - c) / (1 + std::fabs(c)));
        }
    }
    mq5test::note("analytic vs Newton %.2e, residual %.2e, max iterations %.0f", worst, worstRes, maxIt);
    CHECK_LE(worst, 1e-12);
    CHECK_LE(worstRes, 1e-10);
}

MQ5_TEST("T03", "magnetic: production recursion vs dimensional MNA oracle (state match, normalization sweep)") {
    const double F = 48000, R = 2 * F;
    const double V0 = 1.228 / std::pow(10.0, -18.0 / 20.0);
    double worst = 0, worstScale = 0;
    for (double scale : {1.0, 0.01, 37.0}) {
        const double Rs = 600.0 * scale, L = Rs / (2 * kPi * 35.0);
        mq5lab::MagneticMNA mna(Rs, L, V0, 0.24, R);
        dsp::Magnetic mag;
        const auto P = dsp::magneticParams(R);
        for (int n = 0; n < 40000; ++n) {
            // asymmetric pulses + tone pair, up to +12 dB over full scale
            const double t = n / R;
            double x = 0.9 * std::sin(2 * kPi * 50 * t) + 0.4 * std::sin(2 * kPi * 1000 * t);
            if (n > 20000 && n < 22000) x += 3.0;
            const double y = mag.tick(x, P);
            const double yo = double(mna.tick(x, 0.08L));
            const double e = std::fabs(y - yo);
            worst = std::max(worst, e);
            if (scale != 1.0) worstScale = std::max(worstScale, e);
        }
    }
    mq5test::note("production vs MNA worst %.2e; across Rs/L scaling %.2e", worst, worstScale);
    CHECK_LE(worst, 1e-10);
}

MQ5_TEST("T03", "valve: normalized law vs dimensional 2D triode solve; T(0)=0, T'(0)=1, monotone") {
    mq5lab::TriodeStage tri(100.0L, 100e3L, 1.1e-3L, 2.0L, 400.0L, 0.65L);
    mq5test::note("oracle bias: rho=%.4f, Vg0=%.3f V, Vp0=%.1f V", double(tri.rho), double(tri.Vg0), double(tri.B - tri.Rp * tri.I0));
    CHECK_NEAR(double(tri.rho), 0.55, 1e-12);
    dsp::ValveLaw V;
    double worst = 0, prev = -1e9; bool mono = true; int maxIt = 0;
    for (int i = -3200; i <= 3200; ++i) {
        const double x = i / 100.0;
        int it = 0;
        const double t = dsp::valveT(x, V, &it);
        maxIt = std::max(maxIt, it);
        worst = std::max(worst, std::fabs(t - double(tri.T(x))) / (1 + std::fabs(x)));
        if (t < prev - 1e-15) mono = false;
        prev = t;
    }
    const double d = (dsp::valveT(1e-6, V) - dsp::valveT(-1e-6, V)) / 2e-6;
    mq5test::note("normalized vs dimensional %.2e, T'(0)=%.12f, max iters %.0f", worst, d, maxIt);
    CHECK_LE(worst, 1e-10);
    CHECK(dsp::valveT(0.0, V) == 0.0 || std::fabs(dsp::valveT(0.0, V)) < 1e-15);
    CHECK_NEAR(d, 1.0, 1e-8);
    CHECK(mono);
    mq5test::note("cutoff region: T(-10)=%.4f (constant below cutoff x=%.4f)", dsp::valveT(-10, V), -(1 + V.rho) / V.s);
}

namespace {
struct LineResult { double fund, h2, h3; };
LineResult runLine(double f, double peakDb, double F, double mix, int passes) {
    const double amp = std::pow(10.0, peakDb / 20.0);
    std::vector<double> y(size_t(2 * F));
    for (size_t n = 0; n < y.size(); ++n) y[n] = amp * std::sin(2 * kPi * f * double(n) / F);
    for (int p = 0; p < passes; ++p) {
        dsp::Magnetic mag; dsp::Valve val; val.setup(F);
        const auto P = dsp::magneticParams(F); // probe runs at host rate F like D17
        for (auto& v : y) v = val.tick(mag.tick(v, P), mix);
    }
    const size_t start = size_t(F);
    auto amp1 = [&](double fr) { return std::abs(mq5lab::dftAt(y, fr, F, start)) * 2.0 / F; };
    const double a1 = amp1(f);
    return {mq5lab::db(a1) - peakDb, mq5lab::db(amp1(2 * f) / a1), mq5lab::db(amp1(3 * f) / a1)};
}
}

MQ5_TEST("T03", "D17 line probe reproduced in C++ (mix .12, 48k host-rate probe)") {
    const auto a = runLine(50, -6, 48000, 0.12, 1), b = runLine(1000, -6, 48000, 0.12, 1);
    mq5test::note("50 Hz: fund %.5f dB H2 %.2f H3 %.2f dBc", a.fund, a.h2, a.h3);
    mq5test::note("1 kHz: fund %.5f dB H2 %.2f H3 %.2f dBc", b.fund, b.h2, b.h3);
    CHECK_NEAR(a.fund, -0.00585, 2e-4); CHECK_NEAR(a.h2, -56.62, 0.05); CHECK_NEAR(a.h3, -75.20, 0.05);
    CHECK_NEAR(b.fund, -0.00135, 2e-4); CHECK_NEAR(b.h2, -56.61, 0.05); CHECK_NEAR(b.h3, -85.64, 0.05);
}

MQ5_TEST("T03", "normal-level fundamental change <.1 dB single pass (mix .04, seed), stack growth logged") {
    for (double f : {50.0, 1000.0}) {
        // -18 dBFS RMS = -14.99 dBFS peak
        const auto r = runLine(f, -18.0 + 3.0103, 48000, 0.04, 1);
        mq5test::note("f=%.0f  fund %.5f dB  H2 %.2f dBc", f, r.fund, r.h2);
        mq5test::note("        H3 %.2f dBc", r.h3);
        CHECK_LE(std::fabs(r.fund), 0.1);
    }
    for (int passes : {1, 10, 40}) {
        const auto r = runLine(50, 20 * std::log10(0.5), 48000, 0.04, passes);
        mq5test::note("stack 50 Hz x%.0f: fund %.3f dB H2 %.2f dBc", passes, r.fund, r.h2);
    }
}

MQ5_TEST("T03", "silence in -> exact silence out; offset decays; extreme finite bursts stay finite") {
    dsp::Magnetic mag; dsp::Valve val; val.setup(96000);
    const auto P = dsp::magneticParams(96000);
    double worst = 0;
    for (int n = 0; n < 10000; ++n) worst = std::max(worst, std::fabs(val.tick(mag.tick(0.0, P), 0.04)));
    CHECK(worst == 0.0);
    bool finite = true;
    for (int n = 0; n < 2000; ++n) {
        const double x = (n % 7 == 0) ? 1e12 : -3e9 * (n % 3);
        finite = finite && std::isfinite(val.tick(mag.tick(x, P), 0.04));
    }
    CHECK(finite);
    // recovery: after burst, silence output must decay toward zero (no nondecaying offset)
    double last = 0;
    for (int n = 0; n < 96000 * 4; ++n) last = val.tick(mag.tick(0.0, P), 0.04);
    mq5test::note("residual after 4 s silence following burst: %.3e", last);
    CHECK_LE(std::fabs(last), 1e-6);
    CHECK(mag.excursions > 0);
}
