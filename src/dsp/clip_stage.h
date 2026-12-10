#pragma once
// D08.3 nested CLIP converter: R -> 4F -> 8F -> 16F, centred ADAA residual,
// 15-tick 16F pad, and matching decimators back to R. Fixed latency 30 R samples
// (15 host samples). Controls are delayed by the up-chain pre-delay so the
// threshold/softness used for a 16F sample belong to that sample's source time.
#include <array>
#include <vector>
#include "dsp/clip.h"
#include "dsp/halfband.h"

namespace mq5::dsp {
class ClipStage {
public:
    static constexpr int kLatencyR = 30;      // at R
    static constexpr int kPreDelayR = 14;     // up chain: 112 ticks at 16F = 14 R samples
    static constexpr int kPad16 = 15;         // alignment pad at 16F
    bool linearDiagnostic{false};             // pass v through instead of residual (latency proof)

    void prepare() {
        const auto h = designHalfband(33);
        for (auto& u : up) u.prepare(h);
        for (auto& d : dn) d.prepare(h);
        reset();
    }
    void reset() noexcept {
        for (auto& u : up) u.reset();
        for (auto& d : dn) d.reset();
        res.reset();
        prevOdd.fill(0.0);
        pad.fill(0.0); padPos = 0;
        ctl.fill({1.0, Knee{}}); ctlPos = 0;
        vm1 = v0 = 0.0;
    }
    /// v: selected tap at R; T: linear threshold; knee: softness. Returns residual at R delayed by 30.
    double tick(double v, double T, const Knee& knee) noexcept {
        // control delay line (pre-delay alignment)
        ctl[ctlPos] = {T, knee};
        ctlPos = (ctlPos + 1) % int(ctl.size());
        const Ctl& c = ctl[ctlPos]; // value written kPreDelayR ticks ago
        double s4[2], s8[4], s16[8];
        up[0].tick(v, s4[0], s4[1]);
        for (int i = 0; i < 2; ++i) up[1].tick(s4[i], s8[2 * i], s8[2 * i + 1]);
        for (int i = 0; i < 4; ++i) up[2].tick(s8[i], s16[2 * i], s16[2 * i + 1]);
        double r16[8];
        for (int i = 0; i < 8; ++i) {
            double y;
            if (linearDiagnostic) {
                y = v0; vm1 = v0; v0 = s16[i];   // same 1-tick delay as the centred residual
            } else {
                const double inv = 1.0 / c.T;
                y = c.T * 0.5 * (c.knee.D(vm1 * inv, v0 * inv) + c.knee.D(v0 * inv, s16[i] * inv));
                vm1 = v0; v0 = s16[i];
            }
            // 15-tick pad
            pad[padPos] = y;
            padPos = (padPos + 1) % (kPad16 + 1);
            r16[i] = pad[padPos];  // written kPad16 ticks ago
        }
        double r8[4], r4[2];
        for (int i = 0; i < 4; ++i) { r8[i] = dn[2].tick(prevOdd[2], r16[2 * i]); prevOdd[2] = r16[2 * i + 1]; }
        for (int i = 0; i < 2; ++i) { r4[i] = dn[1].tick(prevOdd[1], r8[2 * i]); prevOdd[1] = r8[2 * i + 1]; }
        const double r = dn[0].tick(prevOdd[0], r4[0]);
        prevOdd[0] = r4[1];
        return r;
    }

private:
    struct Ctl { double T; Knee knee; };
    std::array<Upsampler2, 3> up;
    std::array<Downsampler2, 3> dn;
    std::array<double, 3> prevOdd{};
    std::array<double, kPad16 + 1> pad{}; int padPos{}; // ring of N+1 gives delay N
    std::array<Ctl, kPreDelayR + 1> ctl{}; int ctlPos{};
    ClipResidual res;
    double vm1{}, v0{};
};
} // namespace mq5::dsp
