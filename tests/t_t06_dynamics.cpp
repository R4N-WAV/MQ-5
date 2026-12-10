#include "mq5_test.h"
#include "dsp/dynamics.h"
#include <vector>

using namespace mq5;

MQ5_TEST("T06", "COMP request: zero at c=0, below-knee quiet zero, monotone in c at driven level") {
    CHECK(dsp::compRequestDb(0.0, 0.0) == 0.0);
    CHECK(dsp::compRequestDb(-60.0, 0.4) == 0.0);
    double prev = -1; bool mono = true;
    for (int i = 0; i <= 100; ++i) { const double r = dsp::compRequestDb(-12.0, i / 100.0); if (r < prev - 1e-12) mono = false; prev = r; }
    CHECK(mono);
    CHECK(dsp::compRequestDb(0.0, 1.0) <= 24.0);
}

MQ5_TEST("T06", "optical memory: longer exposure -> longer recovery at matched initial reduction") {
    const double R = 96000;
    const auto A = dsp::OpticalCell::alphas(R);
    struct Out { double r0, t50, t90, t01; };
    auto run = [&](double exposure, double b) {
        dsp::OpticalCell oc;
        double red = 0;
        for (int n = 0; n < int(exposure * R); ++n) red = oc.tick(b, A);
        Out o{red, -1, -1, -1};
        for (int n = 0; n < int(20 * R); ++n) {
            const double r = oc.tick(0.0, A);
            const double t = n / R;
            if (o.t50 < 0 && r <= 0.5 * o.r0) o.t50 = t;
            if (o.t90 < 0 && r <= 0.1 * o.r0) o.t90 = t;
            if (o.t01 < 0 && r <= 0.1) { o.t01 = t; break; }
        }
        return o;
    };
    // adjust b so that initial reductions are similar (~6 dB)
    auto match = [&](double exposure) {
        double lo = 0.01, hi = 20;
        for (int i = 0; i < 40; ++i) { const double m = std::sqrt(lo * hi); (run(exposure, m).r0 < 6.0 ? lo : hi) = m; }
        return run(exposure, std::sqrt(lo * hi));
    };
    const auto a = match(0.02), b = match(0.2), c = match(4.0);
    for (auto* o : {&a, &b, &c}) {
        mq5test::note("initial %.2f dB: t50 %.3f s, t90 %.3f s", o->r0, o->t50, o->t90);
        mq5test::note("    within 0.1 dB %.3f s", o->t01);
    }
    CHECK(c.t90 > b.t90 && b.t90 >= a.t90);
    CHECK(c.t01 > a.t01);
}
