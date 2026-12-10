#include "mq5_test.h"
#include "harness/harness.h"
#include "oracle/fft.h"
#include <map>

using namespace mq5;
using namespace mq5lab;

MQ5_TEST("T02", "latency: reported D; linearized neutral impulse peaks exactly at D (44.1/48/96 kHz)") {
    for (double F : {44100.0, 48000.0, 96000.0}) {
        auto e = makeEngine(F);
        e->diag.linearizeLine = true;
        Buf in(2, std::vector<double>(4096, 0.0));
        in[0][100] = 1.0; in[1][100] = -0.5;
        const auto out = run(*e, in, {}, {512});
        int peak = 0;
        for (int i = 0; i < 4096; ++i) if (std::fabs(out[0][size_t(i)]) > std::fabs(out[0][size_t(peak)])) peak = i;
        mq5test::note("F=%.0f reported D=%.0f, impulse peak at +%.0f", F, e->latency(), peak - 100);
        CHECK(int(e->latency()) == latencyPlan(F).D);
        CHECK(peak - 100 == int(e->latency()));
        CHECK_NEAR(out[1][size_t(peak)] / out[0][size_t(peak)], -0.5, 1e-12);
    }
}

MQ5_TEST("T02", "global settled bypass equals raw input delayed by D, bit-for-bit, float in-place") {
    auto e = makeEngine(48000);
    setPhys(*e, pid::band(3) + pid::EqGain, 9.0);
    setPhys(*e, pid::Bypass, 1.0);
    setPhys(*e, pid::Input, 12.0);
    e->reset();
    Buf in(2, std::vector<double>(20000));
    uint32_t s = 1;
    for (auto& c : in) for (auto& v : c) { s = s * 1664525u + 1013904223u; v = double(float(((s >> 8) / 8388608.0 - 1.0) * 0.9)); }
    const auto out = run(*e, in, {}, {64, 7, 513}, {}, true);
    const int D = int(e->latency());
    bool exact = true;
    for (int c = 0; c < 2; ++c) for (int i = D; i < 20000; ++i) exact = exact && out[size_t(c)][size_t(i)] == in[size_t(c)][size_t(i - D)];
    for (int c = 0; c < 2; ++c) for (int i = 0; i < D; ++i) exact = exact && out[size_t(c)][size_t(i)] == 0.0;
    CHECK(exact);
}

MQ5_TEST("T02", "centre identity: every mode at zero (stored makeup/softness latent) equals the neutral path bit-for-bit") {
    const double F = 48000;
    Buf in = sine(F, 400, 0.5, 30000);
    for (size_t i = 0; i < in[0].size(); ++i) { in[0][i] += 0.3 * std::sin(2 * M_PI * 90 * double(i) / F); in[1][i] *= 0.7; }
    auto ref = makeEngine(F);
    const auto r = run(*ref, in, {}, {256});
    struct Case { const char* name; int band; int mode; };
    for (Case c : {Case{"PUMP", 2, 1}, Case{"COMP", 3, 2}, Case{"CLIP", 1, 3}, Case{"CLIP(B4)", 4, 3}}) {
        auto e = makeEngine(F);
        setPhys(*e, pid::band(c.band) + pid::Mode, c.mode);
        setPhys(*e, pid::band(c.band) + pid::Makeup, 9.0);      // latent, must contribute nothing at centre
        setPhys(*e, pid::band(c.band) + pid::Softness, 90.0);
        setPhys(*e, pid::band(c.band) + pid::EqGain, 6.0);      // stored EQ amount dormant in other modes
        e->reset();
        const auto o = run(*e, in, {}, {256});
        const double d = maxAbsDiff(o, r);
        mq5test::note("mode %.0f centre vs neutral max diff %.3g", c.mode, d);
        (void)c.name;
        CHECK(d == 0.0);
    }
    // Stored makeup after use, then return to centre. The module must be an exact identity
    // immediately (linearized line). With the global line, the only residue is the line's own
    // physical memory of the different signal (valve 4 Hz DC state), which settles to exactly 0.
    Buf longIn = sine(F, 400, 0.5, 120000);
    for (size_t i = 0; i < longIn[0].size(); ++i) longIn[0][i] += 0.3 * std::sin(2 * M_PI * 90 * double(i) / F);
    for (int lin = 1; lin >= 0; --lin) {
        auto r2 = makeEngine(F); r2->diag.linearizeLine = lin;
        const auto rr = run(*r2, longIn, {}, {256});
        auto e = makeEngine(F); e->diag.linearizeLine = lin;
        setPhys(*e, pid::band(3) + pid::Mode, 2); setPhys(*e, pid::band(3) + pid::Makeup, 6.0);
        e->reset();
        std::vector<AbsEvent> ev = {{1000, pid::band(3) + pid::CompExpand, norm(pid::band(3) + pid::CompExpand, -60)},
                                    {9000, pid::band(3) + pid::CompExpand, 0.5}};
        const auto o = run(*e, longIn, ev, {256});
        const long long from = lin ? 12000 : 110000;
        const double d = maxAbsDiff(o, rr, from);
        mq5test::note("COMP -60%% then centre, linearized=%.0f: diff from sample %.0f = %.3g", lin, double(from), d);
        CHECK(d == 0.0);
    }
}

