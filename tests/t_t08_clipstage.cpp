#include "mq5_test.h"
#include "dsp/clip_stage.h"
#include "oracle/fft.h"
#include <vector>

using namespace mq5;

MQ5_TEST("T08", "nested CLIP stage linearized diagnostic: impulse delay exactly 30 R samples") {
    dsp::ClipStage cs; cs.prepare(); cs.linearDiagnostic = true;
    std::vector<double> y;
    for (int n = 0; n < 200; ++n) y.push_back(cs.tick(n == 0 ? 1.0 : 0.0, 1.0, dsp::Knee{}));
    int peak = 0;
    for (int i = 0; i < int(y.size()); ++i) if (std::fabs(y[i]) > std::fabs(y[peak])) peak = i;
    // symmetry about the peak demonstrates linear phase alignment
    double asym = 0;
    for (int i = 1; i < 30; ++i) asym = std::max(asym, std::fabs(y[peak - i] - y[peak + i]));
    mq5test::note("peak at %.0f R samples, value %.6f, asymmetry %.2e", peak, y[peak], asym);
    CHECK(peak == dsp::ClipStage::kLatencyR);
    CHECK_LE(asym, 1e-12);
    // DC gain through the linear chain
    dsp::ClipStage d2; d2.prepare(); d2.linearDiagnostic = true;
    double v = 0; for (int n = 0; n < 400; ++n) v = d2.tick(1.0, 1.0, dsp::Knee{});
    CHECK_NEAR(v, 1.0, 1e-3);
}

MQ5_TEST("T08", "D17 hard case 9973 Hz x2.3 hard clip at 48k: production tap alias <= -85 dBc, fundamental vs 64x oracle") {
    const double F = 48000, R = 96000;
    const int Nrec = 48000, warm = 4096;
    const auto hMain = dsp::designHalfband(97);
    dsp::Upsampler2 up; dsp::Downsampler2 dn; up.prepare(hMain); dn.prepare(hMain);
    dsp::ClipStage cs; cs.prepare();
    std::vector<double> dry(dsp::ClipStage::kLatencyR + 1, 0.0); int dp = 0;
    std::vector<double> out;
    double prevOdd = 0;
    const auto knee = dsp::Knee::fromSoftness(0.0);
    for (int n = 0; n < Nrec + warm; ++n) {
        const double x = 2.3 * std::sin(2 * kPi * 9973.0 * n / F);
        double a, b; up.tick(x, a, b);
        double yy[2];
        const double in[2] = {a, b};
        for (int k = 0; k < 2; ++k) {
            const double r = cs.tick(in[k], 1.0, knee);
            dry[dp] = in[k]; dp = (dp + 1) % int(dry.size());
            yy[k] = dry[dp] + r; // dry delayed by 30 R samples
        }
        const double o = dn.tick(prevOdd, yy[0]);
        prevOdd = yy[1];
        if (n >= warm) out.push_back(o);
    }
    const auto X = mq5lab::fft(out);
    const double fund = std::abs(X[9973]) * 2.0 / Nrec;
    double e = 0;
    for (int k = 1; k <= 20000; ++k) if (k != 9973) e += std::norm(X[k]) * 4.0 / (double(Nrec) * Nrec);
    const double alias = 10 * std::log10(e) - mq5lab::db(fund);
    // 64x oracle fundamental of the ideal hard-clipped sine
    const int m = 64; std::vector<double> o64(size_t(48000) * m);
    for (size_t i = 0; i < o64.size(); ++i) o64[i] = std::clamp(2.3 * std::sin(2 * kPi * 9973.0 * double(i) / double(o64.size())), -1.0, 1.0);
    const double f64 = std::abs(mq5lab::dftAt(o64, 9973.0, double(o64.size()))) * 2.0 / double(o64.size());
    mq5test::note("in-band nonfundamental %.2f dBc; fundamental %.5f (64x oracle %.5f)", alias, fund, f64);
    mq5test::note("fundamental bias %.4f dB", mq5lab::db(fund / f64));
    CHECK_LE(alias, -85.0);
    (void)R;
}
