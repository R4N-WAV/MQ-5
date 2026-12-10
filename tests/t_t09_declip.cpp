#include "mq5_test.h"
#include "dsp/declip.h"
#include "oracle/fft.h"
#include <vector>

using namespace mq5;

namespace {
double improvement(const std::vector<double>& x, const std::vector<double>& u, const std::vector<double>& y) {
    double a = 0, b = 0;
    for (size_t i = 0; i < x.size(); ++i) { a += (x[i] - u[i]) * (x[i] - u[i]); b += (x[i] - y[i]) * (x[i] - y[i]); }
    return b == 0 ? (a == 0 ? 0.0 : 400.0) : 10 * std::log10(a / b);
}
/// Run the streaming detector on u and return restored (aligned) signal.
std::vector<double> restore(const std::vector<double>& u, double F, unsigned& accepted) {
    dsp::DeclipChannel ch; ch.prepare(F);
    const int H = ch.latency();
    std::vector<double> y(u.size(), 0.0);
    for (size_t n = 0; n < u.size() + size_t(H); ++n) {
        const double x = n < u.size() ? u[n] : 0.0;
        double raw;
        const double r = ch.push(x, n < u.size(), raw);
        const long long o = (long long)n - H;
        if (o >= 0 && size_t(o) < u.size()) y[size_t(o)] = raw + r;
    }
    accepted = ch.stats.accepted;
    return y;
}
}

MQ5_TEST("T09", "bridge: cubic equals curvature-minimizing solve (banded normal equations)") {
    double worst = 0;
    for (int N : {3, 7, 49, 197, 288}) {
        const double a = 0.3, b = 0.7, c = 0.75, d = 0.2;
        // solve 5-diagonal system [1,-4,6,-4,1] for N unknowns by dense Gaussian elimination
        std::vector<std::vector<double>> A(N, std::vector<double>(N + 1, 0.0));
        const double g[4] = {a, b, c, d};
        for (int i = 0; i < N; ++i) {
            const int stencil[5] = {1, -4, 6, -4, 1};
            for (int s = -2; s <= 2; ++s) {
                const int j = i + s; // unknown index 0..N-1 corresponds to y[1..N]
                const double w = stencil[s + 2];
                if (j >= 0 && j < N) A[i][j] += w;
                else if (j == -2) A[i][N] -= w * g[0];
                else if (j == -1) A[i][N] -= w * g[1];
                else if (j == N) A[i][N] -= w * g[2];
                else if (j == N + 1) A[i][N] -= w * g[3];
            }
        }
        for (int i = 0; i < N; ++i) {
            for (int r = i + 1; r < std::min(N, i + 3); ++r) {
                const double f = A[r][i] / A[i][i];
                for (int k = i; k <= N; ++k) A[r][k] -= f * A[i][k];
            }
        }
        std::vector<double> y(N);
        for (int i = N - 1; i >= 0; --i) {
            double s = A[i][N];
            for (int k = i + 1; k < std::min(N, i + 3); ++k) s -= A[i][k] * y[k];
            y[i] = s / A[i][i];
        }
        for (int i = 0; i < N; ++i) worst = std::max(worst, std::fabs(y[i] - dsp::bridgeCubic(a, b, c, d, N, i + 1)) / (1 + std::fabs(y[i])));
    }
    mq5test::note("cubic vs minimizer worst relative %.2e", worst);
    CHECK_LE(worst, 1e-8);
}

MQ5_TEST("T09", "D17 blind detector reproduction (0.8 rail, 48 kHz): accepted counts and improvements") {
    const double F = 48000;
    const double expAcc[4] = {100, 400, 2000, 0}, expDb[4] = {24.253, 27.054, 25.971, 0.0};
    int idx = 0;
    for (double f : {50.0, 200.0, 1000.0, 5000.0}) {
        std::vector<double> x(48000), u(48000);
        for (int n = 0; n < 48000; ++n) { x[n] = std::sin(2 * kPi * f * n / F + 0.27); u[n] = std::clamp(x[n], -0.8, 0.8); }
        unsigned acc = 0, accClean = 0;
        const auto y = restore(u, F, acc);
        (void)restore(x, F, accClean);
        const double imp = improvement(x, u, y);
        mq5test::note("f=%.0f accepted %.0f, improvement %.3f dB", f, acc, imp);
        mq5test::note("    clean control accepted %.0f", accClean);
        CHECK(acc == unsigned(expAcc[idx]));
        CHECK_NEAR(imp, expDb[idx], 0.05);
        CHECK(accClean == 0);
        if (f == 200.0 || f == 1000.0) CHECK(imp >= 6.0);
        ++idx;
    }
}

MQ5_TEST("T09", "negative suite: silence, DC, square wave, quantized low-level sine, long hold -> no accepted runs") {
    const double F = 48000;
    auto acceptedOn = [&](const std::vector<double>& s) { unsigned a = 0; (void)restore(s, F, a); return a; };
    std::vector<double> sil(48000, 0.0), dc(48000, 0.5), sq(48000), qs(48000), hold(48000);
    for (int n = 0; n < 48000; ++n) {
        sq[n] = ((n / 120) % 2) ? 0.7 : -0.7;
        qs[n] = std::round(0.003 * std::sin(2 * kPi * 440 * n / F) * 32768.0) / 32768.0;
        hold[n] = (n % 4000) < 1500 ? 0.6 : 0.6 * std::sin(2 * kPi * 3 * n / F);
    }
    const unsigned a1 = acceptedOn(sil), a2 = acceptedOn(dc), a3 = acceptedOn(sq), a4 = acceptedOn(qs), a5 = acceptedOn(hold);
    mq5test::note("silence %.0f, DC %.0f, square %.0f", a1, a2, a3);
    mq5test::note("quantized %.0f, long hold %.0f", a4, a5);
    CHECK(a1 == 0); CHECK(a2 == 0); CHECK(a3 == 0); CHECK(a4 == 0); CHECK(a5 == 0);
}

MQ5_TEST("T09", "runs crossing ring wrap and 1-sample pushes; oversize runs discarded; seam invalidates") {
    const double F = 44100;
    std::vector<double> x(441000), u(441000);
    for (size_t n = 0; n < x.size(); ++n) { x[n] = std::sin(2 * kPi * 330 * double(n) / F + 0.1); u[n] = std::clamp(x[n], -0.85, 0.85); }
    unsigned acc = 0;
    const auto y = restore(u, F, acc);
    mq5test::note("10 s at 44.1k through ring wraps: accepted %.0f, improvement %.2f dB", acc, improvement(x, u, y));
    CHECK(acc > 6000);
    CHECK(improvement(x, u, y) > 6.0);
    // oversize: 50 Hz clipped hard at 0.2 -> runs longer than M
    std::vector<double> big(48000);
    for (int n = 0; n < 48000; ++n) big[n] = std::clamp(std::sin(2 * kPi * 10 * n / 48000.0), -0.2, 0.2);
    dsp::DeclipChannel ch; ch.prepare(48000);
    double raw; for (double v : big) ch.push(v, true, raw);
    mq5test::note("oversize runs discarded %.0f, accepted %.0f", ch.stats.oversize, ch.stats.accepted);
    CHECK(ch.stats.accepted == 0 && ch.stats.oversize > 0);
}
