#pragma once
// Reference (unoptimized, direct-form polyphase) halfband streamers. Oracle for the
// production folded implementation in src/dsp/halfband.h (Phase 4).
#include <vector>
#include "dsp/halfband.h"

namespace mq5lab {
using mq5::dsp::designHalfband;
/// Interpolator: one input at f -> two outputs at 2f. Delay (L-1)/2 samples at 2f.
struct Upsampler2Ref {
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
struct Downsampler2Ref {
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
} // namespace mq5lab
