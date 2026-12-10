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
/// Folded halfband form (m=(L-1)/2 even): even phase = 2h[m] x[t-m/2] (all other even taps are
/// exact zeros); odd phase = sum_{j<m/2} 2h[2j+1] (x[t-j] + x[t-(m-1-j)]).
/// Mathematically identical to the direct form (oracle: lab/oracle/halfband_ref.h).
struct Upsampler2 {
    std::vector<double> c;      // c[j] = 2h[2j+1], j < m/2
    std::vector<double> buf;    // doubled ring of the last m inputs
    double center{};            // 2h[m]
    int m{}, half{}, pos{};
    void prepare(const std::vector<double>& h) {
        const int L = int(h.size());
        m = (L - 1) / 2; half = m / 2;
        c.assign(size_t(half), 0.0);
        for (int j = 0; j < half; ++j) c[size_t(j)] = 2.0 * h[size_t(2 * j + 1)];
        center = 2.0 * h[size_t(m)];
        buf.assign(size_t(2 * m), 0.0);
        pos = 0;
    }
    void reset() noexcept { std::fill(buf.begin(), buf.end(), 0.0); pos = 0; }
    void tick(double x, double& y0, double& y1) noexcept {
        pos = pos == 0 ? m - 1 : pos - 1;
        buf[size_t(pos)] = x; buf[size_t(pos + m)] = x;
        const double* p = &buf[size_t(pos)];  // p[i] = x[t-i], i < m
        double b = 0.0;
        for (int j = 0; j < half; ++j) b += c[size_t(j)] * (p[j] + p[m - 1 - j]);
        y0 = center * p[half];
        y1 = b;
    }
};

/// Decimator: two inputs at 2f -> one output at f, keeps even time indices. Delay (L-1)/2 at 2f.
/// Folded form: d[n] = h[m] e[n-m/2] + sum_{j<m/2} h[2j+1] (o[n-j] + o[n-(m-1-j)]),
/// where e[k]=y[2k] and o[k]=y[2k-1].
struct Downsampler2 {
    std::vector<double> c;          // h[2j+1]
    std::vector<double> odd;        // doubled ring of the last m odd samples
    std::vector<double> even;       // ring of the last m/2+1 even samples
    double center{};
    int m{}, half{}, po{}, pe{};
    void prepare(const std::vector<double>& h) {
        const int L = int(h.size());
        m = (L - 1) / 2; half = m / 2;
        c.assign(size_t(half), 0.0);
        for (int j = 0; j < half; ++j) c[size_t(j)] = h[size_t(2 * j + 1)];
        center = h[size_t(m)];
        odd.assign(size_t(2 * m), 0.0);
        even.assign(size_t(half + 1), 0.0);
        po = pe = 0;
    }
    void reset() noexcept { std::fill(odd.begin(), odd.end(), 0.0); std::fill(even.begin(), even.end(), 0.0); po = pe = 0; }
    /// Push the sample at time 2t-1 then 2t; returns output for time 2t.
    double tick(double xOdd, double xEven) noexcept {
        po = po == 0 ? m - 1 : po - 1;
        odd[size_t(po)] = xOdd; odd[size_t(po + m)] = xOdd;
        even[size_t(pe)] = xEven;
        pe = pe == half ? 0 : pe + 1;            // now even[pe] is e[n-m/2]
        const double* r = &odd[size_t(po)];       // r[j] = o[n-j]
        double acc = 0.0;
        for (int j = 0; j < half; ++j) acc += c[size_t(j)] * (r[j] + r[m - 1 - j]);
        return center * even[size_t(pe)] + acc;
    }
};
} // namespace mq5::dsp

namespace mq5::dsp {
/// N-lane folded interpolator (independent lanes, identical coefficients). Each lane performs
/// exactly the scalar Upsampler2 arithmetic in the same order, so results are bit-identical;
/// the lane loop is the innermost loop so it vectorizes without reassociation.
template <int N, int MFix = 0>
struct UpsamplerN {
    std::vector<double> c, buf;
    double center{};
    int m{}, half{}, pos{};
    void prepare(const std::vector<double>& h) {
        const int L = int(h.size());
        m = (L - 1) / 2; half = m / 2;
        c.assign(size_t(half), 0.0);
        for (int j = 0; j < half; ++j) c[size_t(j)] = 2.0 * h[size_t(2 * j + 1)];
        center = 2.0 * h[size_t(m)];
        buf.assign(size_t(2 * m * N), 0.0);
        pos = 0;
    }
    void reset() noexcept { std::fill(buf.begin(), buf.end(), 0.0); pos = 0; }
    void tick(const double* x, double* y0, double* y1) noexcept {
        const int mm = MFix > 0 ? MFix : m, hh = MFix > 0 ? MFix / 2 : half;
        pos = pos == 0 ? mm - 1 : pos - 1;
        double* bb = buf.data();
        for (int k = 0; k < N; ++k) { bb[pos * N + k] = x[k]; bb[(pos + mm) * N + k] = x[k]; }
        const double* p = bb + pos * N;
        const double* cc = c.data();
        double b[N];
        for (int k = 0; k < N; ++k) b[k] = 0.0;
        for (int j = 0; j < hh; ++j) {
            const double cj = cc[j];
            const double* a = p + j * N;
            const double* z = p + (mm - 1 - j) * N;
            for (int k = 0; k < N; ++k) b[k] += cj * (a[k] + z[k]);
        }
        for (int k = 0; k < N; ++k) { y0[k] = center * p[hh * N + k]; y1[k] = b[k]; }
    }
};
template <int N, int MFix = 0>
struct DownsamplerN {
    std::vector<double> c, odd, even;
    double center{};
    int m{}, half{}, po{}, pe{};
    void prepare(const std::vector<double>& h) {
        const int L = int(h.size());
        m = (L - 1) / 2; half = m / 2;
        c.assign(size_t(half), 0.0);
        for (int j = 0; j < half; ++j) c[size_t(j)] = h[size_t(2 * j + 1)];
        center = h[size_t(m)];
        odd.assign(size_t(2 * m * N), 0.0);
        even.assign(size_t((half + 1) * N), 0.0);
        po = pe = 0;
    }
    void reset() noexcept { std::fill(odd.begin(), odd.end(), 0.0); std::fill(even.begin(), even.end(), 0.0); po = pe = 0; }
    void tick(const double* xOdd, const double* xEven, double* out) noexcept {
        const int mm = MFix > 0 ? MFix : m, hh = MFix > 0 ? MFix / 2 : half;
        po = po == 0 ? mm - 1 : po - 1;
        double* oo = odd.data(); double* ee = even.data();
        for (int k = 0; k < N; ++k) { oo[po * N + k] = xOdd[k]; oo[(po + mm) * N + k] = xOdd[k]; ee[pe * N + k] = xEven[k]; }
        pe = pe == hh ? 0 : pe + 1;
        const double* r = oo + po * N;
        const double* cc = c.data();
        double acc[N];
        for (int k = 0; k < N; ++k) acc[k] = 0.0;
        for (int j = 0; j < hh; ++j) {
            const double cj = cc[j];
            const double* a = r + j * N;
            const double* z = r + (mm - 1 - j) * N;
            for (int k = 0; k < N; ++k) acc[k] += cj * (a[k] + z[k]);
        }
        for (int k = 0; k < N; ++k) out[k] = center * ee[pe * N + k] + acc[k];
    }
};
} // namespace mq5::dsp
