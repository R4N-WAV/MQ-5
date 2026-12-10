#include "mq5_test.h"
#include "harness/harness.h"

using namespace mq5;
using namespace mq5lab;

namespace {
Buf noise(double /*F*/, double amp, long long n, uint32_t seed = 3) {
    Buf b(2, std::vector<double>(size_t(n)));
    for (long long i = 0; i < n; ++i) { seed = seed * 1664525u + 1013904223u; const double v = amp * ((seed >> 8) / 8388608.0 - 1.0); b[0][size_t(i)] = v; b[1][size_t(i)] = 0.8 * v; }
    return b;
}
}

MQ5_TEST("T10", "Auto Gain: starts at unity, silence frozen, compensates a +6 dB EQ boost, stable on sustained bass") {
    const double F = 48000;
    {   // silence: stays exactly unity
        auto e = makeEngine(F); setPhys(*e, pid::AutoGain, 1); e->reset();
        Buf sil(2, std::vector<double>(48000 * 2, 0.0));
        double worst = 0;
        run(*e, sil, {}, {512}, {}, false, [&](long long) { worst = std::max(worst, std::fabs(e->meters().autoGainDb)); });
        CHECK(worst == 0.0);
    }
    {   // broad +6 dB bell on noise: applied gain converges near -6 dB-ish loudness correction, bounded
        auto e = makeEngine(F); setPhys(*e, pid::AutoGain, 1);
        setPhys(*e, pid::band(3) + pid::EqGain, 6.0); setPhys(*e, pid::band(3) + pid::Q, 0.2); setPhys(*e, pid::band(3) + pid::Freq, 2000);
        e->reset();
        std::vector<double> trace;
        const auto in = noise(F, 0.3, 48000 * 12);
        const auto out = run(*e, in, {}, {512}, {}, false, [&](long long) { trace.push_back(e->meters().autoGainDb); });
        // compare K-weighted energy of last 3 s: out vs in (delay irrelevant for stationary noise)
        dsp::KWeight ki, ko; ki.setup(F); ko.setup(F);
        double ei = 0, eo = 0;
        for (size_t i = 0; i < in[0].size(); ++i) {
            const double a = ki.tick(in[0][i]), b = ko.tick(out[0][i]);
            if (i > in[0].size() - size_t(3 * F)) { ei += a * a; eo += b * b; }
        }
        const double resid = 10 * std::log10(eo / ei);
        double lastSpread = 0;
        for (size_t k = trace.size() - 200; k < trace.size(); ++k) lastSpread = std::max(lastSpread, std::fabs(trace[k] - trace.back()));
        mq5test::note("applied %.3f dB; residual K-weighted level %.3f dB; spread over last ~2 s %.4f dB", trace.back(), resid, lastSpread);
        CHECK(trace.back() < -1.0 && trace.back() >= -9.0);
        CHECK_LE(std::fabs(resid), 0.5);
        CHECK_LE(lastSpread, 0.1);
    }
    {   // sustained 40 Hz with +12 dB low shelf: no oscillation, bounded
        auto e = makeEngine(F); setPhys(*e, pid::AutoGain, 1);
        setPhys(*e, pid::band(1) + pid::EqGain, 12.0); setPhys(*e, pid::band(1) + pid::Freq, 80);
        e->reset();
        std::vector<double> trace;
        run(*e, sine(F, 40, 0.3, 48000 * 10), {}, {512}, {}, false, [&](long long) { trace.push_back(e->meters().autoGainDb); });
        double lo = 1e9, hi = -1e9;
        for (size_t k = trace.size() - 300; k < trace.size(); ++k) { lo = std::min(lo, trace[k]); hi = std::max(hi, trace[k]); }
        mq5test::note("40 Hz +12 dB shelf: applied %.3f dB, last ~3 s range %.4f dB", trace.back(), hi - lo);
        CHECK(hi - lo < 0.1);
        CHECK(trace.back() >= -9.0 && trace.back() <= 9.0);
    }
}

