#include "mq5_test.h"
#include "oracle/halfband_ref.h"
#include <cmath>

using namespace mq5;

MQ5_TEST("T12", "optimized folded halfband == direct-form oracle (33/97/161 taps, random input)") {
    for (int L : {33, 97, 161}) {
        const auto h = dsp::designHalfband(L);
        dsp::Upsampler2 up; dsp::Downsampler2 dn; mq5lab::Upsampler2Ref upR; mq5lab::Downsampler2Ref dnR;
        up.prepare(h); dn.prepare(h); upR.prepare(h); dnR.prepare(h);
        uint32_t s = 17; double worstU = 0, worstD = 0, prevO = 0, prevOR = 0;
        for (int n = 0; n < 20000; ++n) {
            s = s * 1664525u + 1013904223u;
            const double x = ((s >> 8) / 8388608.0 - 1.0) * (n % 5000 == 0 ? 1e6 : 1.0);
            double a, b, ar, br;
            up.tick(x, a, b); upR.tick(x, ar, br);
            worstU = std::max({worstU, std::fabs(a - ar) / (1 + std::fabs(ar)), std::fabs(b - br) / (1 + std::fabs(br))});
            const double d = dn.tick(prevO, a), dr = dnR.tick(prevOR, ar);
            prevO = b; prevOR = br;
            worstD = std::max(worstD, std::fabs(d - dr) / (1 + std::fabs(dr)));
        }
        mq5test::note("L=%.0f: up %.2e, down %.2e (relative, incl. 1e6 spikes)", L, worstU, worstD);
        CHECK_LE(worstU, 1e-13);
        CHECK_LE(worstD, 1e-13);
    }
}

#include "dsp/clip_stage.h"
MQ5_TEST("T12", "CLIP stage skip/replay and D reuse are bit-identical to the plain chain (bursts, automation, softness)") {
    for (double soft : {0.0, 0.5, 1.0}) {
        dsp::ClipStage a, b; a.prepare(); b.prepare(); b.allowSkip = false;
        uint32_t s = 5; double worst = 0; long skipped = 0;
        for (int n = 0; n < 400000; ++n) {
            s = s * 1664525u + 1013904223u;
            const double noise = ((s >> 8) / 8388608.0 - 1.0);
            const int seg = (n / 7000) % 4;
            double v = seg == 0 ? 0.001 * noise : (seg == 1 ? 0.9 * std::sin(0.02 * n) : (seg == 2 ? 1e-6 * noise : 0.3 * noise));
            double T = 0.5;
            if (n > 200000 && n < 260000) T = 0.5 + 0.3 * std::sin(n * 1e-4);   // automation
            if ((n / 997) % 9 == 0) T = 0.2;                                     // steps while quiet
            const auto k = dsp::Knee::fromSoftness(soft);
            const double ra = a.tick(v, T, k), rb = b.tick(v, T, k);
            worst = std::max(worst, std::fabs(ra - rb));
            skipped += a.isSkipping();
        }
        mq5test::note("softness %.1f: max |skip - plain| = %.3g, skipped %.0f of 400000 ticks", soft, worst, double(skipped));
        CHECK(worst == 0.0);
        CHECK(skipped > 50000);
    }
}

MQ5_TEST("T12", "2-lane CLIP stage is bit-identical to two scalar stages") {
    dsp::ClipStageN<2> two; dsp::ClipStage l, r;
    two.prepare(); l.prepare(); r.prepare();
    uint32_t s = 9; double worst = 0;
    for (int n = 0; n < 200000; ++n) {
        s = s * 1664525u + 1013904223u;
        const double a = 0.8 * std::sin(0.013 * n) * ((n / 5000) % 3 ? 1.0 : 1e-4), b = ((s >> 8) / 8388608.0 - 1.0) * ((n / 3000) % 2 ? 0.9 : 1e-5);
        const double T = 0.3 + 0.1 * ((n / 20000) % 3);
        const auto k = dsp::Knee::fromSoftness(((n / 50000) % 3) * 0.5);
        const double v[2] = {a, b}; double o[2];
        two.tick(v, T, k, o);
        // lanes share the skip decision in the 2-lane stage; compare against non-skipping scalars
        worst = std::max({worst, std::fabs(o[0] - l.tick(a, T, k)), std::fabs(o[1] - r.tick(b, T, k))});
    }
    mq5test::note("max lane difference %.3g", worst);
    CHECK(worst == 0.0);
}
