// 0.3.0 S2: tempo PUMP independent of level and transport state (S2.1); amount-driven level-relative CLIP (S2.2).
#include "mq5_test.h"
#include "harness/harness.h"
#include <random>

using namespace mq5;
using namespace mq5lab;

namespace {
Buf gen(double F, long long n, int kind, double amp) {   // 0 silence, 1 sine 200 Hz, 2 noise, 3 sine 5 kHz
    Buf b(2, std::vector<double>(size_t(n), 0.0));
    std::mt19937 rng(7); std::normal_distribution<double> nd(0.0, amp * 0.3);
    for (long long i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) {
            double v = 0;
            if (kind == 1) v = amp * std::sin(2 * M_PI * 200.0 * double(i) / F);
            if (kind == 2) v = nd(rng);
            if (kind == 3) v = amp * std::sin(2 * M_PI * 5000.0 * double(i) / F);
            b[size_t(c)][size_t(i)] = v;
        }
    return b;
}
std::vector<double> pumpTrace(double F, const Buf& in, const TransportPlan& tp, int block = 64) {
    auto e = makeEngine(F);
    setPhys(*e, pid::band(2) + pid::Mode, 1); setPhys(*e, pid::band(2) + pid::PumpDepth, -5.0);
    e->reset();
    std::vector<double> tr;
    run(*e, in, {}, {block}, tp, false, [&](long long) { tr.push_back(e->meters().band[1].gainDb); });
    return tr;
}
double minOf(const std::vector<double>& v, size_t a, size_t b) { double m = 0; for (size_t i = a; i < b && i < v.size(); ++i) m = std::min(m, v[i]); return m; }
} // namespace

MQ5_TEST("S2P", "PUMP control is identical for silence, -60/-6 dBFS sine, noise and out-of-band material") {
    const double F = 48000; const long long n = 96000;
    TransportPlan tp;
    const auto ref = pumpTrace(F, gen(F, n, 0, 0), tp);
    double worst = 0;
    for (auto [kind, amp] : {std::pair{1, 0.001}, {1, 0.5}, {2, 0.5}, {3, 0.5}}) {
        const auto t = pumpTrace(F, gen(F, n, kind, amp), tp);
        for (size_t i = 0; i < ref.size(); ++i) worst = std::max(worst, std::fabs(t[i] - ref[i]));
    }
    mq5test::note("worst control difference vs silence: %.3g dB; trough on silence %.4f dB", worst, minOf(ref, 0, ref.size()));
    CHECK(worst == 0.0);
    CHECK_NEAR(minOf(ref, 0, ref.size()), -5.0, 0.01);
}

MQ5_TEST("S2P", "PUMP keeps running with a stopped host transport (frozen position) and with no transport at all") {
    const double F = 48000; const long long n = 4 * 24000;
    TransportPlan stop; stop.playing = false; stop.frozen = true; stop.startQuarters = 3.25;
    const auto ts = pumpTrace(F, gen(F, n, 1, 0.25), stop);
    TransportPlan none; none.playing = false; none.providePosition = false; none.provideTempo = false;
    const auto tn = pumpTrace(F, gen(F, n, 1, 0.25), none);
    // one trough per 0.5 s quarter at 120 BPM (fallback or last tempo), each reaching -5 dB
    int troughsS = 0, troughsN = 0;
    for (long long q = 0; q < 4; ++q) {
        const size_t a = size_t(q * 24000 / 64), b = size_t((q + 1) * 24000 / 64);
        troughsS += minOf(ts, a, b) < -4.9; troughsN += minOf(tn, a, b) < -4.9;
    }
    mq5test::note("quarters with a full -5 dB trough: stopped %.0f/4, no transport %.0f/4", troughsS, troughsN);
    CHECK(troughsS == 4);
    CHECK(troughsN == 4);
}