MQ5_TEST("T05", "PUMP: phase-matched loop == continuous; mismatched jump is crossfaded (no gain step > 0.5 dB/sample)") {
    const double F = 48000;
    auto trace = [&](const TransportPlan& tp) {
        auto e = makeEngine(F);
        setPhys(*e, pid::band(2) + pid::Mode, 1); setPhys(*e, pid::band(2) + pid::PumpDepth, -12.0);
        setPhys(*e, pid::band(2) + pid::Attack, 1.0); setPhys(*e, pid::band(2) + pid::Release, 20.0);
        e->reset();
        std::vector<double> g;
        run(*e, sine(F, 200, 0.2, 48000 * 3), {}, {1}, tp, false, [&](long long) { g.push_back(e->meters().band[1].gainDb); });
        return g;
    };
    TransportPlan cont; cont.bpm = 120;
    TransportPlan loop = cont; loop.jumps = {{48000, 0.0}};          // at 1 s (2 quarters) jump back to 0: same phase for 1/4
    TransportPlan odd = cont; odd.jumps = {{48000, 0.37}};           // off-grid jump
    const auto a = trace(cont), b = trace(loop), c = trace(odd);
    double dLoop = 0, maxStepOdd = 0, maxStepCont = 0;
    for (size_t i = 1; i < a.size(); ++i) {
        dLoop = std::max(dLoop, std::fabs(a[i] - b[i]));
        maxStepOdd = std::max(maxStepOdd, std::fabs(c[i] - c[i - 1]));
        maxStepCont = std::max(maxStepCont, std::fabs(a[i] - a[i - 1]));
    }
    mq5test::note("matched loop vs continuous: %.3g dB; max per-sample step: continuous %.3f, off-grid jump %.3f dB", dLoop, maxStepCont, maxStepOdd);
    CHECK_LE(dLoop, 1e-9);
    CHECK_LE(maxStepOdd, 0.5);
}

MQ5_TEST("T10", "discrete transitions on a steady tone: no clicks (output slope stays within 1.15x the tone's own slope)") {
    const double F = 48000;
    const double f = 300, amp = 0.5;
    const double natural = amp * 2 * M_PI * f / F * 1.6;   // allow modest EQ/line gain on the tone
    std::vector<AbsEvent> ev;
    auto pt = [&](long long t, uint32_t id, double phys) { ev.push_back({t, id, norm(id, phys)}); };
    pt(1000, pid::band(3) + pid::EqGain, 4.0);
    pt(10000, pid::band(3) + pid::Mode, 1); pt(10000, pid::band(3) + pid::PumpDepth, -3.0);
    pt(20000, pid::band(3) + pid::Mode, 2); pt(20000, pid::band(3) + pid::CompExpand, -40.0);
    pt(30000, pid::band(3) + pid::Channel, 1);
    pt(40000, pid::band(1) + pid::Shape, 1); pt(40000, pid::band(1) + pid::Freq, 30);
    pt(50000, pid::band(5) + pid::Shape, 1);
    pt(60000, pid::band(3) + pid::Mode, 3); pt(60000, pid::band(3) + pid::ClipDeclip, -30.0);
    pt(70000, pid::band(3) + pid::BandBypass, 1.0);
    pt(80000, pid::Bypass, 1.0); pt(90000, pid::Bypass, 0.0);
    std::stable_sort(ev.begin(), ev.end(), [](auto& x, auto& y) { return x.time < y.time; });
    auto e = makeEngine(F);
    const auto out = run(*e, sine(F, f, amp, 100000), ev, {64});
    double worst = 0; long long at = 0;
    for (size_t i = 2000; i < out[0].size(); ++i) {
        const double d = std::fabs(out[0][i] - out[0][i - 1]);
        if (d > worst) { worst = d; at = (long long)i; }
    }
    mq5test::note("max |dy| %.4f at %.0f (tone bound %.4f)", worst, double(at), natural);
    CHECK_LE(worst, natural * 1.15);
}

