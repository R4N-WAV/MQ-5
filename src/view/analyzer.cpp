#include "view/analyzer.h"

#include <algorithm>
#include <cmath>

namespace mq5::view {
namespace { constexpr double kPi = 3.14159265358979323846; }

void Fft::configure(int n) {
    n_ = n; tw_.resize(size_t(n / 2)); rev_.resize(size_t(n));
    for (int k = 0; k < n / 2; ++k) tw_[size_t(k)] = std::polar(1.0, -2.0 * kPi * k / n);
    int bits = 0; while ((1 << bits) < n) ++bits;
    for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev_[size_t(i)] = r; }
}
void Fft::forward(std::complex<double>* x) const noexcept {
    for (int i = 0; i < n_; ++i) if (i < rev_[size_t(i)]) std::swap(x[i], x[rev_[size_t(i)]]);
    for (int len = 2; len <= n_; len <<= 1) {
        const int step = n_ / len;
        for (int i = 0; i < n_; i += len)
            for (int j = 0; j < len / 2; ++j) {
                const auto u = x[i + j], v = x[i + j + len / 2] * tw_[size_t(j * step)];
                x[i + j] = u + v; x[i + j + len / 2] = u - v;
            }
    }
}
std::vector<double> hann(int n) {
    std::vector<double> w(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) w[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / n);
    return w;
}
double eqX(double f, double fmax) noexcept { return std::log(f / 10.0) / std::log(fmax / 10.0); }

void SpectrumAnalyzer::configure(double rate, int pixelWidth) {
    F_ = rate; W_ = pixelWidth; fmax_ = std::min(24000.0, 0.475 * rate);
    const int base[3] = {8192, 2048, 1024};
    const double hop[3] = {32, 16, 8};
    for (int k = 0; k < 3; ++k) {
        int n = 1; const double want = base[k] * rate / 48000.0;
        while (n * 2 <= std::min(32768.0, want * 1.4142)) n *= 2;   // nearest power of two
        auto& b = bands_[k];
        b.N = n; b.hopMs = hop[k]; b.fft.configure(n); b.win = hann(n);
        b.sumW = 0; b.sumW2 = 0; for (double v : b.win) { b.sumW += v; b.sumW2 += v * v; }
        b.bufL.assign(size_t(n), {}); b.bufR.assign(size_t(n), {}); b.pk.assign(size_t(n / 2 + 1), 0.0);
    }
    histLen_ = bands_[0].N; histL_.assign(size_t(histLen_), 0.f); histR_.assign(size_t(histLen_), 0.f); histPos_ = 0;
    disp_.assign(size_t(W_), -120.0); target_.assign(size_t(W_), -120.0);
}
void SpectrumAnalyzer::push(const float* lr, int frames) {
    for (int i = 0; i < frames; ++i) {
        histL_[size_t(histPos_)] = lr[2 * i]; histR_[size_t(histPos_)] = lr[2 * i + 1];
        histPos_ = (histPos_ + 1) % histLen_;
    }
}
double SpectrumAnalyzer::freqAt(int x) const noexcept { return 10.0 * std::pow(fmax_ / 10.0, double(x) / std::max(1, W_ - 1)); }
double SpectrumAnalyzer::binAmplitude(int band, int k) const noexcept { return std::sqrt(bands_[band].pk[size_t(k)]); }

void SpectrumAnalyzer::analyze(double elapsed) {
    for (auto& b : bands_) {
        // newest N samples from the history ring, time-aligned at the newest sample
        for (int i = 0; i < b.N; ++i) {
            const int idx = (histPos_ - b.N + i + histLen_ * 4) % histLen_;
            b.bufL[size_t(i)] = {histL_[size_t(idx)] * b.win[size_t(i)], 0.0};
            b.bufR[size_t(i)] = {histR_[size_t(idx)] * b.win[size_t(i)], 0.0};
        }
        b.fft.forward(b.bufL.data()); b.fft.forward(b.bufR.data());
        for (int k = 0; k <= b.N / 2; ++k) {
            const double s = (k == 0 || k == b.N / 2) ? 1.0 : 2.0;   // single weight at DC/Nyquist
            const double aL = s * std::abs(b.bufL[size_t(k)]) / b.sumW, aR = s * std::abs(b.bufR[size_t(k)]) / b.sumW;
            b.pk[size_t(k)] = 0.5 * (aL * aL + aR * aR);               // average powers, not complex channels
        }
    }
    // peak-preserving pixel bins on the log grid; crossfade windows around 180-360 Hz and 2-4 kHz
    for (int x = 0; x < W_; ++x) {
        const double f0 = freqAt(x) / std::pow(fmax_ / 10.0, 0.5 / W_), f1 = freqAt(x) * std::pow(fmax_ / 10.0, 0.5 / W_);
        auto peakIn = [&](const Band& b) {
            const int k0 = std::max(1, int(std::floor(f0 * b.N / F_))), k1 = std::min(b.N / 2, std::max(k0, int(std::ceil(f1 * b.N / F_))));
            double m = 0; for (int k = k0; k <= k1; ++k) m = std::max(m, b.pk[size_t(k)]);
            return m;
        };
        const double fc = freqAt(x);
        const double wLowMid = std::clamp(std::log(fc / 180.0) / std::log(2.0), 0.0, 1.0);    // 180..360 Hz
        const double wMidHigh = std::clamp(std::log(fc / 2000.0) / std::log(2.0), 0.0, 1.0);  // 2..4 kHz
        const double p = (1 - wLowMid) * peakIn(bands_[0]) + wLowMid * ((1 - wMidHigh) * peakIn(bands_[1]) + wMidHigh * peakIn(bands_[2]));
        target_[size_t(x)] = 10.0 * std::log10(std::max(p, 1e-14));
    }
    // display smoothing by elapsed real time: 18 ms rise, 220 ms decay
    const double aUp = 1.0 - std::exp(-elapsed / 0.018), aDn = 1.0 - std::exp(-elapsed / 0.220);
    for (int x = 0; x < W_; ++x) {
        const double t = target_[size_t(x)];
        disp_[size_t(x)] += (t > disp_[size_t(x)] ? aUp : aDn) * (t - disp_[size_t(x)]);
    }
}
} // namespace mq5::view
