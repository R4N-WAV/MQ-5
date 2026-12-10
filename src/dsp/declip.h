#pragma once
// D09 DECLIP evidence detector and bounded curvature bridge, one raw channel.
// Scans incoming samples once; decides a run when its second trailing guard
// arrives; evaluates one cubic sample per clock at the read head (t-H).
// All storage is fixed after prepare(); per-sample work is O(1) amortized,
// except the rail table scan (<= 4 entries per sign).
#include <array>
#include <vector>
#include "math/core.h"

namespace mq5::dsp {

/// Cubic Lagrange through K={-1,0,N+1,N+2} at integer position t in 1..N.
inline double bridgeCubic(double a, double b, double c, double d, int N, double t) noexcept {
    const double k0 = -1.0, k1 = 0.0, k2 = N + 1.0, k3 = N + 2.0;
    const double l0 = (t - k1) * (t - k2) * (t - k3) / ((k0 - k1) * (k0 - k2) * (k0 - k3));
    const double l1 = (t - k0) * (t - k2) * (t - k3) / ((k1 - k0) * (k1 - k2) * (k1 - k3));
    const double l2 = (t - k0) * (t - k1) * (t - k3) / ((k2 - k0) * (k2 - k1) * (k2 - k3));
    const double l3 = (t - k0) * (t - k1) * (t - k2) / ((k3 - k0) * (k3 - k1) * (k3 - k2));
    return a * l0 + b * l1 + c * l2 + d * l3;
}
/// Peak of the normalized bridge over the run (bounded scan of a cubic: closed form via derivative roots).
inline double bridgePeak(double a, double b, double c, double d, int N) noexcept {
    // Evaluate at endpoints and real stationary points inside [1,N].
    double best = std::max(bridgeCubic(a, b, c, d, N, 1.0), bridgeCubic(a, b, c, d, N, double(N)));
    // Fit cubic coefficients by evaluating at 4 points then differentiate (finite form).
    const double y0 = bridgeCubic(a, b, c, d, N, 0.0), y1 = bridgeCubic(a, b, c, d, N, 1.0);
    const double y2 = bridgeCubic(a, b, c, d, N, 2.0), y3 = bridgeCubic(a, b, c, d, N, 3.0);
    // Newton forward differences -> power basis
    const double d1 = y1 - y0, d2 = y2 - 2 * y1 + y0, d3 = y3 - 3 * y2 + 3 * y1 - y0;
    // y(t)=y0 + d1 t + d2 t(t-1)/2 + d3 t(t-1)(t-2)/6
    const double c3 = d3 / 6.0, c2 = d2 / 2.0 - d3 / 2.0, c1 = d1 - d2 / 2.0 + d3 / 3.0;
    const double A = 3 * c3, B = 2 * c2, C = c1;
    auto consider = [&](double t) { if (t >= 1.0 && t <= N) best = std::max(best, bridgeCubic(a, b, c, d, N, t)); };
    if (std::fabs(A) < 1e-300) { if (std::fabs(B) > 1e-300) consider(-C / B); }
    else {
        const double disc = B * B - 4 * A * C;
        if (disc >= 0) { const double s = std::sqrt(disc); consider((-B + s) / (2 * A)); consider((-B - s) / (2 * A)); }
    }
    return best;
}

struct DeclipDescriptor {
    long long start{-1};   // absolute index of first plateau sample
    int n{};
    double a{}, b{}, c{}, d{}; // normalized (positive orientation, unit rail)
    double T{}, sign{1}, conf{};
};

struct DeclipStats { unsigned accepted{}, rejectedShape{}, rejectedSpan{}, rejectedConf{}, oversize{}, seams{}; double lastConf{}, peakCorrection{}; };

class DeclipChannel {
public:
    void prepare(double F) {
        M = int(std::ceil(0.006 * F - 1e-9));
        H = M + 2;
        railWindow = (long long)std::ceil(0.1 * F);
        const int cap = 2 * H + int(railWindow) + 64;
        ring.assign(cap, 0.0); valid.assign(cap, 0);
        ringSize = cap;
        descs.assign(size_t(H / 3 + 8), {});
        reset();
    }
    void reset() noexcept {
        std::fill(ring.begin(), ring.end(), 0.0); std::fill(valid.begin(), valid.end(), 0);
        for (auto& d : descs) d = {};
        dHead = dTail = 0; t = 0; runStart = -1; runLen = 0; runVal = 0; pendingEnd = -1;
        for (auto& r : rails) r = {};
        active = {}; activeValid = false; stats = {};
    }
    /// Mark a transport seam/discontinuity before the next sample.
    void seam() noexcept { runStart = -1; runLen = 0; pendingEnd = -1; seamAt = t; ++stats.seams; }