MQ5_TEST("S2P", "PUMP re-anchors smoothly when play starts after a stop; silence stays exactly silent") {
    const double F = 48000; const long long n = 96000;
    // stopped for 1 s at quarter 7.6 (free-running), then the host plays from quarter 0
    auto e = makeEngine(F);
    setPhys(*e, pid::band(2) + pid::Mode, 1); setPhys(*e, pid::band(2) + pid::PumpDepth, -5.0);
    e->reset();
    std::vector<double> tr; Buf sil = gen(F, n, 0, 0);
    double maxAbs = 0;
    for (long long s = 0; s < n; s += 1) {
        Transport t; t.tempoValid = true; t.bpm = 120;
        t.positionValid = true;
        t.playing = s >= 48000;
        t.quarters = t.playing ? double(s - 48000) * 120.0 / (60.0 * F) : 7.6;
        double x[2] = {0, 0}, y[2]; const double* ip[2] = {&x[0], &x[1]}; double* op[2] = {&y[0], &y[1]};
        e->process<double>(ip, op, 1, nullptr, 0, t);
        tr.push_back(e->meters().band[1].gainDb);
        maxAbs = std::max({maxAbs, std::fabs(y[0]), std::fabs(y[1])});
    }
    double maxStep = 0;
    for (size_t i = 1; i < tr.size(); ++i) maxStep = std::max(maxStep, std::fabs(tr[i] - tr[i - 1]));
    mq5test::note("largest per-sample control step across the stop->play re-anchor: %.4f dB; output on silence %.3g", maxStep, maxAbs);
    CHECK_LE(maxStep, 0.05);
    CHECK(maxAbs == 0.0);
}

namespace {
struct ClipRun { double rel, outOfBand; };
// Relative correction RMS of the CLIP band (B2 200 Hz Q .7, containment 0, softness .5), linear line.
double clipRelDb(double F, double amountPct, double levelDb, int rev, double f = 200.0, double containment = 0.0) {
    const long long n = static_cast<long long>(F * 1.5);
    const Buf in = sine(F, f, std::pow(10.0, levelDb / 20.0), n);
    auto mk = [&](double amt) {
        auto e = makeEngine(F); e->diag.linearizeLine = true; e->setSoundRevision(rev);
        setPhys(*e, pid::band(2) + pid::Mode, 3); setPhys(*e, pid::band(2) + pid::Freq, 200.0); setPhys(*e, pid::band(2) + pid::Q, 0.7);
        setPhys(*e, pid::band(2) + pid::Containment, containment); setPhys(*e, pid::band(2) + pid::ClipDeclip, amt);
        e->reset();
        return run(*e, in, {}, {512});
    };
    const auto y = mk(-amountPct), y0 = mk(0.0);
    double se = 0, sx = 0;
    for (long long i = n / 2; i < n; ++i) for (int c = 0; c < 2; ++c) {
        const double d = y[size_t(c)][size_t(i)] - y0[size_t(c)][size_t(i)]; se += d * d;
        sx += in[size_t(c)][size_t(i)] * in[size_t(c)][size_t(i)];
    }
    return 10.0 * std::log10(std::max(se, 1e-300) / sx);
}
} // namespace

MQ5_TEST("S2C", "CLIP (rev 1) is amount-driven: relative correction independent of level from -72 to -6 dBFS") {
    const double F = 48000;
    const double table[3] = {-21.90, -10.85, -4.28};   // S2.2 isolated scalar reference (25/50/80 %)
    int k = 0;
    for (double a : {25.0, 50.0, 80.0}) {
        double lo = 1e9, hi = -1e9;
        for (double lev : {-72.0, -60.0, -36.0, -18.0, -6.0}) { const double r = clipRelDb(F, a, lev, 1); lo = std::min(lo, r); hi = std::max(hi, r); }
        std::printf("      · amount %2.0f%%: relative correction %.2f .. %.2f dBr over -72..-6 dBFS (scalar reference %.2f)\n", a, lo, hi, table[k]);
        CHECK_LE(hi - lo, 0.25);
        CHECK_NEAR(0.5 * (lo + hi), table[k], 0.75);
        ++k;
    }
    // usable monotonic progression, no dead zone
    double prev = -1e9;
    for (double a : {5.0, 10.0, 25.0, 50.0, 80.0, 100.0}) {
        const double r = clipRelDb(F, a, -30.0, 1);
        std::printf("      · amount %3.0f%% -> %.2f dBr\n", a, r);
        CHECK(r > prev + 0.5);
        prev = r;
    }
}

