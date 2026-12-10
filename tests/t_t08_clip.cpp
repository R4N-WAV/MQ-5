#include "mq5_test.h"
#include "dsp/clip.h"
#include "dsp/halfband.h"
#include "math/core.h"
#include "oracle/fft.h"
#include <vector>

using namespace mq5;

MQ5_TEST("T08", "knee: C1 joins, no negative slope, primitive J matches numeric integral of residual") {
    double worstJ = 0, worstSlopeJump = 0; bool neg = false;
    for (double s : {0.0, 0.1, 0.5, 0.9, 1.0}) {
        const auto k = dsp::Knee::fromSoftness(s);
        // numeric integral of residual (midpoint, fine grid)
        double acc = 0; const double dz = 1e-5;
        for (double z = 0; z < 4.0; z += dz) {
            acc += k.residual(z + 0.5 * dz) * dz;
            const double zz = z + dz;
            if (int(zz / dz + 0.5) % 1000 == 0) worstJ = std::max(worstJ, std::fabs(acc - k.J(zz)));
            const double sl = (k.clipPos(zz + 1e-7) - k.clipPos(zz)) / 1e-7;
            if (sl < -1e-6) neg = true;
        }
        if (k.w > 0) {
            for (double j : {k.l, k.h}) {
                const double sL = (k.clipPos(j) - k.clipPos(j - 1e-7)) / 1e-7, sR = (k.clipPos(j + 1e-7) - k.clipPos(j)) / 1e-7;
                worstSlopeJump = std::max(worstSlopeJump, std::fabs(sL - sR));
            }
        }
    }
    mq5test::note("J vs integral %.2e, slope jump at joins %.2e", worstJ, worstSlopeJump);
    CHECK_LE(worstJ, 1e-8);
    CHECK_LE(worstSlopeJump, 1e-5);
    CHECK(!neg);
}

MQ5_TEST("T08", "divided difference: special cases agree with generic formula; odd symmetry; continuity across softness") {
    double worst = 0;
    for (double s : {0.0, 0.3, 1.0}) {
        const auto k = dsp::Knee::fromSoftness(s);
        for (double u = -3.0; u <= 3.0; u += 0.0137) for (double v = -3.0; v <= 3.0; v += 0.0291) {
            if (std::fabs(v - u) < 1e-3) continue;
            const double g = (k.J(v) - k.J(u)) / (v - u);
            worst = std::max(worst, std::fabs(k.D(u, v) - g));
            worst = std::max(worst, std::fabs(k.D(-u, -v) + k.D(u, v)));
        }
        // near-equal arguments -> residual at midpoint
        for (double u : {0.5, 0.97, 1.02, 1.5, -1.2}) worst = std::max(worst, std::fabs(k.D(u, u + 1e-9) - k.residual(u + 5e-10)));
    }
    mq5test::note("worst D mismatch %.2e", worst);
    CHECK_LE(worst, 1e-10);
    // softness continuity: D at softness eps approaches hard
    const auto h = dsp::Knee::fromSoftness(0.0), e = dsp::Knee::fromSoftness(1e-6);
    CHECK_LE(std::fabs(h.D(0.4, 1.7) - e.D(0.4, 1.7)), 1e-5);
}

MQ5_TEST("T08", "halfband prototypes: pass ripple <.001 dB to 20 kHz, stop peak < -95 dB, DC per polyphase") {
    for (double f : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0, 384000.0, 768000.0}) {
        const int L = f >= 88200.0 ? 33 : (f >= 48000.0 ? 97 : 161);
        const auto h = dsp::designHalfband(L);
        const double R2 = 2 * f; // output rate of the doubling stage
        double ripple = 0, stop = -400;
        for (int i = 0; i <= 4000; ++i) {
            const double fp = 20000.0 * i / 4000.0;
            std::complex<double> H = 0;
            for (int n = 0; n < L; ++n) H += h[n] * std::polar(1.0, -2 * kPi * fp / R2 * n);
            ripple = std::max(ripple, std::fabs(mq5lab::db(std::abs(H))));
            const double fs = f - 20000.0 + (R2 / 2 - (f - 20000.0)) * i / 4000.0; // [f-20k, f]
            std::complex<double> Hs = 0;
            for (int n = 0; n < L; ++n) Hs += h[n] * std::polar(1.0, -2 * kPi * fs / R2 * n);
            stop = std::max(stop, mq5lab::db(std::abs(Hs)));
        }
        double de = 0, dodd = 0;
        for (int n = 0; n < L; ++n) ((n % 2) ? dodd : de) += 2 * h[n];
        mq5test::note("in %.0f taps %.0f: stop %.2f dB", f, L, stop);
        mq5test::note("    ripple %.2e dB, polyphase DC even-odd %.2e", ripple, de - dodd);
        CHECK_LE(ripple, 0.001);
        CHECK_LE(stop, -95.0);
    }
}

MQ5_TEST("T08", "streaming up/down: impulse symmetry, round-trip delay (L-1)/2 at f, DC on both phases") {
    for (int L : {33, 97, 161}) {
        const auto h = dsp::designHalfband(L);
        dsp::Upsampler2 up; dsp::Downsampler2 dn; up.prepare(h); dn.prepare(h);
        std::vector<double> imp, rt;
        double prevOdd = 0.0;
        for (int n = 0; n < 4 * L; ++n) {
            double a, b; up.tick(n == 0 ? 1.0 : 0.0, a, b);
            imp.push_back(a); imp.push_back(b);
            rt.push_back(dn.tick(prevOdd, a)); // decimator consumes (2t-1, 2t), keeps even index
            prevOdd = b;
        }
        double asym = 0;
        const int m = (L - 1) / 2;
        for (int i = 0; i <= m; ++i) asym = std::max(asym, std::fabs(imp[m - i] - imp[m + i]));
        int peak = 0;
        for (int i = 0; i < int(rt.size()); ++i) if (std::fabs(rt[i]) > std::fabs(rt[peak])) peak = i;
        mq5test::note("L=%.0f impulse asymmetry %.1e, round-trip peak at host sample %.0f", L, asym, peak);
        CHECK_LE(asym, 1e-15);
        CHECK(peak == m);
        mq5test::note("    round-trip centre tap %.6f (band-limited, not a delta near F/2)", rt[m]);
        CHECK(rt[m] > 0.8);
        // DC
        dsp::Upsampler2 u2; u2.prepare(h);
        double a = 0, b = 0;
        for (int n = 0; n < 4 * L; ++n) u2.tick(1.0, a, b);
        mq5test::note("    DC phases: %.12f %.12f", a, b);
        CHECK_NEAR(a, 1.0, 1e-4); CHECK_NEAR(b, 1.0, 1e-4);
    }
}
