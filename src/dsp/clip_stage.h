#pragma once
// D08.3 nested CLIP converter: R -> 4F -> 8F -> 16F, centred ADAA residual,
// 15-tick 16F pad, and matching decimators back to R. Fixed latency 30 R samples
// (15 host samples). Controls are delayed by the up-chain pre-delay so the
// threshold/softness used for a 16F sample belong to that sample's source time.
//
// Phase 4 optimizations (all bit-identical to the plain chain, verified in T12):
//  * divided-difference reuse: D(z[n],z[n+1]) is the next tick's D(z[n-1],z[n]) when T and
//    the knee are unchanged;
//  * quiescent skip: while every R input stays below l*T/G (G = up-chain gain bound), every
//    16F residual is exactly zero and, once the chain has flushed, the output is exactly 0.
//    On resume the stage is reset and the last kReplay R inputs are replayed, which restores
//    every finite-memory state exactly.
#include <array>
#include <vector>
#include "dsp/clip.h"
#include "dsp/halfband.h"

namespace mq5::dsp {
/// N independent lanes sharing one control (stereo lanes of one band). Per-lane arithmetic is
/// identical to N=1, so results are bit-identical; FIR work vectorizes across lanes.
template <int N>
class ClipStageN {
public:
    static constexpr int kLatencyR = 30;      // at R
    static constexpr int kPreDelayR = 14;     // up chain: 112 ticks at 16F = 14 R samples
    static constexpr int kPad16 = 15;         // alignment pad at 16F
    static constexpr int kQuietNeed = 64;     // R ticks below bound before skipping (> chain memory)
    static constexpr int kReplay = 64;        // R samples replayed on resume
    bool linearDiagnostic{false};             // pass v through instead of residual (latency proof)
    bool allowSkip{true};                     // T12 compares skip vs no-skip

    void prepare() {
        const auto h = designHalfband(33);
        for (auto& u : up) u.prepare(h);
        for (auto& d : dn) d.prepare(h);
        // gain bound of each interpolator phase (L1 norm), product over the three stages
        double odd = 0; for (double cc : up[0].c) odd += 2.0 * std::fabs(cc);
        const double g = std::max(std::fabs(up[0].center), odd);
        gainBound = g * g * g * (1.0 + 1e-12);
        reset();
    }
    void reset() noexcept {
        resetChain();
        ctl.fill({1.0, Knee{}}); ctlPos = 0; ctlStable = 0;
        hist.fill(0.0); histPos = 0;
        quiet = 0; skipping = false;
    }
    /// v[N]: selected taps at R; T: linear threshold; knee: softness. out[N]: residual delayed by 30 R.
    void tick(const double* v, double T, const Knee& knee, double* out) noexcept {
        for (int k = 0; k < N; ++k) hist[size_t(histPos * N + k)] = v[k];
        histPos = (histPos + 1) % kReplay;
        const Ctl& prev = ctl[size_t((ctlPos + kPreDelayR) % (kPreDelayR + 1))];
        ctlStable = (T == prev.T && knee.w == prev.knee.w) ? ctlStable + 1 : 0;
        ctl[size_t(ctlPos)] = {T, knee};
        ctlPos = (ctlPos + 1) % (kPreDelayR + 1);
        if (linearDiagnostic || !allowSkip) { run(v, out); return; }
        double vmax = 0.0;
        for (int k = 0; k < N; ++k) vmax = std::max(vmax, std::fabs(v[k]));
        const bool q = vmax * gainBound < knee.l * T && ctlStable > kPreDelayR;
        quiet = q ? quiet + 1 : 0;
        if (skipping) {
            if (q) { for (int k = 0; k < N; ++k) out[k] = 0.0; return; }
            // resume: rebuild every state by replaying retained inputs (bounded work)
            skipping = false;
            resetChain();
            double scratch[N];
            for (int r = 1; r < kReplay; ++r) run(&hist[size_t(((histPos + r - 1) % kReplay) * N)], scratch);
            run(v, out);
            return;
        }
        run(v, out);
        bool zero = true;
        for (int k = 0; k < N; ++k) zero = zero && out[k] == 0.0;
        if (quiet >= kQuietNeed && zero) skipping = true;
    }
    bool isSkipping() const noexcept { return skipping; }

private:
    struct Ctl { double T; Knee knee; };
    std::array<UpsamplerN<N, 16>, 3> up;     // 33 taps: m = 16 fixed at compile time
    std::array<DownsamplerN<N, 16>, 3> dn;
    std::array<double, 3 * N> prevOdd{};
    std::array<double, (kPad16 + 1) * N> pad{}; int padPos{}; // ring of P+1 gives delay P
    std::array<Ctl, kPreDelayR + 1> ctl{}; int ctlPos{}; int ctlStable{};
    std::array<double, kReplay * N> hist{}; int histPos{};
    double vm1[N]{}, v0[N]{};
    double dCache[N]{}; double cacheT{-1}, cacheW{-1}; bool cacheValid{false};
    double gainBound{3.0};
    int quiet{}; bool skipping{false};

