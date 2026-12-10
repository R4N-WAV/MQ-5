#pragma once
// Lab-only mixed radix FFT (allocates; never used in real time). Any N.
#include <complex>
#include <vector>
#include <cmath>

namespace mq5lab {
using cd = std::complex<double>;
inline void fftRec(const cd* in, cd* out, size_t n, size_t stride, std::vector<cd>& tw, size_t N) {
    if (n == 1) { out[0] = in[0]; return; }
    size_t r = 2;
    while (r * r <= n && n % r) ++r;
    if (n % r) r = n; // prime: direct DFT
    const size_t m = n / r;
    for (size_t q = 0; q < r; ++q) fftRec(in + q * stride, out + q * m, m, stride * r, tw, N);
    std::vector<cd> tmp(r);
    for (size_t k = 0; k < m; ++k) {
        for (size_t q = 0; q < r; ++q) tmp[q] = out[q * m + k] * tw[(q * k * (N / n)) % N];
        for (size_t s = 0; s < r; ++s) {
            cd acc = 0;
            for (size_t q = 0; q < r; ++q) acc += tmp[q] * tw[(q * s * m * (N / n)) % N];
            out[s * m + k] = acc;
        }
    }
}
inline std::vector<cd> fft(const std::vector<double>& x) {
    const size_t N = x.size();
    std::vector<cd> in(x.begin(), x.end()), out(N), tw(N);
    for (size_t k = 0; k < N; ++k) tw[k] = std::polar(1.0, -2.0 * M_PI * double(k) / double(N));
    fftRec(in.data(), out.data(), N, 1, tw, N);
    return out;
}
/// Single-frequency correlation (Goertzel-equivalent, exact for arbitrary f).
inline cd dftAt(const std::vector<double>& x, double f, double rate, size_t start = 0) {
    cd acc = 0;
    const double w = -2.0 * M_PI * f / rate;
    const cd step = std::polar(1.0, w);
    cd ph = 1.0;
    for (size_t n = start; n < x.size(); ++n) {
        if (((n - start) & 1023) == 0) ph = std::polar(1.0, w * double(n - start)); // re-anchor
        acc += x[n] * ph;
        ph *= step;
    }
    return acc;
}
inline double db(double v) { return 20.0 * std::log10(std::max(std::fabs(v), 1e-300)); }
} // namespace mq5lab
