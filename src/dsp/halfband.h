#pragma once
// D08.3 linear-phase odd-length halfband doubling stages, polyphase streaming.
// Allocation happens only in design()/prepare(); tick functions are RT safe.
#include <vector>
#include "math/core.h"

namespace mq5::dsp {
inline double besselI0(double x) noexcept {
    double sum = 1.0, term = 1.0;
    const double q = 0.25 * x * x;
    for (int k = 1; k < 200; ++k) {
        term *= q / (double(k) * double(k));
        sum += term;
        if (term < 1e-18 * sum) break;
    }
    return sum;
}
/// h[n]=.5 sinc(.5(n-m)) Kaiser(n,10.5), DC normalized by sum. Mathematical zeros are exact.
inline std::vector<double> designHalfband(int L, double beta = 10.5) {
    std::vector<double> h(L);
    const int m = (L - 1) / 2;
    const double i0b = besselI0(beta);
    double sum = 0.0;
    for (int n = 0; n < L; ++n) {
        const int k = n - m;
        double s;
        if (k == 0) s = 0.5;
        else if (k % 2 == 0) s = 0.0;
        else s = std::sin(kPi * 0.5 * k) / (kPi * k);       // .5 sinc(.5k)
        const double r = 2.0 * n / (L - 1) - 1.0;
        h[n] = s * besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0b;
        sum += h[n];
    }
    for (auto& v : h) v /= sum;
    return h;
}

/// Interpolator: one input at f -> two outputs at 2f. Delay (L-1)/2 samples at 2f.
struct Upsampler2 {
    std::vector<double> even, odd;  // polyphase coefficient sets (scaled by 2)
    std::vector<double> buf;        // doubled ring of past inputs
    int n{}, pos{};
    void prepare(const std::vector<double>& h) {
        const int L = int(h.size());
        even.clear(); odd.clear();
        for (int k = 0; k < L; k += 2) even.push_back(2.0 * h[k]);
        for (int k = 1; k < L; k += 2) odd.push_back(2.0 * h[k]);
        n = int(even.size());
        buf.assign(2 * n, 0.0);
        pos = 0;
    }
    void reset() noexcept { std::fill(buf.begin(), buf.end(), 0.0); pos = 0; }
    /// y0 = output at time 2t, y1 = output at time 2t+1.
    void tick(double x, double& y0, double& y1) noexcept {
        pos = pos == 0 ? n - 1 : pos - 1;
        buf[pos] = x; buf[pos + n] = x;
        const double* p = &buf[pos]; // p[i] = x[t-i]
        double a = 0.0, b = 0.0;
        for (int i = 0; i < n; ++i) a += even[i] * p[i];
        const int no = int(odd.size());
        for (int i = 0; i < no; ++i) b += odd[i] * p[i];
        y0 = a; y1 = b;
    }
};

/// Decimator: two inputs at 2f -> one output at f, keeps even time indices.
/// Delay (L-1)/2 samples at 2f.
struct Downsampler2 {
    std::vector<double> h;
    std::vector<double> buf;
    int L{}, pos{};
    void prepare(const std::vector<double>& coeffs) {
        h = coeffs; L = int(h.size());
        buf.assign(2 * L, 0.0);
        pos = 0;
    }
    void reset() noexcept { std::fill(buf.begin(), buf.end(), 0.0); pos = 0; }
    void push(double x) noexcept {
        pos = pos == 0 ? L - 1 : pos - 1;
        buf[pos] = x; buf[pos + L] = x;
    }
    /// Push the sample at time 2t-1 then 2t; returns output for time 2t.
    double tick(double xOdd, double xEven) noexcept {
        push(xOdd); push(xEven);
        const double* p = &buf[pos];
        const int m = (L - 1) / 2;
        double acc = h[m] * p[m];
        for (int i = 1; i <= m; i += 2) acc += h[m - i] * (p[m - i] + p[m + i]); // symmetric odd offsets
        // even offsets other than center are exact zeros by design.
        return acc;
    }
};
} // namespace mq5::dsp