MQ5_TEST("T02", "pass filter retained at creative zero; EQ amount dormant (FILTER ONLY)") {
    const double F = 48000;
    Buf in = sine(F, 40, 0.5, 30000);
    auto a = makeEngine(F), b = makeEngine(F);
    for (auto* e : {a.get(), b.get()}) {
        setPhys(*e, pid::band(1) + pid::Shape, 1); setPhys(*e, pid::band(1) + pid::Freq, 120); setPhys(*e, pid::band(1) + pid::Slope, 3);
    }
    setPhys(*b, pid::band(1) + pid::EqGain, 12.0);   // dormant in pass shape
    setPhys(*b, pid::band(1) + pid::Mode, 2);        // COMP at zero with pass retained
    a->reset(); b->reset();
    const auto oa = run(*a, in, {}, {128}), ob = run(*b, in, {}, {128});
    const double rIn = rms(in[0], 20000, 30000), rOut = rms(oa[0], 20000, 30000);
    mq5test::note("40 Hz through 120 Hz 24 dB/oct HP: %.2f dB", 20 * std::log10(rOut / rIn));
    CHECK(20 * std::log10(rOut / rIn) < -30.0);
    CHECK(maxAbsDiff(oa, ob) == 0.0);
}

MQ5_TEST("T10", "partition invariance: identical output for 1/7/31/64/257/513/4096 and irregular partitions (double and float)") {
    const double F = 44100;
    Buf in = sine(F, 220, 0.6, 40000);
    for (size_t i = 0; i < in[0].size(); ++i) in[1][i] = 0.4 * std::sin(2 * M_PI * 3100 * double(i) / F) + ((i % 9000) == 0 ? 0.9 : 0.0);
    // Each step is an explicit point pair (old value at t-1, new value at t). Under VST3 queue
    // semantics a lone continuous point ramps from the block start, which is legitimately
    // partition dependent; a point pair defines the same one-sample step in every partition.
    std::vector<AbsEvent> ev;
    std::map<uint32_t, double> last;
    auto step = [&](long long t, uint32_t id, double phys) {
        const auto& T = paramTable();
        if (!last.count(id)) last[id] = toNormalized(T[size_t(paramIndex(id))], T[size_t(paramIndex(id))].def);
        ev.push_back({t - 1, id, last[id]});
        ev.push_back({t, id, norm(id, phys)});
        last[id] = norm(id, phys);
    };
    step(2000, pid::band(3) + pid::EqGain, 6.0);
    step(5000, pid::band(2) + pid::Mode, 1);
    step(5000, pid::band(2) + pid::PumpDepth, -8.0);
    step(9000, pid::band(4) + pid::Mode, 2);
    step(9001, pid::band(4) + pid::CompExpand, -50.0);
    step(15000, pid::band(1) + pid::Mode, 3);
    step(15000, pid::band(1) + pid::ClipDeclip, -70.0);
    step(21000, pid::band(5) + pid::Shape, 1);
    step(23000, pid::band(3) + pid::Channel, 2);
    step(26000, pid::band(4) + pid::CompExpand, 40.0);
    step(30000, pid::AutoGain, 1.0);
    step(33000, pid::band(2) + pid::Mode, 3);
    step(33000, pid::band(2) + pid::ClipDeclip, 80.0);
    std::stable_sort(ev.begin(), ev.end(), [](auto& a, auto& b) { return a.time < b.time; });
    TransportPlan tp; tp.bpm = 137;
    auto ref = makeEngine(F);
    const auto r = run(*ref, in, ev, {4096}, tp);
    for (auto part : std::vector<std::vector<int>>{{1}, {7}, {31}, {64}, {257}, {513}, {0, 1, 7, 31, 63, 127, 257, 513}}) {
        auto e = makeEngine(F);
        const auto o = run(*e, in, ev, part, tp);
        const double d = maxAbsDiff(o, r);
        mq5test::note("partition starting %.0f: max diff %.3g", part[0] == 0 ? part[1] : part[0], d);
        CHECK_LE(d, 1e-9);
    }
    auto ef = makeEngine(F), ef2 = makeEngine(F);
    Buf inf = in; for (auto& c : inf) for (auto& v : c) v = double(float(v));
    const auto f1 = run(*ef, inf, ev, {4096}, tp, true), f2 = run(*ef2, inf, ev, {0, 1, 7, 31, 63, 127, 257, 513}, tp, true);
    mq5test::note("float path irregular vs 4096: %.3g", maxAbsDiff(f1, f2));
    CHECK_LE(maxAbsDiff(f1, f2), 2e-6);
}
