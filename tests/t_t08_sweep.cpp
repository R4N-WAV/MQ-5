#include "mq5_test.h"
#include "dsp/clip_stage.h"
#include "oracle/fft.h"
#include <vector>

using namespace mq5;

namespace {
// Production isolated tap at 48 kHz: main 97-tap 2x, nested 16F stage, dry aligned, decimate.
std::vector<double> production(double f, double amp, int N, int warm) {
    const auto hMain = dsp::designHalfband(97);
    dsp::Upsampler2 up; dsp::Downsampler2 dn; up.prepare(hMain); dn.prepare(hMain);
    dsp::ClipStage cs; cs.prepare();
    std::vector<double> dry(dsp::ClipStage::kLatencyR + 1, 0.0); int dp = 0;
    std::vector<double> out; double prevOdd = 0;
    const auto knee = dsp::Knee::fromSoftness(0.0);
    for (int n = 0; n < N + warm; ++n) {
        double a, b; up.tick(amp * std::sin(2 * kPi * f * n / 48000.0), a, b);
        const double in[2] = {a, b}; double yy[2];
        for (int k = 0; k < 2; ++k) {
            const double r = cs.tick(in[k], 1.0, knee);
            dry[size_t(dp)] = in[k]; dp = (dp + 1) % int(dry.size());
            yy[k] = dry[size_t(dp)] + r;
        }
        const double o = dn.tick(prevOdd, yy[0]); prevOdd = yy[1];
        if (n >= warm) out.push_back(o);
    }
    return out;
}
std::vector<double> idealSpectrumMag(double f, double amp, int m) {
    std::vector<double> x(size_t(48000) * m);
    for (size_t i = 0; i < x.size(); ++i) x[i] = std::clamp(amp * std::sin(2 * kPi * f * double(i) / double(x.size())), -1.0, 1.0);
    // only bins <= 20 kHz are needed: direct DFT on harmonics of f (others are zero for the ideal)
    std::vector<double> mag(20001, 0.0);
    for (int k = int(f); k <= 20000; k += int(f)) mag[size_t(k)] = std::abs(mq5lab::dftAt(x, k, double(x.size()))) * 2.0 / double(x.size());
    return mag;
}
}

MQ5_TEST("T08", "hard-clip sweep at 48 kHz: production vs 64x/128x ideal (harmonic error, alias energy, fundamental bias)") {
    double worstAlias = -400, worstHarm = 0, worstConv = 0;
    for (double f : {997.0, 3001.0, 5003.0, 9973.0, 15013.0}) {
        for (double amp : {1.2, 2.3, 4.0}) {
            const auto y = production(f, amp, 48000, 4096);
            const auto X = mq5lab::fft(y);
            const auto I64 = idealSpectrumMag(f, amp, 64), I128 = idealSpectrumMag(f, amp, 128);
            const double fund = std::abs(X[size_t(f)]) * 2.0 / 48000.0;
            double alias = 0, harmErr = 0;
            for (int k = 1; k <= 20000; ++k) {
                const double mk = std::abs(X[size_t(k)]) * 2.0 / 48000.0;
                if (k % int(f) == 0) {
                    if (I128[size_t(k)] > 1e-6 * fund) harmErr = std::max(harmErr, std::fabs(mq5lab::db(mk / I128[size_t(k)])));
                    worstConv = std::max(worstConv, std::fabs(I64[size_t(k)] - I128[size_t(k)]) / fund);
                } else alias += mk * mk;
            }
            const double aliasDbc = 10 * std::log10(alias + 1e-300) - mq5lab::db(fund);
            mq5test::note("f=%.0f amp=%.1f: alias %.1f dBc", f, amp, aliasDbc);
            mq5test::note("    harmonic |err| max %.4f dB (vs 128x), fundamental bias %.4f dB", harmErr, mq5lab::db(fund / I128[size_t(f)]));
            worstAlias = std::max(worstAlias, aliasDbc);
            worstHarm = std::max(worstHarm, harmErr);
        }
    }
    mq5test::note("worst alias %.1f dBc; worst in-band harmonic error %.4f dB; 64x vs 128x oracle %.2e (relative)", worstAlias, worstHarm, worstConv);
    CHECK_LE(worstConv, 1e-3);   // oracle convergence
}
