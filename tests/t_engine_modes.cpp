#include "mq5_test.h"
#include "harness/harness.h"
#include "oracle/fft.h"

using namespace mq5;
using namespace mq5lab;

MQ5_TEST("T04", "routing: disabled projections leak <1e-10 (linear line); dual-mono Mid == Stereo for EQ and COMP") {
    const double F = 48000;
    const long long N = 24000;
    auto pair = [&](double l, double r) {
        Buf b(2, std::vector<double>(N));
        for (long long i = 0; i < N; ++i) { const double s = std::sin(2 * M_PI * 400 * double(i) / F); b[0][size_t(i)] = l * s; b[1][size_t(i)] = r * s; }
        return b;
    };
    struct C { int route; double l, r; };
    // route, input orthogonal to it
    for (C c : {C{1, 0.5, -0.5}, C{2, 0.5, 0.5}, C{3, 0.0, 0.5}, C{4, 0.5, 0.0}}) {
        auto ref = makeEngine(F), e = makeEngine(F);
        for (auto* x : {ref.get(), e.get()}) x->diag.linearizeLine = true;
        setPhys(*e, pid::band(3) + pid::EqGain, 12.0);
        setPhys(*e, pid::band(3) + pid::Channel, c.route);
        e->reset();
        const auto in = pair(c.l, c.r);
        const double d = maxAbsDiff(run(*e, in, {}, {256}), run(*ref, in, {}, {256}));
        mq5test::note("route %.0f with orthogonal input: leak %.3g", c.route, d);
        CHECK_LE(d, 1e-10);
    }
    for (int mode : {0, 2}) {
        auto st = makeEngine(F), mid = makeEngine(F);
        for (auto* x : {st.get(), mid.get()}) {
            x->diag.linearizeLine = true;
            setPhys(*x, pid::band(3) + pid::Mode, mode);
            setPhys(*x, pid::band(3) + pid::EqGain, 6.0);
            setPhys(*x, pid::band(3) + pid::CompExpand, -50.0);
        }
        setPhys(*mid, pid::band(3) + pid::Channel, 1);
        st->reset(); mid->reset();
        const auto in = pair(0.6, 0.6);
        const double d = maxAbsDiff(run(*st, in, {}, {256}), run(*mid, in, {}, {256}));
        mq5test::note("dual mono Stereo vs Mid, mode %.0f: %.3g", mode, d);
        CHECK_LE(d, 1e-10);
    }
}

MQ5_TEST("T04", "overlap: two coincident full CLIP bands equal one copy; orthogonal routes do not compete") {
    const double F = 48000;
    Buf in = sine(F, 400, 0.9, 30000);
    auto one = makeEngine(F), two = makeEngine(F);
    for (auto* e : {one.get(), two.get()}) {
        setPhys(*e, pid::band(3) + pid::Mode, 3); setPhys(*e, pid::band(3) + pid::ClipDeclip, -100.0);
    }
    setPhys(*two, pid::band(2) + pid::Mode, 3); setPhys(*two, pid::band(2) + pid::ClipDeclip, -100.0);
    setPhys(*two, pid::band(2) + pid::Freq, 400.0);
    one->reset(); two->reset();
    const auto a = run(*one, in, {}, {256}), b = run(*two, in, {}, {256});
    auto ref = makeEngine(F);
    const auto r = run(*ref, in, {}, {256});
    double ea = 0, eb = 0, ed = 0;
    for (size_t i = 20000; i < 30000; ++i) { ea += std::pow(a[0][i] - r[0][i], 2); eb += std::pow(b[0][i] - r[0][i], 2); ed += std::pow(a[0][i] - b[0][i], 2); }
    mq5test::note("single correction rms %.4g, double-band rms %.4g, difference rms %.3g", std::sqrt(ea / 1e4), std::sqrt(eb / 1e4), std::sqrt(ed / 1e4));
    CHECK(ea > 1e-6 * 1e4);
    CHECK_LE(std::sqrt(ed / 1e4), 1e-9);
    // Mid vs Side CLIP on a stereo signal: W = 0, both apply fully
    auto ms = makeEngine(F), m = makeEngine(F);
    for (auto* e : {ms.get(), m.get()}) {
        setPhys(*e, pid::band(3) + pid::Mode, 3); setPhys(*e, pid::band(3) + pid::ClipDeclip, -100.0); setPhys(*e, pid::band(3) + pid::Channel, 1);
    }
    setPhys(*ms, pid::band(2) + pid::Mode, 3); setPhys(*ms, pid::band(2) + pid::ClipDeclip, -100.0); setPhys(*ms, pid::band(2) + pid::Channel, 2);
    setPhys(*ms, pid::band(2) + pid::Freq, 400.0);
    ms->reset(); m->reset();
    Buf st = in; for (size_t i = 0; i < st[1].size(); ++i) st[1][i] = 0.2 * st[1][i];
    const auto oms = run(*ms, st, {}, {256}), om = run(*m, st, {}, {256});
    auto toMid = [](const Buf& x, size_t i) { return (x[0][i] + x[1][i]) / std::sqrt(2.0); };
    double dm = 0;
    for (size_t i = 22000; i < 30000; ++i) dm = std::max(dm, std::fabs(toMid(oms, i) - toMid(om, i)));
    mq5test::note("Mid lane with added Side CLIP band vs Mid alone: %.3g (line nonlinearity only)", dm);
    CHECK_LE(dm, 2e-3);
}

