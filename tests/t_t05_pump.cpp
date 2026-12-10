#include "mq5_test.h"
#include "dsp/pump.h"

using namespace mq5;

MQ5_TEST("T05", "PUMP envelope: 120 BPM, -5 dB, 1/4: trough 25 ms after beat (0.562341), unity at 400 ms") {
    const auto s = dsp::pumpShape(5, 75);
    const double P = dsp::pumpPeriodQuarters(2, 0); // 1/4
    CHECK_NEAR(P, 1.0, 1e-15);
    const double T = 60.0 * P / 120.0;
    auto gainAt = [&](double sec) { return dbToGain(-5.0 * dsp::pumpEnvelope(dsp::pumpPhase(sec / T * P, P, 0.0), s)); };
    CHECK_NEAR(gainAt(0.025), 0.562341, 1e-6);
    CHECK_NEAR(gainAt(0.400), 1.0, 1e-12);
    CHECK_NEAR(gainAt(0.0), 1.0, 1e-12);
    // full depth point is the max of E
    double best = 0, bestT = 0;
    for (int i = 0; i < 48000; ++i) { const double e = dsp::pumpEnvelope(i / 48000.0, s); if (e > best) { best = e; bestT = i / 48000.0 * T; } }
    mq5test::note("max E %.6f at %.4f s", best, bestT);
    CHECK_NEAR(bestT, 0.025, 1.0 / 48000 * T + 1e-9);
}

MQ5_TEST("T05", "PUMP envelope C2 continuity at joins; normalization when a+r>1; negative pre-roll phase") {
    const auto s = dsp::pumpShape(60, 80);
    CHECK_NEAR(s.a + s.r, 1.0, 1e-15);
    const auto t = dsp::pumpShape(5, 75);
    const double h = 1e-5;
    for (double j : {t.a, t.a + t.r}) {
        const double l = dsp::pumpEnvelope(j - h, t), c = dsp::pumpEnvelope(j, t), r = dsp::pumpEnvelope(j + h, t);
        CHECK_LE(std::fabs(r - l), 1e-9);               // value and slope continuous
        CHECK_LE(std::fabs((r - 2 * c + l) / (h * h)) * h * h, 1e-9);
    }
    CHECK_NEAR(dsp::pumpPhase(-0.25, 1.0, 0.0), 0.75, 1e-15);
    CHECK_NEAR(dsp::pumpPhase(0.1, 1.0, 0.2), 0.9, 1e-15);
    CHECK_NEAR(dsp::pumpPeriodQuarters(2, 1), 1.5, 1e-15);
    CHECK_NEAR(dsp::pumpPeriodQuarters(3, 2), 1.0 / 3.0, 1e-15);
}
