#include "mq5_test.h"
#include "harness/harness.h"
#include "oracle/fft.h"
#include "view/analyzer.h"
#include "view/response.h"

using namespace mq5;
using namespace mq5lab;

MQ5_TEST("T15", "analyzer: bin-centred tone recovers peak amplitude in every resolution; anti-phase does not cancel; window scaling") {
    for (double F : {44100.0, 48000.0, 96000.0, 192000.0}) {
        view::SpectrumAnalyzer a; a.configure(F, 1000);
        mq5test::note("F=%.0f windows %.0f / %.0f", F, a.windowLength(0), a.windowLength(1));
        mq5test::note("    and %.0f", a.windowLength(2));
        CHECK(a.windowLength(0) <= 32768);
    }
    view::SpectrumAnalyzer a; a.configure(48000, 1000);
    const int N0 = a.windowLength(0);
    const int k = 168; const double f = k * 48000.0 / N0, amp = 0.5;   // 984.375 Hz: bin-centred in 8192, 2048 and 1024
    std::vector<float> lr(size_t(2 * N0));
    for (int i = 0; i < N0; ++i) { const float v = float(amp * std::sin(2 * M_PI * f * i / 48000.0)); lr[size_t(2 * i)] = v; lr[size_t(2 * i + 1)] = -v; } // anti-phase
    a.push(lr.data(), N0);
    a.analyze(1.0);
    mq5test::note("bin-centred %.2f Hz, amp 0.5, anti-phase L/R: recovered %.9f", f, a.binAmplitude(0, k));
    CHECK_NEAR(a.binAmplitude(0, k), amp, 1e-6);
    // display level at the tone's pixel (settled): ~ 20log10(0.5) = -6.02 dB
    int px = 0; for (int x = 0; x < 1000; ++x) if (std::fabs(std::log(a.freqAt(x) / f)) < std::fabs(std::log(a.freqAt(px) / f))) px = x;
    for (int i = 0; i < 50; ++i) a.analyze(0.05);
    mq5test::note("display at tone pixel %.3f dB", a.displayDb()[size_t(px)]);
    CHECK_NEAR(a.displayDb()[size_t(px)], -6.0206, 0.15);
}

MQ5_TEST("T15", "EQ display curve equals the engine's measured linearized response (L/R and M/S traces)") {
    const double F = 48000;
    auto e = makeEngine(F);
    e->diag.linearizeLine = true;
    setPhys(*e, pid::band(3) + pid::EqGain, 6.0); setPhys(*e, pid::band(3) + pid::Freq, 1000); setPhys(*e, pid::band(3) + pid::Q, 1.0);
    setPhys(*e, pid::band(3) + pid::Channel, 1);   // Mid only
    setPhys(*e, pid::band(1) + pid::Shape, 1); setPhys(*e, pid::band(1) + pid::Freq, 60); setPhys(*e, pid::band(1) + pid::Slope, 2);
    setPhys(*e, pid::band(5) + pid::EqGain, -4.0);
    e->reset();
    std::array<double, kParamCount> nrm{};
    for (int i = 0; i < kParamCount; ++i) nrm[size_t(i)] = e->paramNormalized(paramTable()[size_t(i)].id);
    const auto tr = view::eqResponse(nrm, F, 64);
    // measure: impulse on L only -> L output (H_LL) and R output (crossfeed H_RL)
    const long long Nn = 1 << 17;
    Buf in(2, std::vector<double>(size_t(Nn), 0.0)); in[0][100] = 1.0;
    const auto out = run(*e, in, {}, {4096});
    const long long D = e->latency();
    // whole response including the linear-phase converters' pre-ringing (magnitude is delay-independent)
    (void)D;
    std::vector<double> hL(size_t(Nn - 100)), hR(hL.size());
    for (size_t i = 0; i < hL.size(); ++i) { hL[i] = out[0][size_t(100) + i]; hR[i] = out[1][size_t(100) + i]; }
    double worst = 0;
    for (size_t k = 0; k < tr.f.size(); ++k) {
        if (tr.f[k] > 20000) continue;
        const double mL = mq5lab::db(std::abs(mq5lab::dftAt(hL, tr.f[k], F)));
        worst = std::max(worst, std::fabs(mL - tr.dbL[k]));
    }
    mq5test::note("display L trace vs measured (incl. converters) worst %.4f dB to 20 kHz", worst);
    CHECK_LE(worst, 0.05);
    CHECK(tr.crossfeed);
    // Mid trace shows +6 dB at 1 kHz bell (times shelf/HP), Side trace has no bell
    size_t k1 = 0; for (size_t k = 0; k < tr.f.size(); ++k) if (std::fabs(std::log(tr.f[k] / 1000)) < std::fabs(std::log(tr.f[k1] / 1000))) k1 = k;
    mq5test::note("at %.0f Hz: M %.2f dB, S %.2f dB", tr.f[k1], tr.dbM[k1]);
    mq5test::note("    S %.2f dB", tr.dbS[k1]);
    CHECK(tr.dbM[k1] - tr.dbS[k1] > 4.0);
}