MQ5_TEST("T05", "engine PUMP: 120 BPM 1/4 -5 dB trough 25 ms after beat on the control lane; unity at 400 ms") {
    const double F = 48000;
    auto e = makeEngine(F);
    setPhys(*e, pid::band(2) + pid::Mode, 1); setPhys(*e, pid::band(2) + pid::PumpDepth, -5.0);
    e->reset();
    const int H = latencyPlan(F).H, up = (latencyPlan(F).L0 - 1) / 4;
    Buf in(2, std::vector<double>(1, 0.0));
    std::vector<double> trace;
    TransportPlan tp; tp.bpm = 120;
    long long t = 0;
    for (; t < 48000; ++t) {
        const double x[1] = {0.1}; double y[1];
        const double* ip[2] = {x, x}; double* op[2] = {y, y};
        double yb[2][1]; double* opb[2] = {yb[0], yb[1]};
        (void)op;
        e->process<double>(ip, opb, 1, nullptr, 0, transportAt(tp, t, F));
        trace.push_back(e->meters().band[1].gainDb);
    }
    // trace[t] belongs to source time t - H - up
    int best = 0; for (int i = 0; i < int(trace.size()); ++i) if (trace[size_t(i)] < trace[size_t(best)]) best = i;
    const long long srcBest = best - H - up;
    mq5test::note("deepest control at source sample %.0f (expected 1200), value %.4f dB", double(srcBest), trace[size_t(best)]);
    CHECK(std::llabs(srcBest - 1200) <= 1);
    CHECK_NEAR(trace[size_t(best)], -5.0, 0.01);
    const size_t at400 = size_t(19200 + H + up);
    CHECK_NEAR(trace[at400], 0.0, 1e-9);
    // stopped transport: return to unity
    auto s = makeEngine(F);
    setPhys(*s, pid::band(2) + pid::Mode, 1); setPhys(*s, pid::band(2) + pid::PumpDepth, -5.0);
    s->reset();
    TransportPlan stop; stop.playing = false; stop.bpm = 0.0001; // position not moving
    Buf tone = sine(F, 200, 0.5, 24000);
    std::vector<double> tr2;
    run(*s, tone, {}, {64}, stop, false, [&](long long) { tr2.push_back(s->meters().band[1].gainDb); });
    mq5test::note("stopped, settled pump gain %.3g dB", tr2.back());
    CHECK_LE(std::fabs(tr2.back()), 1e-6);
}

MQ5_TEST("T06", "engine COMP @400 Hz: quiet below knee leaves no dip (bit-exact); strong sustained signal reduces; deeper c reduces more") {
    const double F = 48000;
    auto ref = makeEngine(F);
    const Buf quiet = sine(F, 400, 0.001, 30000);
    const auto rq = run(*ref, quiet, {}, {256});
    auto e = makeEngine(F);
    setPhys(*e, pid::band(3) + pid::Mode, 2); setPhys(*e, pid::band(3) + pid::Q, 0.8); setPhys(*e, pid::band(3) + pid::CompExpand, -40.0);
    e->reset();
    const auto oq = run(*e, quiet, {}, {256});
    mq5test::note("quiet -60 dBFS: diff vs neutral %.3g", maxAbsDiff(oq, rq));
    CHECK(maxAbsDiff(oq, rq) == 0.0);
    const Buf loud = sine(F, 400, 0.5, 96000);
    double prevRed = -1;
    for (double c : {-20.0, -40.0, -80.0}) {
        auto x = makeEngine(F);
        setPhys(*x, pid::band(3) + pid::Mode, 2); setPhys(*x, pid::band(3) + pid::Q, 0.8); setPhys(*x, pid::band(3) + pid::CompExpand, c);
        x->reset();
        run(*x, loud, {}, {256});
        const double red = x->meters().band[2].reductionDb;
        mq5test::note("c=%.0f%%: settled reduction %.3f dB", -c, red);
        CHECK(red > prevRed);
        prevRed = red;
    }
    CHECK(prevRed > 0.5);
}