MQ5_TEST("T11", "lifecycle: parameters set before the first prepare survive prepare, re-prepare and rate change") {
    Engine e;                                                       // never prepared
    setPhys(e, pid::band(3) + pid::EqGain, 7.5);                     // regression: must not write out of bounds
    Config c; c.rate = 48000; c.channels = 2; c.maxBlock = 256;
    CHECK(e.prepare(c));
    CHECK_NEAR(toPhysical(paramTable()[size_t(paramIndex(pid::band(3) + pid::EqGain))], e.paramNormalized(pid::band(3) + pid::EqGain)), 7.5, 1e-12);
    c.rate = 96000; CHECK(e.prepare(c));
    CHECK_NEAR(toPhysical(paramTable()[size_t(paramIndex(pid::band(3) + pid::EqGain))], e.paramNormalized(pid::band(3) + pid::EqGain)), 7.5, 1e-12);
    CHECK(e.latency() == unsigned(latencyPlan(96000).D));
    c.rate = 32000; CHECK(!e.prepare(c));                            // unsupported: clear failure
}

MQ5_TEST("T02", "bypass engaged mid-stream: exactly raw from D+240 samples (5 ms finite ramp at 48 kHz), no step") {
    const double F = 48000;
    auto e = makeEngine(F);
    setPhys(*e, pid::band(3) + pid::EqGain, 9.0);
    e->reset();
    Buf in = sine(F, 500, 0.5, 20000);
    const long long t0 = 6000;
    const auto out = run(*e, in, {{t0, pid::Bypass, 1.0}}, {100});
    const long long D = e->latency();
    bool exact = true;
    for (long long i = t0 + D + 240; i < 20000; ++i) exact = exact && out[0][size_t(i)] == in[0][size_t(i - D)];
    CHECK(exact);
    double step = 0;
    for (long long i = t0 + D - 5; i < t0 + D + 250; ++i) step = std::max(step, std::fabs(out[0][size_t(i)] - out[0][size_t(i - 1)]));
    mq5test::note("max per-sample change across the bypass ramp %.4f (tone slope bound %.4f)", step, 0.5 * 2 * M_PI * 500 / F * 2.9);
    CHECK_LE(step, 0.5 * 2 * M_PI * 500 / F * 2.9);   // wet is +9 dB: slope up to ~2.8x the dry tone
}

MQ5_TEST("T14", "analyzer tap is view-only: output identical with tap on/off; hidden view produces no analyzer frames") {
    const double F = 48000;
    Buf in = sine(F, 440, 0.4, 48000);
    auto a = makeEngine(F), b = makeEngine(F);
    for (auto* e : {a.get(), b.get()}) { setPhys(*e, pid::band(3) + pid::Mode, 2); setPhys(*e, pid::band(3) + pid::CompExpand, -40); e->reset(); }
    a->setAnalyzerTap(true);   // expanded editor
    b->setAnalyzerTap(false);  // hidden / compact / closed
    std::vector<float> sink(size_t(1) << 16);
    long long frames = 0;
    const auto oa = run(*a, in, {}, {512}, {}, false, [&](long long) { frames += a->readAnalyzerTap(sink.data(), 1 << 15); });
    const auto ob = run(*b, in, {}, {512});
    CHECK(maxAbsDiff(oa, ob) == 0.0);
    CHECK(b->analyzerTapWrites() == 0ull);
    mq5test::note("visible: %.0f frames delivered to the analyzer; hidden: %.0f writes", double(frames), double(b->analyzerTapWrites()));
    CHECK(frames == 48000);
    // a stalled consumer must not stall audio: no reads at all -> gap flagged, audio unchanged
    auto c = makeEngine(F); setPhys(*c, pid::band(3) + pid::Mode, 2); setPhys(*c, pid::band(3) + pid::CompExpand, -40); c->reset();
    c->setAnalyzerTap(true);
    const auto oc = run(*c, in, {}, {512});
    CHECK(maxAbsDiff(oc, ob) == 0.0);
    CHECK(c->takeAnalyzerGap());
}