MQ5_TEST("S2C", "CLIP rev 0 keeps the beta.2 absolute ceiling (quiet band untouched); rev 1 shapes it; exact zero at centre and on silence") {
    const double F = 48000;
    const double legacyQuiet = clipRelDb(F, 100.0, -60.0, 0), newQuiet = clipRelDb(F, 100.0, -60.0, 1);
    mq5test::note("100%% on a -60 dBFS 200 Hz band: rev0 %.1f dBr (untouched), rev1 %.2f dBr", legacyQuiet, newQuiet);
    CHECK_LE(legacyQuiet, -200.0);
    CHECK(newQuiet > -10.0);
    // exact centre and silence
    auto e = makeEngine(F); setPhys(*e, pid::band(2) + pid::Mode, 3); setPhys(*e, pid::band(2) + pid::ClipDeclip, -100.0); e->reset();
    const auto y = run(*e, gen(F, 48000, 0, 0), {}, {256});
    double m = 0; for (auto& ch : y) for (double v : ch) m = std::max(m, std::fabs(v));
    mq5test::note("silence through 100%% CLIP: max |out| %.3g", m);
    CHECK(m == 0.0);
}

MQ5_TEST("S2C", "CLIP rev 1 level steps (-6 -> -48 and -48 -> -6 dBFS): recovery time to the stationary residual is reported") {
    const double F = 48000; const long long n = 96000, step = 48000;
    for (int dir = 0; dir < 2; ++dir) {
        const double loud = 0.5, quiet = 0.5 * std::pow(10.0, -42.0 / 20.0);
        Buf in(2, std::vector<double>(size_t(n)));
        for (long long i = 0; i < n; ++i) for (int c = 0; c < 2; ++c)
            in[size_t(c)][size_t(i)] = ((i < step) == (dir == 0) ? loud : quiet) * std::sin(2 * M_PI * 200.0 * double(i) / F);
        long long D = 0;
        auto mk = [&](double amt) {
            auto e = makeEngine(F); e->diag.linearizeLine = true; D = e->latency();
            setPhys(*e, pid::band(2) + pid::Mode, 3); setPhys(*e, pid::band(2) + pid::Containment, 0.0); setPhys(*e, pid::band(2) + pid::ClipDeclip, amt);
            e->reset(); return run(*e, in, {}, {512});
        };
        const auto y = mk(-50.0), y0 = mk(0.0);
        auto relWin = [&](long long a, long long b) {   // output time windows
            double se = 0, sx = 0;
            for (long long i = a; i < b; ++i) { const double d = y[0][size_t(i)] - y0[0][size_t(i)]; se += d * d; sx += y0[0][size_t(i)] * y0[0][size_t(i)]; }
            return 10 * std::log10(std::max(se, 1e-300) / std::max(sx, 1e-300));
        };
        const double stat = relWin(n - 9600, n);
        long long settle = -1;   // first 5 ms window after which every later window stays within 1 dB
        for (long long a = n - 9600; a >= step + D; a -= 240) { if (std::fabs(relWin(a, a + 240) - stat) > 1.0) break; settle = a - step - D; }
        double extreme = stat;
        for (long long a = step + D; a < step + D + 4800; a += 240) extreme = dir == 0 ? std::min(extreme, relWin(a, a + 240)) : std::max(extreme, relWin(a, a + 240));
        std::printf("      · %s: stationary %.2f dBr, first 100 ms %s %.2f dBr, within 1 dB after %.1f ms (5 tau = 18.8 ms)\n",
                    dir == 0 ? "-6 -> -48 dBFS" : "-48 -> -6 dBFS", stat, dir == 0 ? "min" : "max", extreme, double(settle) / F * 1000.0);
        CHECK(settle >= 0);
        CHECK_LE(double(settle) / F, 0.080);   // recorded limit for this beta (see docs); S2.2 investigation threshold is 5 tau
    }
    const double oob = clipRelDb(F, 50.0, -6.0, 1, 5000.0, 50.0);
    mq5test::note("5 kHz sine through a 200 Hz CLIP band at 50%% (containment 50%%): correction %.1f dBr", oob);
}