MQ5_TEST("T07", "engine EXPAND: silence stays silent; steady tone ~unchanged; modulated detail on a bed lifted <= 6.01 dB; monotone") {
    const double F = 48000;
    auto mk = [&](double u) {
        auto x = makeEngine(F);
        setPhys(*x, pid::band(4) + pid::Mode, 2); setPhys(*x, pid::band(4) + pid::Freq, 3000); setPhys(*x, pid::band(4) + pid::CompExpand, u);
        x->reset();
        return x;
    };
    {
        auto x = mk(100);
        Buf sil(2, std::vector<double>(20000, 0.0));
        const auto o = run(*x, sil, {}, {256});
        CHECK(maxAbsDiff(o, sil) == 0.0);
    }
    // bed + sparse detail bursts at 3 kHz
    const long long N = 48000 * 3;
    Buf in(2, std::vector<double>(size_t(N)));
    uint32_t s = 7;
    for (long long i = 0; i < N; ++i) {
        s = s * 1664525u + 1013904223u;
        const double noise = ((s >> 8) / 8388608.0 - 1.0) * 0.002;
        const double env = ((i / 2400) % 4 == 0) ? 0.02 : 0.004;
        const double v = noise + env * std::sin(2 * M_PI * 3000 * double(i) / F);
        in[0][size_t(i)] = in[1][size_t(i)] = v;
    }
    double prev = -1;
    for (double u : {25.0, 50.0, 100.0}) {
        auto x = mk(u);
        double maxG = 0;
        run(*x, in, {}, {128}, {}, false, [&](long long) { maxG = std::max(maxG, x->meters().band[3].expandDb); });
        mq5test::note("u=%.0f%%: max detail gain %.3f dB", u, maxG);
        CHECK_LE(maxG, 6.01);
        CHECK(maxG >= prev);
        prev = maxG;
    }
    CHECK(prev > 0.1);
    // steady sine: fine/quiet vanish -> negligible gain after settling
    auto x = mk(100);
    double last = 0;
    run(*x, sine(F, 3000, 0.1, 96000), {}, {256}, {}, false, [&](long long) { last = x->meters().band[3].expandDb; });
    mq5test::note("steady tone settled expand gain %.4f dB", last);
    CHECK_LE(last, 0.05);
}

MQ5_TEST("T09", "engine DECLIP: unknown-mask 200 Hz/1 kHz .8 rail through B1 wide low tap improves error >= 6 dB vs clipped") {
    const double F = 48000;
    for (double f : {200.0, 1000.0}) {
        const long long N = 48000;
        Buf x(2, std::vector<double>(size_t(N))), u = x;
        for (long long i = 0; i < N; ++i) for (int c = 0; c < 2; ++c) {
            x[size_t(c)][size_t(i)] = std::sin(2 * M_PI * f * double(i) / F + 0.27);
            u[size_t(c)][size_t(i)] = std::clamp(x[size_t(c)][size_t(i)], -0.8, 0.8);
        }
        auto eref = makeEngine(F), eclip = makeEngine(F), erep = makeEngine(F);
        for (auto* e : {eref.get(), eclip.get(), erep.get()}) e->diag.linearizeLine = true;
        setPhys(*erep, pid::band(1) + pid::Mode, 3); setPhys(*erep, pid::band(1) + pid::Freq, 22000); setPhys(*erep, pid::band(1) + pid::ClipDeclip, 100);
        erep->reset();
        const auto ro = run(*eref, x, {}, {256}), rc = run(*eclip, u, {}, {256}), rr = run(*erep, u, {}, {256});
        double a = 0, b = 0;
        for (size_t i = 2000; i < size_t(N); ++i) { a += std::pow(ro[0][i] - rc[0][i], 2); b += std::pow(ro[0][i] - rr[0][i], 2); }
        const double imp = 10 * std::log10(a / b);
        mq5test::note("f=%.0f engine-level improvement %.2f dB", f, imp);
        CHECK(imp >= 6.0);
    }
    // clean input: zero correction exactly
    auto e = makeEngine(F), r = makeEngine(F);
    setPhys(*e, pid::band(1) + pid::Mode, 3); setPhys(*e, pid::band(1) + pid::ClipDeclip, 100); e->reset();
    const Buf clean = sine(F, 1000, 0.7, 30000);
    CHECK(maxAbsDiff(run(*e, clean, {}, {256}), run(*r, clean, {}, {256})) == 0.0);
}
