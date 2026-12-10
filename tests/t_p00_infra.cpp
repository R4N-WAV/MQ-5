#include "mq5_test.h"
#include "math/param_maps.h"
#include "dsp/kweight.h"
#include "dsp/halfband.h"

using namespace mq5;

MQ5_TEST("P00", "D02 latency plan reproduces 353 @48k and 362 @44.1k") {
    const auto a = latencyPlan(48000), b = latencyPlan(44100);
    CHECK(a.M == 288 && a.H == 290 && a.L0 == 97 && a.D == 353);
    CHECK(b.M == 265 && b.H == 267 && b.L0 == 161 && b.D == 362);
    for (double F : {88200.0, 96000.0, 176400.0, 192000.0}) {
        const auto p = latencyPlan(F);
        mq5test::note("F=%.0f  D=%.0f samples (%.3f ms)", F, p.D, 1000.0 * p.D / F);
    }
}

MQ5_TEST("P00", "D10 parameter maps: bipolar center, inverse and round trip") {
    CHECK(maps::bipolar(0.5, 18) == 0.0);
    CHECK_NEAR(maps::bipolar(1.0, 18), 18.0, 1e-15);
    CHECK_NEAR(maps::bipolar(0.0, 100), -100.0, 1e-13);
    double worst = 0;
    for (int i = 0; i <= 100000; ++i) {
        const double n = i / 100000.0;
        worst = std::max(worst, std::fabs(maps::bipolarInv(maps::bipolar(n, 18), 18) - n));
        worst = std::max(worst, std::fabs(maps::expoInv(maps::expo(n, 10, 24000), 10, 24000) - n));
        worst = std::max(worst, std::fabs(maps::linearInv(maps::linear(n, -24, 24), -24, 24) - n));
    }
    CHECK_LE(worst, 1e-12);
    mq5test::note("worst normalized round-trip error %.3g", worst);
    // monotone, no dead band near center
    CHECK(maps::bipolar(0.5 + 1e-9, 18) > 0.0);
    CHECK(maps::discrete(0.0, 4) == 0 && maps::discrete(1.0, 4) == 3 && maps::discrete(1.0 / 3, 4) == 1);
}

MQ5_TEST("P00", "BS.1770 K-weighting at 48 kHz matches published coefficients") {
    dsp::Biquad sh, hp;
    dsp::kWeightingCoefs(48000.0, sh, hp);
    CHECK_NEAR(sh.b0, 1.53512485958697, 1e-12);
    CHECK_NEAR(sh.b1, -2.69169618940638, 1e-12);
    CHECK_NEAR(sh.b2, 1.19839281085285, 1e-12);
    CHECK_NEAR(sh.a1, -1.69065929318241, 1e-12);
    CHECK_NEAR(sh.a2, 0.73248077421585, 1e-12);
    CHECK_NEAR(hp.a1, -1.99004745483398, 1e-12);
    CHECK_NEAR(hp.a2, 0.99007225036621, 1e-12);
}
