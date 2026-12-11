// EQ3 (D3.6): pass-slope switching against a blend of two fully warmed paths; moving-control block independence.
#include "mq5_test.h"
#include "harness/harness.h"
#include <algorithm>

using namespace mq5;
using namespace mq5lab;

namespace {
Buf twoTone(double F, long long n) {   // sustained bass: 41 Hz + 63 Hz, -12 dBFS each
    Buf b(2, std::vector<double>(size_t(n)));
    for (long long i = 0; i < n; ++i) for (int c = 0; c < 2; ++c)
        b[size_t(c)][size_t(i)] = 0.25 * std::sin(2 * M_PI * 41.0 * double(i) / F) + 0.25 * std::sin(2 * M_PI * 63.0 * double(i) / F + 0.3);
    return b;
}
Buf renderHP(double F, const Buf& in, int slopeA, int slopeB, long long at, bool cold) {
    auto e = makeEngine(F); e->diag.linearizeLine = true; e->diag.coldPassSwitch = cold;
    setPhys(*e, pid::band(1) + pid::Shape, 1); setPhys(*e, pid::band(1) + pid::Freq, 35.0); setPhys(*e, pid::band(1) + pid::Slope, slopeA);
    e->reset();
    std::vector<AbsEvent> ev;
    if (slopeB != slopeA) ev.push_back({at, pid::band(1) + pid::Slope, norm(pid::band(1) + pid::Slope, slopeB)});
    return run(*e, in, ev, {512});
}
// Peak extra error of a switched render relative to the best-aligned raised-cosine blend of two fixed renders.
double extraErrorDb(const Buf& sw, const Buf& a, const Buf& b, long long from, long long to, double F) {
    const long long L = static_cast<long long>(0.010 * F);   // 10 ms transition in host samples
    double best = 1e9;
    for (long long s0 = from - 2 * L; s0 < from + 4 * L; ++s0) {
        double pk = 0;
        for (long long i = from - L; i < to; ++i) {
            const double t = double(i - s0) / double(L);
            const double w = t <= 0 ? 0.0 : (t >= 1 ? 1.0 : 0.5 - 0.5 * std::cos(M_PI * t));
            const double ref = (1 - w) * a[0][size_t(i)] + w * b[0][size_t(i)];
            pk = std::max(pk, std::fabs(sw[0][size_t(i)] - ref));
        }
        best = std::min(best, pk);
    }
    return 20 * std::log10(std::max(best, 1e-300));
}
} // namespace

MQ5_TEST("EQ3", "35 Hz HP 12 -> 24 dB/oct switch on a held bass: warm bank vs cold start, relative to warmed blend") {
    const double F = 48000; const long long n = static_cast<long long>(0.6 * F) + 24000, at = static_cast<long long>(0.6 * F);
    const Buf in = twoTone(F, n);
    const auto a = renderHP(F, in, 1, 1, 0, false), b = renderHP(F, in, 3, 3, 0, false);
    const long long D = makeEngine(F)->latency();
    const auto warm = renderHP(F, in, 1, 3, at, false), cold = renderHP(F, in, 1, 3, at, true);
    const double eW = extraErrorDb(warm, a, b, at + D, at + D + 9600, F);
    const double eC = extraErrorDb(cold, a, b, at + D, at + D + 9600, F);
    mq5test::note("peak extra error vs warmed blend: warm bank %.1f dBFS, cold start (beta.2) %.1f dBFS (pack: cold -14.64)", eW, eC);
    CHECK_LE(eW, -90.0);
    CHECK(eC > -40.0);
    // reverse and 6 <-> 18
    const auto c6 = renderHP(F, in, 0, 0, 0, false), c18 = renderHP(F, in, 2, 2, 0, false);
    const auto w618 = renderHP(F, in, 0, 2, at, false);
    const double e618 = extraErrorDb(w618, c6, c18, at + D, at + D + 9600, F);
    mq5test::note("6 -> 18 dB/oct warm switch: %.1f dBFS", e618);
    CHECK_LE(e618, -90.0);
}

MQ5_TEST("EQ3", "moving EQ controls: identical output for constant, tiny and irregular host blocks (automated F/Q/gain)") {
    const double F = 48000; const long long n = 48000;
    const Buf in = sine(F, 300, 0.3, n);
    // Steps as point pairs (old value at t-1, new at t): the VST3-defined trajectory is then the same in every
    // partition (a lone point legitimately ramps from the block start). The engine smooths F/Q/gain at 2F.
    std::vector<AbsEvent> ev;
    double pf = norm(pid::band(3) + pid::Freq, 400.0), pq = norm(pid::band(3) + pid::Q, 0.7), pg = norm(pid::band(3) + pid::EqGain, 0.0);
    for (long long t = 1000; t < 40000; t += 333) {
        const double u = double(t) / 40000.0;
        const double nf = norm(pid::band(3) + pid::Freq, 200.0 * std::pow(8.0, u)), nq = norm(pid::band(3) + pid::Q, 0.3 + 4.0 * u),
                     ng = norm(pid::band(3) + pid::EqGain, -18.0 + 30.0 * u);
        ev.push_back({t - 1, pid::band(3) + pid::Freq, pf}); ev.push_back({t, pid::band(3) + pid::Freq, nf});
        ev.push_back({t - 1, pid::band(3) + pid::Q, pq}); ev.push_back({t, pid::band(3) + pid::Q, nq});
        ev.push_back({t - 1, pid::band(3) + pid::EqGain, pg}); ev.push_back({t, pid::band(3) + pid::EqGain, ng});
        pf = nf; pq = nq; pg = ng;
    }
    std::stable_sort(ev.begin(), ev.end(), [](const AbsEvent& a, const AbsEvent& b) { return a.time < b.time; });
    auto mk = [&](std::vector<int> part) { auto e = makeEngine(F); e->reset(); return run(*e, in, ev, part); };
    const auto r = mk({4096}), r1 = mk({1, 7, 64, 513, 3}), r2 = mk({32});
    const double d1 = maxAbsDiff(r, r1), d2 = maxAbsDiff(r, r2);
    mq5test::note("max |diff| vs 4096-sample blocks: irregular %.3g, 32-sample %.3g", d1, d2);
    CHECK_LE(d1, 1e-12);
    CHECK_LE(d2, 1e-12);
}