    void resetChain() noexcept {
        for (auto& u : up) u.reset();
        for (auto& d : dn) d.reset();
        prevOdd.fill(0.0);
        pad.fill(0.0); padPos = 0;
        for (int k = 0; k < N; ++k) vm1[k] = v0[k] = 0.0;
        cacheValid = false;
    }
    // Replay uses the currently delayed control: it was stationary for the whole replay window
    // (skip entry needs kQuietNeed ticks with stable control; any change ends the skip).
    void run(const double* v, double* out) noexcept {
        const Ctl& c = ctl[size_t(ctlPos)]; // value written kPreDelayR ticks ago
        double s4[2 * N], s8[4 * N], s16[8 * N];
        up[0].tick(v, &s4[0], &s4[N]);
        for (int i = 0; i < 2; ++i) up[1].tick(&s4[i * N], &s8[(2 * i) * N], &s8[(2 * i + 1) * N]);
        for (int i = 0; i < 4; ++i) up[2].tick(&s8[i * N], &s16[(2 * i) * N], &s16[(2 * i + 1) * N]);
        double r16[8 * N];
        const double inv = 1.0 / c.T;
        const bool sameCtl = cacheValid && c.T == cacheT && c.knee.w == cacheW;
        for (int i = 0; i < 8; ++i) {
            for (int k = 0; k < N; ++k) {
                const double sn = s16[i * N + k];
                double y;
                if (linearDiagnostic) {
                    y = v0[k]; vm1[k] = v0[k]; v0[k] = sn;   // same 1-tick delay as the centred residual
                } else {
                    const double dLeft = (sameCtl || i > 0) ? dCache[k] : c.knee.D(vm1[k] * inv, v0[k] * inv);
                    const double dRight = c.knee.D(v0[k] * inv, sn * inv);
                    y = c.T * 0.5 * (dLeft + dRight);
                    dCache[k] = dRight;
                    vm1[k] = v0[k]; v0[k] = sn;
                }
                pad[size_t(padPos * N + k)] = y;
            }
            if (!linearDiagnostic) { cacheValid = true; cacheT = c.T; cacheW = c.knee.w; }
            padPos = (padPos + 1) % (kPad16 + 1);
            for (int k = 0; k < N; ++k) r16[i * N + k] = pad[size_t(padPos * N + k)];  // written kPad16 ticks ago
        }
        double r8[4 * N], r4[2 * N];
        for (int i = 0; i < 4; ++i) { dn[2].tick(&prevOdd[2 * N], &r16[(2 * i) * N], &r8[i * N]); for (int k = 0; k < N; ++k) prevOdd[2 * N + k] = r16[(2 * i + 1) * N + k]; }
        for (int i = 0; i < 2; ++i) { dn[1].tick(&prevOdd[1 * N], &r8[(2 * i) * N], &r4[i * N]); for (int k = 0; k < N; ++k) prevOdd[N + k] = r8[(2 * i + 1) * N + k]; }
        dn[0].tick(&prevOdd[0], &r4[0], out);
        for (int k = 0; k < N; ++k) prevOdd[k] = r4[N + k];
    }
};

/// Scalar convenience wrapper (single lane).
class ClipStage : public ClipStageN<1> {
public:
    double tick(double v, double T, const Knee& knee) noexcept { double o; ClipStageN<1>::tick(&v, T, knee, &o); return o; }
};
} // namespace mq5::dsp