    /// Push raw sample x (finite-sanitized by caller; okFlag=false for replaced nonfinite).
    /// Returns the raw residual estimate (estimate-input)*conf for the sample at t-H
    /// (0 when none), and writes that delayed raw sample to delayedRaw.
    double push(double x, bool okFlag, double& delayedRaw) noexcept {
        const long long now = t;
        ring[idx(now)] = x; valid[idx(now)] = okFlag ? 1 : 0;
        // 1) complete a pending decision (needs guard now-1 and now)
        if (pendingEnd >= 0 && now == pendingEnd + 1) { decide(pendingRunStart, pendingRunLen); pendingEnd = -1; }
        // 2) run tracking
        scan(now, x, okFlag);
        // 3) read head
        double out = 0.0;
        const long long rh = now - H;
        delayedRaw = rh >= 0 ? ring[idx(rh)] : 0.0;
        if (rh >= 0) out = readHead(rh, delayedRaw);
        ++t;
        return out;
    }
    int latency() const noexcept { return H; }
    DeclipStats stats{};
    bool enabled{true}; // when false, detection is skipped but history is kept

private:
    struct Rail { double T{}; long long at{-1000000000}; };
    std::vector<double> ring; std::vector<unsigned char> valid; int ringSize{1};
    std::vector<DeclipDescriptor> descs; size_t dHead{}, dTail{};
    int M{288}, H{290}; long long railWindow{4800};
    long long t{}, seamAt{-1};
    long long runStart{-1}; int runLen{}; double runVal{};
    long long pendingEnd{-1}, pendingRunStart{-1}; int pendingRunLen{};
    std::array<Rail, 4> rails[2]{};
    DeclipDescriptor active{}; bool activeValid{};

    size_t idx(long long i) const noexcept { return size_t(i % ringSize); }
    double at(long long i) const noexcept { return ring[idx(i)]; }
    static double epsFor(double T) noexcept { return std::max(2e-7, 2e-5 * std::fabs(T)); }

    void scan(long long now, double x, bool ok) noexcept {
        if (runStart >= 0 && ok && x != 0.0 && runVal != 0.0 && (x > 0) == (runVal > 0) &&
            std::fabs(x - runVal) <= epsFor(runVal)) {
            ++runLen;
            return;
        }
        // run ended at now-1
        if (runStart >= 0 && runLen >= 3 && enabled) {
            if (runLen > M) ++stats.oversize;
            else { pendingEnd = now; pendingRunStart = runStart; pendingRunLen = runLen; }
        }
        runStart = ok ? now : -1; runLen = ok ? 1 : 0; runVal = x;
    }

    void decide(long long s, int n) noexcept {
        const long long e = s + n; // first trailing guard
        if (s - 2 < 0 || (seamAt >= 0 && s - 2 < seamAt)) return;
        for (long long i = s - 2; i <= e + 1; ++i) if (!valid[idx(i)]) return;
        const double T = std::fabs(at(s));
        const double sg = at(s) > 0 ? 1.0 : -1.0;
        const double eps = epsFor(T);
        if (T < 0.01) return;
        const double a = sg * at(s - 2) / T, b = sg * at(s - 1) / T, c = sg * at(e) / T, d = sg * at(e + 1) / T;
        const double p = b - a, q = c - d, ii = 1.0 - b, jj = 1.0 - c;
        if (!(p > 0 && q > 0 && ii * T > 3 * eps && jj * T > 3 * eps)) { ++stats.rejectedShape; return; }
        // no second plateau in guards
        if (std::fabs(at(s - 2) - at(s - 1)) <= eps || std::fabs(at(e) - at(e + 1)) <= eps) { ++stats.rejectedShape; return; }
        const double E = (std::max(0.0, ii - p) + std::max(0.0, jj - q)) / (p + q + ii + jj + 1e-12);
        const double Cshape = 1.0 - smoothU(0.15, 0.55, E);
        const double Cspan = 1.0 - smoothU(0.85 * M, M + 1.0, double(n));
        double C = Cshape * Cspan;
        // recurring rail evidence (per sign, up to 4 rails, 100 ms)
        auto& tab = rails[sg > 0 ? 0 : 1];
        bool repeated = false; int oldest = 0;
        for (int k = 0; k < 4; ++k) {
            if (s - tab[k].at <= railWindow && std::fabs(T - tab[k].T) <= std::max(4 * eps, 0.0002 * T)) { repeated = true; tab[k] = {T, s}; break; }
            if (tab[k].at < tab[oldest].at) oldest = k;
        }
        if (!repeated) { C *= 0.65; tab[oldest] = {T, s}; }
        const double pk = bridgePeak(a, b, c, d, n);
        C *= 1.0 - smoothU(2.0, 3.0, pk);
        stats.lastConf = C;
        if (C < 0.35) { ++stats.rejectedConf; return; }
        // push descriptor
        const size_t next = (dHead + 1) % descs.size();
        if (next == dTail) return; // bounded: cannot happen with capacity H/3+8
        descs[dHead] = {s, n, a, b, c, d, T, sg, C};
        dHead = next;
        ++stats.accepted;
    }

    double readHead(long long rh, double raw) noexcept {
        if (!activeValid && dTail != dHead && descs[dTail].start == rh) { active = descs[dTail]; activeValid = true; dTail = (dTail + 1) % descs.size(); }
        // drop stale descriptors (seam/reset)
        while (!activeValid && dTail != dHead && descs[dTail].start < rh) dTail = (dTail + 1) % descs.size();
        if (!activeValid) return 0.0;
        const double tpos = double(rh - active.start + 1);
        double out = 0.0;
        if (enabled) {
            const double y0 = bridgeCubic(active.a, active.b, active.c, active.d, active.n, tpos);
            const double est = active.sign * active.T * std::clamp(y0, 1.0, 2.0);
            out = (est - raw) * active.conf;
            stats.peakCorrection = std::max(stats.peakCorrection, std::fabs(out));
        }
        if (rh - active.start + 1 >= active.n) activeValid = false;
        return out;
    }
};
} // namespace mq5::dsp
