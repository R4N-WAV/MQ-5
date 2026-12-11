// MQ-5 engine, per-sample scheduler and R-rate line (D02 flow, D05 routing, D06-D09 modes).
#include <algorithm>
#include <cstring>
#include "engine/engine.h"

namespace mq5 {
namespace {
enum FreshBit : unsigned { kPass = 1, kEq = 2, kDyn = 4, kClipTap = 8, kCont = 16, kDecl = 32, kSolo = 64, kThick = 256 };
inline double raisedCos(double p) noexcept { return 0.5 - 0.5 * std::cos(kPi * std::clamp(p, 0.0, 1.0)); }
inline void cellDC(dsp::Cell& c, double x) noexcept { c.s1 = 0.0; c.s2 = x; }
inline bool sameVersion(long long v, long long& applied) noexcept {
    if (v == applied) return true;
    applied = v;
    return false;
}
} // namespace

// ============================================================================ process()
template <class T>
void Engine::process(const T* const* in, T* const* out, int n, const ParamEvent* ev, int nev, const Transport& tr) noexcept {
    if (!prepared_) return;
    nev = std::clamp(nev, 0, kMaxEvents);
    // Pre-pass: link events of the same parameter (backwards) without allocation.
    for (int e = nev - 1; e >= 0; --e) {
        const int idx = paramIndex(ev[e].id);
        evIdx_[e] = (idx >= 0 && std::isfinite(ev[e].value)) ? idx : -1;
        if (evIdx_[e] < 0) continue;
        nextSame_[e] = firstEv_[idx];
        firstEv_[idx] = e;
    }
    int nActive = 0;
    for (int e = 0; e < nev; ++e) {
        const int idx = evIdx_[e];
        if (idx < 0 || firstEv_[idx] != e) continue;
        active_[nActive++] = idx;
        curEv_[idx] = e;
        rampV0_[idx] = targetNorm_[idx];
        rampT0_[idx] = -1;
    }
    auto lastOf = [&](int e) {  // skip duplicate offsets: last wins
        while (nextSame_[e] >= 0 && ev[nextSame_[e]].offset <= ev[e].offset) e = nextSame_[e];
        return e;
    };
    for (int a = 0; a < nActive; ++a) curEv_[active_[a]] = lastOf(curEv_[active_[a]]);

    if (n <= 0) { // zero-sample flush: apply final values
        for (int a = 0; a < nActive; ++a) {
            int e = curEv_[active_[a]];
            while (nextSame_[e] >= 0) e = nextSame_[e];
            targetNorm_[active_[a]] = clamp01(ev[e].value);
            immediateDirty_ = true;
        }
    }
    for (int i = 0; i < n; ++i) {
        // ---- parameter frame at source time t_
        bool changed = immediateDirty_;
        immediateDirty_ = false;
        for (int a = 0; a < nActive; ++a) {
            const int p = active_[a];
            const int e = curEv_[p];
            if (e < 0) continue;
            const int off = std::clamp(ev[e].offset, std::max(0, rampT0_[p]), n - 1);
            const double v1 = clamp01(ev[e].value);
            double v;
            if (isContinuous_[p] && i < off) v = rampV0_[p] + (v1 - rampV0_[p]) * double(i - rampT0_[p]) / double(off - rampT0_[p]);
            else v = i >= off ? v1 : rampV0_[p];
            if (targetNorm_[p] != v) { targetNorm_[p] = v; changed = true; }
            if (i >= off) {
                rampV0_[p] = v1; rampT0_[p] = off;
                curEv_[p] = nextSame_[e] >= 0 ? lastOf(nextSame_[e]) : -1;
            }
        }
        if (changed) ++verCounter_;
        frameVer_[size_t(t_ % frameLen_)] = verCounter_;
        std::memcpy(&frames_[size_t(t_ % frameLen_) * kParamCount], targetNorm_.data(), sizeof(double) * kParamCount);
        transportAdvance(tr, i);
        // ---- audio (read all inputs before any in-place write)
        double x[2] = {double(in[0][i]), channels_ == 2 ? double(in[1][i]) : 0.0};
        double y[2];
        processHostSample(x, y);
        out[0][i] = T(y[0]);
        if (channels_ == 2) out[1][i] = T(y[1]);
        ++t_;
    }
    for (int a = 0; a < nActive; ++a) firstEv_[active_[a]] = -1;
    for (int e = 0; e < nev; ++e) if (evIdx_[e] >= 0) firstEv_[evIdx_[e]] = -1;
}
template void Engine::process<float>(const float* const*, float* const*, int, const ParamEvent*, int, const Transport&) noexcept;
template void Engine::process<double>(const double* const*, double* const*, int, const ParamEvent*, int, const Transport&) noexcept;

// ============================================================================ host sample
void Engine::processHostSample(const double in[2], double out[2]) noexcept {
    const long long t = t_;
    const int nc = channels_;
    // ---- raw history, bypass FIFO, DECLIP evidence (raw L/R before anything else)
    double rawD[2] = {0, 0}, delayedRaw[2] = {0, 0}, res[2] = {0, 0};
    bool anyDeclip = false;
    for (auto& B : bands_) anyDeclip = anyDeclip || B.fAmt.target > 0.0 || B.fAmt.v > 0.0;
    for (int c = 0; c < nc; ++c) {
        const bool ok = std::isfinite(in[c]);
        const double x = ok ? in[c] : 0.0;
        if (!ok) ++meters_.nonFiniteInputs;
        meters_.inPeak[c] = std::max(meters_.inPeak[c], std::fabs(x));
        rawD[c] = rawFifo_[c][size_t(rawPos_)];
        rawFifo_[c][size_t(rawPos_)] = x;
        declip_[c].enabled = anyDeclip;
        res[c] = declip_[c].push(x, ok, delayedRaw[c]);
    }
    rawPos_ = (rawPos_ + 1) % D_;

    // ---- C0: restored input
    const double* fr0 = frameAt(t - H_);
    if (!sameVersion(frameVer_[size_t(std::max(0LL, t - H_) % frameLen_)], applied0_)) {
        applyDeclipFrame(fr0);
        inGain_.target = toPhysical((*table_)[paramIndex(pid::Input)], fr0[paramIndex(pid::Input)]);
        inGain_.alpha = aGF_; inGain_.snap = 1e-12 * 48;
    }
    double corr[2] = {0, 0}, audDecl[2] = {0, 0};
    {
        double u[kBands];
        double sumU = 0;
        for (int b = 0; b < kBands; ++b) {
            auto& B = bands_[b];
            B.fAmt.tick(); B.fLogF.tick(); B.fLogQ.tick();
            u[b] = B.fAmt.v;   // already gated by mode == CLIP and band bypass at C0 time
            sumU += u[b];
        }
        if (sumU > 0.0) {
            for (int b = 0; b < kBands; ++b) {
                if (u[b] <= 0.0) continue;
                auto& B = bands_[b];
                const auto& cfg = B.slot[B.cur].cfg;
                if (B.fLogF.v != B.keyFF || B.fLogQ.v != B.keyQF) {
                    B.keyFF = B.fLogF.v; B.keyQF = B.fLogQ.v;
                    const double fc = std::exp(B.fLogF.v), q = std::exp(B.fLogQ.v);
                    B.creaF = dsp::creativeCoef(fc, F_, q);
                    const double g = std::tan(kPi * fc / F_);
                    B.onePoleUF = g / (1.0 + g);
                }
                double den = 0;
                for (int j = 0; j < kBands; ++j) den += u[j] * (j == b ? 1.0 : W_[b][j]);
                const double w = u[b] / std::max(1.0, den);
                const bool shelfSel = bandHasShape(b) && cfg.shape == 0;
                auto filt = [&](int lane, double e) {
                    if (shelfSel) { const auto o = B.dOne[lane].tick(e, B.onePoleUF); return b == 0 ? o.lo : o.hi; }
                    return B.dTap[lane].tick(e, B.creaF);
                };
                double cc[2] = {0, 0};
                if (nc == 1) {
                    if (dsp::routeAvailableMono(dsp::Route(cfg.route))) cc[0] = filt(0, res[0]);
                } else if (cfg.route == int(dsp::Route::Stereo)) {
                    cc[0] = filt(0, res[0]); cc[1] = filt(1, res[1]);
                } else {
                    const auto a = dsp::routeVector(dsp::Route(cfg.route));
                    const double v = filt(0, a.l * res[0] + a.r * res[1]);
                    cc[0] = a.l * v; cc[1] = a.r * v;
                }
                for (int c = 0; c < nc; ++c) {
                    corr[c] += w * cc[c];
                    if (b == audBand_) audDecl[c] += w * cc[c];
                }
                meters_.band[b].declipPeak = std::max(meters_.band[b].declipPeak, std::max(std::fabs(w * cc[0]), std::fabs(w * cc[1])));
            }
        } else {
            // centre: gate everything, including filter tails
            for (auto& B : bands_) for (int l = 0; l < 2; ++l) { B.dTap[l].cell.reset(); B.dOne[l].reset(); }
        }
    }
    for (int c = 0; c < nc; ++c) {
        // declip delta monitor FIFO (to output time)
        const double old = declipMonFifo_[c][size_t(declipMonPos_)];
        declipMonFifo_[c][size_t(declipMonPos_)] = audDecl[c];
        audDecl[c] = old;
    }
    declipMonPos_ = (declipMonPos_ + 1) % std::max(1, D_ - H_);

    inGain_.tick();
    const double gIn = dbToGain(inGain_.v);
    double up0[2] = {0, 0}, up1[2] = {0, 0};
    for (int c = 0; c < nc; ++c) up_[c].tick((delayedRaw[c] + corr[c]) * gIn, up0[c], up1[c]);

    // ---- C1: line controls
    const long long c1 = t - H_ - upDelayHost_;
    const double* fr1 = frameAt(c1);
    if (!sameVersion(frameVer_[size_t(std::max(0LL, c1) % frameLen_)], applied1_)) applyFrameToBands(fr1, true);
    // clip overlap geometry at absolute 128-sample ticks
    {
        // Recompute only when the geometry changed (D05); otherwise W stays and needs no interpolation.
        int nClip = 0;
        for (auto& B : bands_) nClip += B.slot[B.cur].cfg.mode == int(Mode::CLIP);
        if ((t & 127) == 0) {
            bool changed = false;
            for (auto& B : bands_) {
                const Cfg& c = B.slot[B.cur].cfg;
                const int key = c.mode | (c.shape << 2) | (c.route << 3);
                if (B.logF.v != B.wKeyF || B.logQ.v != B.wKeyQ || key != B.wKeyCfg) { changed = true; B.wKeyF = B.logF.v; B.wKeyQ = B.logQ.v; B.wKeyCfg = key; }
            }
            if (nClip >= 2 && (changed || wDirty_)) { updateClipWeights(); wDirty_ = false; }
            else { Wprev_ = W_; if (changed) wDirty_ = true; }
        }
    }
    // transport stamp for this source time
    const TStamp ts = c1 >= 0 ? tRing_[size_t(c1 % frameLen_)] : TStamp{0, 120, 0, 1};
    meters_.pumpSynced = ts.valid != 0;
    double mon0[2] = {0, 0}, mon1[2] = {0, 0};
    double io0[2] = {up0[0], up0[1]}, io1[2] = {up1[0], up1[1]};
    curStamp_ = ts; curPhase_ = 0; lineTick(io0, mon0);
    curPhase_ = 1; lineTick(io1, mon1);
    for (auto& B : bands_) { B.prevStampQ = ts.quarters; B.havePrevStamp = true; }

    double wet[2] = {0, 0}, mon[2] = {0, 0};
    for (int c = 0; c < nc; ++c) {
        wet[c] = down_[c].tick(prevOdd_[c], io0[c]); prevOdd_[c] = io1[c];
        mon[c] = monDown_[c].tick(monPrevOdd_[c], mon0[c]); monPrevOdd_[c] = mon1[c];
        mon[c] += audDecl[c];
    }

    // ---- C3: output stage
    const double* fr3 = frameAt(t - D_);
    if (!sameVersion(frameVer_[size_t(std::max(0LL, t - D_) % frameLen_)], applied3_)) {
        outGain_.target = toPhysical((*table_)[paramIndex(pid::Output)], fr3[paramIndex(pid::Output)]);
        outGain_.alpha = aGF_; outGain_.snap = 1e-12 * 48;
        autoGainOn_ = fr3[paramIndex(pid::AutoGain)] >= 0.5;
        bypassTarget_ = fr3[paramIndex(pid::Bypass)] >= 0.5 ? 1.0 : 0.0;
    }
    outGain_.tick();
    // Auto Gain (K-weighted, stereo-linked mean power, absolute 10 ms ticks)
    {
        double pd = 0, pw = 0;
        for (int c = 0; c < nc; ++c) {
            const double d = kDry_[c].tick(rawD[c]), w = kWet_[c].tick(wet[c]);
            pd += d * d; pw += w * w;
        }
        pd /= nc; pw /= nc;
        eDry_ += agAlpha_ * (pd - eDry_); eWet_ += agAlpha_ * (pw - eWet_);
        eDry_ = flushDenormal(eDry_); eWet_ = flushDenormal(eWet_);
        if (t % agTickLen_ == 0) {
            const double floor = std::pow(10.0, -6.5);
            if (eDry_ > floor && eWet_ > floor)
                agTarget_ = std::clamp(10.0 * std::log10((eDry_ + 1e-12) / (eWet_ + 1e-12)), -9.0, 9.0);
            // energy time constant: >= two pump periods when longer than 400 ms
            double tmax = 0.4;
            for (auto& B : bands_)
                if (B.slot[B.cur].cfg.mode == int(Mode::PUMP))
                    tmax = std::max(tmax, 2.0 * 60.0 * dsp::pumpPeriodQuarters(B.rateIdx, B.timingIdx) / std::max(1.0, ts.bpm));
            agAlpha_ = onePoleAlpha(tmax, F_);
        }
        if (autoGainOn_) { agSmooth_ += agSmoothAlpha_ * (agTarget_ - agSmooth_); agApplied_ = agSmooth_; }
        else {
            agApplied_ += agFadeAlpha_ * (0.0 - agApplied_);
            if (std::fabs(agApplied_) < 1e-9) agApplied_ = 0.0;
            agSmooth_ = agApplied_;
        }
        meters_.autoGainDb = agApplied_;
    }
    const double gOut = dbToGain(outGain_.v), gAG = agApplied_ == 0.0 ? 1.0 : dbToGain(agApplied_);
    // audition fades (5 ms), one at a time
    {
        // finite 5 ms fades; a change of band/kind fades out fully before switching
        const bool want = audReqKind_ != AuditionKind::None && audReqBand_ >= 0 && audReqBand_ < kBands;
        const bool same = want && audReqBand_ == audBand_ && audReqKind_ == audKind_;
        audRamp_.set(same);
        audW_ = audRamp_.tick();
        if (!same && audRamp_.atZero()) { audBand_ = want ? audReqBand_ : -1; audKind_ = want ? audReqKind_ : AuditionKind::None; }
    }
    // global bypass (5 ms, exact endpoints)
    bypassRamp_.set(bypassTarget_ >= 0.5);
    bypassW_ = bypassRamp_.tick();   // finite 5 ms raised cosine: exactly raw once complete
    double post[2] = {0.0, 0.0};   // normal output before temporary audition (analyzer tap)
    for (int c = 0; c < nc; ++c) {
        double y = wet[c] * gAG * gOut;
        double normal = y;
        if (audW_ > 0.0) y = (1.0 - audW_) * y + audW_ * mon[c] * gOut;
        if (bypassW_ >= 1.0) { y = rawD[c]; normal = rawD[c]; }
        else if (bypassW_ > 0.0) { y = (1.0 - bypassW_) * y + bypassW_ * rawD[c]; normal = (1.0 - bypassW_) * normal + bypassW_ * rawD[c]; }
        out[c] = y;
        post[c] = normal;
        meters_.outPeak[c] = std::max(meters_.outPeak[c], std::fabs(y));
    }
    if (tapOn_.load(std::memory_order_relaxed)) {   // view-only side channel; drop (and flag a gap) when full
        const uint32_t w = tapW_.load(std::memory_order_relaxed), r = tapR_.load(std::memory_order_acquire);
        if (w - r < uint32_t(kTapFrames)) {
            const uint32_t i = w & uint32_t(kTapFrames - 1);
            tap_[2 * i] = float(post[0]); tap_[2 * i + 1] = float(nc == 2 ? post[1] : post[0]);
            tapW_.store(w + 1, std::memory_order_release);
            tapWrites_.fetch_add(1, std::memory_order_relaxed);
        } else tapGap_.store(true, std::memory_order_relaxed);
    }
    if (nc == 1) out[1] = 0.0;
}

// ============================================================================ R-rate line
void Engine::lineTick(double io[2], double mon[2]) noexcept {
    const int nc = channels_;
    double x[2] = {io[0], nc == 2 ? io[1] : 0.0};
    // ---- per band control smoothing, transitions, coefficients
    for (int b = 0; b < kBands; ++b) {
        auto& B = bands_[b];
        if (!B.settled) {
            B.logF.tick(); B.logQ.tick(); B.eqGain.tick(); B.pumpDepth.tick(); B.compAmt.tick(); B.clipAmt.tick();
            B.makeup.tick(); B.softness.tick(); B.contain.tick(); B.attack.tick(); B.release.tick();
            {   // circular offset smoothing
                double d = B.offsetTarget - B.offsetFrac;
                d -= std::round(d);
                B.offsetFrac = std::fabs(d) < 1e-12 ? B.offsetTarget : B.offsetFrac + aFQ_ * d;
            }
            B.settled = B.logF.v == B.logF.target && B.logQ.v == B.logQ.target && B.eqGain.v == B.eqGain.target &&
                        B.pumpDepth.v == B.pumpDepth.target && B.compAmt.v == B.compAmt.target && B.clipAmt.v == B.clipAmt.target &&
                        B.makeup.v == B.makeup.target && B.softness.v == B.softness.target && B.contain.v == B.contain.target &&
                        B.attack.v == B.attack.target && B.release.v == B.release.target && B.offsetFrac == B.offsetTarget;
        }
        {   // B class: finite 5 ms raised-cosine band bypass with exact endpoints
            const bool wasFull = B.bypassRamp.atOne();
            B.bypassRamp.set(B.bypassTarget >= 0.5);
            B.bypassW = B.bypassRamp.tick();
            if (wasFull && !B.bypassRamp.atOne())   // leaving full bypass: frozen lanes restart at DC steady state
                for (auto& s : B.slot) for (auto& l : s.lane) l.fresh = 0xFFFFFFFFu;
        }
        if (B.xfActive) {
            ++B.xfPos;
            B.xf = double(B.xfPos) / B.xfLen;
            if (B.xfPos >= B.xfLen) {
                B.xfActive = false; B.xf = 1.0;
                B.slot[1 - B.cur].cfg = B.slot[B.cur].cfg;
                if (B.pendingValid) { B.pendingValid = false; const Cfg p = B.pending; if (!(p == B.slot[B.cur].cfg)) startTransition(b, p); }
            }
        }
        if (B.logF.v != B.keyF || B.logQ.v != B.keyQ || B.eqGain.v != B.keyEq) {
            const bool fq = B.logF.v != B.keyF || B.logQ.v != B.keyQ;
            B.keyF = B.logF.v; B.keyQ = B.logQ.v; B.keyEq = B.eqGain.v;
            const double fc = effFreq(std::exp(B.logF.v)), q = std::exp(B.logQ.v);
            if (fq) {
                B.crea = dsp::creativeCoef(fc, R_, q);
                const double g = std::tan(kPi * fc / R_);
                B.onePoleU = g / (1.0 + g);
                const double sigma = b == 0 ? -1.0 : 1.0;
                const double fd = std::clamp(fc * std::pow(2.0, sigma * 0.25 * std::log2(q / 0.7)), 10.0, 0.475 * F_);
                const double gd = std::tan(kPi * fd / R_);
                B.detU = gd / (1.0 + gd);
                B.alphaE = onePoleAlpha(std::clamp(0.45 / fc, 0.002, 0.025), R_);
                for (int c = 0; c < 2; ++c) B.expand[c].setCorner(R_, fc);
            }
            if (bandHasShape(b)) {
                const auto side = b == 0 ? dsp::ShelfSide::Low : dsp::ShelfSide::High;
                if (soundRev_ >= 1) B.meq = dsp::matchedShelf(side, fc, R_, q, B.eqGain.v, soundRev_);
                else B.shelf = dsp::shelfCoef(side, fc, R_, q, B.eqGain.v);
            } else {
                if (soundRev_ >= 1) B.meq = dsp::matchedBell(fc, R_, q, B.eqGain.v, soundRev_);
                else B.bell = dsp::bellCoef(fc, R_, q, B.eqGain.v);
            }
            if (fq) B.clipEnvAlpha = onePoleAlpha(std::clamp(0.75 / fc, 0.0005, 0.012), R_);
        }
    }

    if (!diag.linearizeLine)
        for (int c = 0; c < nc; ++c) {
            x[c] = mag_[c].tick(x[c], magP_);
            meters_.magneticExcursions = mag_[0].excursions + mag_[1].excursions;
        }

    double audDelta[2] = {0, 0};
    // Generic routed application of one element for one band over both config slots.
    // present(cfg) -> bool ; elem(Lane&, slotIdx, laneIdx, v) -> y
    auto applyGroup = [&](int b, double* bus, auto&& present, auto&& elem) {
        auto& B = bands_[b];
        if (B.bypassW >= 1.0) return;
        const double keep = 1.0 - B.bypassW;
        double acc[2] = {0, 0};
        for (int k = 0; k < 2; ++k) {
            const int si = k == 0 ? B.cur : 1 - B.cur;
            if (k == 1 && !B.xfActive) break;
            Slot& S = B.slot[si];
            if (!present(S.cfg)) continue;
            const double w = keep * (B.xfActive ? (k == 0 ? raisedCos(B.xf) : 1.0 - raisedCos(B.xf)) : 1.0);
            double y[2] = {bus[0], bus[1]};
            const int route = S.cfg.route;
            if (nc == 1) {
                if (dsp::routeAvailableMono(dsp::Route(route))) y[0] = elem(S.lane[0], si, 0, bus[0]);
            } else if (route == int(dsp::Route::Stereo)) {
                y[0] = elem(S.lane[0], si, 0, bus[0]);
                y[1] = elem(S.lane[1], si, 1, bus[1]);
            } else {
                const auto a = dsp::routeVector(dsp::Route(route));
                const double v = a.l * bus[0] + a.r * bus[1];
                const double d = elem(S.lane[0], si, 0, v) - v;
                y[0] += a.l * d; y[1] += a.r * d;
            }
            acc[0] += w * (y[0] - bus[0]); acc[1] += w * (y[1] - bus[1]);
        }
        bus[0] += acc[0]; bus[1] += acc[1];
        if (b == audBand_ && audKind_ == AuditionKind::Delta) { audDelta[0] += acc[0]; audDelta[1] += acc[1]; }
    };

    // ---- Group 1: pass filters (B1 HP, B5 LP)
    for (int b : {0, 4}) {
        auto& B = bands_[b];
        const double busIn[2] = {x[0], x[1]};
        applyGroup(b, x, [](const Cfg& c) { return c.shape == 1; },
            [&](Lane& l, int si, int, double v) {
                Slot& S = B.slot[si];
                if (S.passKeyF != B.keyF || S.passKeyQ != B.keyQ || S.passKeySlope != S.cfg.slope) {
                    S.passKeyF = B.keyF; S.passKeyQ = B.keyQ; S.passKeySlope = S.cfg.slope;
                    S.pass = dsp::passCoef(b == 0 ? dsp::PassType::HighPass : dsp::PassType::LowPass, S.cfg.slope,
                                           effFreq(std::exp(B.logF.v)), R_, std::exp(B.logQ.v));
                }
                if ((l.fresh & kPass) && B.pbWarm && S.cfg.route == B.pbRoute && !diag.coldPassSwitch) {
                    // warm start from the bank (its state is as of the end of the previous tick)
                    const auto& W = B.pb[size_t(&l == &S.lane[1] ? 1 : 0)];
                    l.pass.reset();
                    switch (S.cfg.slope) {
                    case 0: l.pass.p1 = W.p1; break;
                    case 1: l.pass.s[0] = W.s12; break;
                    case 2: l.pass.p1 = W.p1; l.pass.s[0] = W.s18; break;
                    default: l.pass.s[0] = W.s24a; l.pass.s[1] = W.s24b; break;
                    }
                    l.fresh &= ~unsigned(kPass);
                }
                if (l.fresh & kPass) {
                    l.pass.reset(); l.pass.p1.z = v;
                    // DC steady state of each section's input
                    const bool hp = b == 0;
                    double xin = S.pass.firstOrder ? (hp ? 0.0 : v) : v;
                    for (int k = 0; k < 2; ++k) { cellDC(l.pass.s[k], xin); xin = hp ? 0.0 : xin; }
                    l.fresh &= ~unsigned(kPass);
                }
                return l.pass.tick(v, S.pass);
            });
        // advance the warm bank with the same inputs the pass slots received this tick
        const Cfg& cc = B.slot[B.cur].cfg;
        if (cc.shape != 1) { B.pbWarm = false; B.pbRoute = -1; continue; }
        if (B.pbKeyF != B.keyF || B.pbKeyQ != B.keyQ) {
            B.pbKeyF = B.keyF; B.pbKeyQ = B.keyQ;
            for (int sl = 0; sl < 4; ++sl)
                B.pbc[size_t(sl)] = dsp::passCoef(b == 0 ? dsp::PassType::HighPass : dsp::PassType::LowPass, sl,
                                                  effFreq(std::exp(B.logF.v)), R_, std::exp(B.logQ.v));
        }
        if (cc.route != B.pbRoute) { B.pbRoute = cc.route; B.pbWarm = false; }
        const bool hp = b == 0;
        double vin[2] = {0, 0}; int nl = 0;
        if (nc == 1) { if (dsp::routeAvailableMono(dsp::Route(cc.route))) { vin[0] = busIn[0]; nl = 1; } }
        else if (cc.route == int(dsp::Route::Stereo)) { vin[0] = busIn[0]; vin[1] = busIn[1]; nl = 2; }
        else { const auto a = dsp::routeVector(dsp::Route(cc.route)); vin[0] = a.l * busIn[0] + a.r * busIn[1]; nl = 1; }
        const auto& c0 = B.pbc[0]; const auto& c1 = B.pbc[1]; const auto& c2 = B.pbc[2]; const auto& c3 = B.pbc[3];
        for (int ln = 0; ln < nl; ++ln) {
            auto& W = B.pb[size_t(ln)];
            const double v = vin[ln];
            if (!B.pbWarm) {   // DC steady state of each section's input (same policy as a fresh lane)
                W.p1.z = v;
                cellDC(W.s12, v); cellDC(W.s24a, v);
                cellDC(W.s18, hp ? 0.0 : v); cellDC(W.s24b, hp ? 0.0 : v);
            }
            const auto o1 = W.p1.tick(v, c0.u);
            const double y1 = hp ? o1.hi : o1.lo;
            (void)W.s12.tickR(v, c1.g, c1.k[0], c1.recip[0]);
            (void)W.s18.tickR(y1, c2.g, c2.k[0], c2.recip[0]);
            const auto oa = W.s24a.tickR(v, c3.g, c3.k[0], c3.recip[0]);
            (void)W.s24b.tickR(hp ? oa.hi : oa.lo, c3.g, c3.k[1], c3.recip[1]);
        }
        B.pbWarm = true;
    }
    // ---- Group 2: static EQ (bells B2-4, shelves on B1/B5 when shape = Shelf)
    for (int b = 0; b < kBands; ++b) {
        auto& B = bands_[b];
        const bool edge = bandHasShape(b);
        applyGroup(b, x, [](const Cfg& c) { return c.mode == int(Mode::EQ) && c.shape == 0; },
            [&](Lane& l, int, int, double v) {
                dsp::Cell& cell = edge ? l.shelf.cell : l.bell.cell;
                if (l.fresh & kEq) { cellDC(cell, v); l.fresh &= ~unsigned(kEq); }
                double y;
                if (soundRev_ >= 1) y = dsp::MatchedSection::tick(cell, v, B.meq);   // slope-matched, state increments
                else y = edge ? l.shelf.tick(v, B.shelf) : l.bell.tick(v, B.bell);    // legacy beta.2 arithmetic
                return B.eqGain.v == 0.0 ? v : y;   // d = 0: exact identity, state kept warm
            });
    }

    // ---- common post-static analysis bus
    const double ana[2] = {x[0], x[1]};

    // ---- Group 3: PUMP and COMP/EXPAND in band order
    for (int b = 0; b < kBands; ++b) {
        auto& B = bands_[b];
        const Cfg& cc = B.slot[B.cur].cfg;
        const bool oldDyn = B.xfActive && (B.slot[1 - B.cur].cfg.mode == int(Mode::PUMP) || B.slot[1 - B.cur].cfg.mode == int(Mode::COMP));
        const bool isDyn = cc.mode == int(Mode::PUMP) || cc.mode == int(Mode::COMP) || oldDyn;
        if (!isDyn) continue;
        const bool edgeShelf = bandHasShape(b) && cc.shape == 0;
        const double fc = effFreq(std::exp(B.logF.v));
        // -- gains per lane
        double gDb[2] = {0, 0}, thickMix = 0;
        const bool comp = cc.mode == int(Mode::COMP) || (B.xfActive && B.slot[1 - B.cur].cfg.mode == int(Mode::COMP));
        if (comp) {
            // detection on the common analysis bus with the newest config's selector
            double bp[2] = {0, 0}, wp[2] = {0, 0};
            auto tap = [&](int lane, double v) {
                if (edgeShelf) { const auto o = B.anaOne[lane].tick(v, B.detU); return b == 0 ? o.lo : o.hi; }
                return B.anaTap[lane].tick(v, B.crea);
            };
            int nl = 1;
            if (nc == 1) {
                if (dsp::routeAvailableMono(dsp::Route(cc.route))) { const double tv = tap(0, ana[0]); bp[0] = tv * tv; wp[0] = ana[0] * ana[0]; }
            } else if (cc.route == int(dsp::Route::Stereo)) {
                // Linked stereo: one detector driven by the mean of both lane powers. Both lanes
                // would receive identical inputs, so a single state is exact (lane 1 copies it).
                const double tl = tap(0, ana[0]), tr = tap(1, ana[1]);
                bp[0] = 0.5 * (tl * tl + tr * tr);
                wp[0] = 0.5 * (ana[0] * ana[0] + ana[1] * ana[1]);
                nl = 1;
            } else {
                const auto a = dsp::routeVector(dsp::Route(cc.route));
                const double s = dsp::detectorScale(dsp::Route(cc.route));
                const double v = a.l * ana[0] + a.r * ana[1];
                const double tv = tap(0, v) * s;
                bp[0] = tv * tv; wp[0] = v * v * s * s;
            }
            const double amt = B.compAmt.v;
            const double c = std::max(0.0, -amt), u = std::max(0.0, amt);
            const double eta = smoothS(c / 0.03);
            B.eta = eta;
            for (int l = 0; l < nl; ++l) {
                B.pow[l] += B.alphaE * (bp[l] - B.pow[l]);
                B.pow[l] = flushDenormal(B.pow[l]);
                const double ex = B.expand[l].tick(bp[l], wp[l], u);
                if (c > 0.0) {
                    const double A = dsp::compRequestDb(powToDb(B.pow[l]), c);
                    const double red = B.optic[l].tick(dbToGain(A) - 1.0, opticA_);
                    B.reduction[l] = red;
                    gDb[l] = eta * (-red + B.makeup.v);
                    thickMix = 0.04 * eta * red / (6.0 + red);
                    B.thickMix[l] = thickMix;
                } else {
                    if (amt == 0.0) B.optic[l].reset();   // exact idle: clear residual light
                    B.reduction[l] = 0.0; B.thickMix[l] = 0.0;
                    gDb[l] = ex;
                }
                B.expandDb[l] = ex;
            }
            if (nl == 1) { gDb[1] = gDb[0]; B.thickMix[1] = B.thickMix[0]; }
            meters_.band[b].reductionDb = B.reduction[0];
            meters_.band[b].expandDb = c > 0.0 ? 0.0 : B.expandDb[0];
            meters_.band[b].gainDb = gDb[0];
        }
        double pumpDb = 0.0;
        const bool pump = cc.mode == int(Mode::PUMP) || (B.xfActive && B.slot[1 - B.cur].cfg.mode == int(Mode::PUMP));
        if (pump) pumpDb = pumpGainDb(b);
        applyGroup(b, x, [](const Cfg& c) { return c.mode == int(Mode::PUMP) || c.mode == int(Mode::COMP); },
            [&](Lane& l, int si, int lane, double v) {
                const Cfg& sc = B.slot[si].cfg;
                const double db = sc.mode == int(Mode::PUMP) ? pumpDb : gDb[lane];
                const bool shelfS = bandHasShape(b) && sc.shape == 0;
                if (l.fresh & kDyn) { cellDC(l.dynTap.cell, v); cellDC(l.dynShelf.cell, v); l.fresh &= ~unsigned(kDyn); }
                double y, tapv;
                if (shelfS) {
                    const auto co = dsp::shelfCoef(b == 0 ? dsp::ShelfSide::Low : dsp::ShelfSide::High, fc, R_, std::exp(B.logQ.v), db);
                    y = db == 0.0 ? v : l.dynShelf.tick(v, co);
                    if (db == 0.0) (void)l.dynShelf.tick(v, co);
                    if (l.fresh & kThick) { l.thickOne.z = v; l.fresh &= ~unsigned(kThick); }
                    const auto o = l.thickOne.tick(v, B.onePoleU);
                    tapv = (b == 0 ? o.lo : o.hi) * dbToGain(db);
                } else {
                    const double C = l.dynTap.tick(v, B.crea);
                    const double G = db == 0.0 ? 1.0 : dbToGain(db);
                    y = db == 0.0 ? v : v + (G - 1.0) * C;
                    tapv = G * C;
                }
                // COMP thickness: local valve correction on the gain-controlled tap, own DC state
                const double mix = sc.mode == int(Mode::COMP) ? B.thickMix[lane] : 0.0;
                if (mix > 0.0) {
                    const double xc = dsp::conditionDrive(tapv);
                    y += l.thick.tick(mix * (dsp::valveT(xc, dsp::ValveLaw{}) - xc));
                } else if (l.thick.d != 0.0 || l.thick.ePrev != 0.0) {
                    // Exact idle (D07.2): fade the correction's DC-blocker tail out over ~4 ms,
                    // then clear it, so the centre becomes an exact identity instead of a 4 Hz decay.
                    double d = l.thick.tick(0.0);
                    if (B.compAmt.v == 0.0 || sc.mode != int(Mode::COMP)) { l.thick.d *= 1.0 - aI_; d = l.thick.d; }
                    if (std::fabs(d) < 1e-15 && std::fabs(l.thick.ePrev) < 1e-15) l.thick.reset();
                    else y += d;
                }
                return y;
            });
    }

    // ---- Group 4: CLIP (parallel corrections from the common post-dynamics bus)
    const double bus[2] = {x[0], x[1]};
    // align the main bus by the CLIP stage latency (always, fixed PDC)
    for (int c = 0; c < nc; ++c) {
        auto& ring = alignRing_[c];
        const double old = ring[size_t(alignPos_)];
        ring[size_t(alignPos_)] = x[c];
        x[c] = old;
        auto& mr = monRing_[c];
        double mv = 0;
        if (audKind_ == AuditionKind::Delta) mv = audDelta[c];
        else if (audKind_ == AuditionKind::Solo && audBand_ >= 0) mv = soloSample(audBand_, ana, c);
        const double mold = mr[size_t(alignPos_)];
        mr[size_t(alignPos_)] = mv;
        mon[c] = mold;
    }
    alignPos_ = (alignPos_ + 1) % (dsp::ClipStage::kLatencyR + 1);
    {
        double aCur[kBands] = {};
        bool any = false;
        for (int b = 0; b < kBands; ++b) {
            auto& B = bands_[b];
            const bool clipMode = B.slot[B.cur].cfg.mode == int(Mode::CLIP) || (B.xfActive && B.slot[1 - B.cur].cfg.mode == int(Mode::CLIP));
            const double a = clipMode && B.bypassW < 1.0 ? std::max(0.0, -B.clipAmt.v) : 0.0;
            // delay a and containment by the stage latency so they belong to the tap's time
            B.aNonZero += (a != 0.0) - (B.aRing[size_t(B.ringPos)] != 0.0);
            B.aRing[size_t(B.ringPos)] = a; B.cRing[size_t(B.ringPos)] = B.contain.v;
            B.ringPos = (B.ringPos + 1) % int(B.aRing.size());
            B.aDel = B.aRing[size_t(B.ringPos)]; B.cDel = B.cRing[size_t(B.ringPos)];
            aCur[b] = B.aDel;
            any = any || a > 0.0 || B.aDel > 0.0;
            if (!clipMode) continue;
            const bool allIdle = B.aNonZero == 0;
            if (allIdle) {
                if (!B.clipIdle) { for (int s = 0; s < 2; ++s) clipStage(b, s).reset(); B.clipIdle = true; B.clipEnv = 0.0; }
                continue;
            }
            B.clipIdle = false;
        }
        if (any) {
            // weights from the delayed intensities and interpolated geometry
            const double frac = double(t_ & 127) / 128.0;
            for (int b = 0; b < kBands; ++b) {
                auto& B = bands_[b];
                if (B.clipIdle) { continue; }
                double den = 0;
                for (int j = 0; j < kBands; ++j) {
                    const double wij = j == b ? 1.0 : Wprev_[b][j] + (W_[b][j] - Wprev_[b][j]) * frac;
                    den += aCur[j] * wij;
                }
                const double wgt = B.aDel / std::max(1.0, den);
                const double a = std::max(0.0, -B.clipAmt.v);
                // rev 0: beta.2 absolute ceiling T = 10^((-3-33a)/20) (legacy recall).
                // rev 1 (S2.2): level-relative scale T = sqrt(2e) 10^(-18a/20) from the selected tap's smoothed power,
                //   computed per R tick below once the taps are known; no threshold ever enables or disables CLIP.
                if (a != B.tthKey) { B.tthKey = a; B.tth = soundRev_ >= 1 ? std::pow(10.0, -18.0 * a / 20.0) : std::pow(10.0, (-3.0 - 33.0 * a) / 20.0); }
                double Tth = B.tth;
                bool envDone = false;
                const auto knee = dsp::Knee::fromSoftness(B.softness.v);
                const double bC = B.cDel;
                double contrib[2] = {0, 0};
                const double keep = 1.0 - B.bypassW;
                for (int k = 0; k < 2; ++k) {
                    const int si = k == 0 ? B.cur : 1 - B.cur;
                    if (k == 1 && !B.xfActive) break;
                    Slot& S = B.slot[si];
                    if (S.cfg.mode != int(Mode::CLIP)) continue;
                    const double ws = keep * (B.xfActive ? (k == 0 ? raisedCos(B.xf) : 1.0 - raisedCos(B.xf)) : 1.0);
                    const bool shelfSel = bandHasShape(b) && S.cfg.shape == 0;
                    auto selTap = [&](Lane& l, double v) {
                        if (l.fresh & kClipTap) { cellDC(l.clipTap.cell, v); l.clipOne.z = v; l.fresh &= ~unsigned(kClipTap); }
                        if (shelfSel) { const auto o = l.clipOne.tick(v, B.onePoleU); return b == 0 ? o.lo : o.hi; }
                        return l.clipTap.tick(v, B.crea);
                    };
                    auto contain = [&](Lane& l, double c) {
                        if (shelfSel) { const auto o = l.contOne.tick(c, B.onePoleU); return (1.0 - bC) * c + bC * (b == 0 ? o.lo : o.hi); }
                        return (1.0 - bC) * c + bC * l.contTap.tick(c, B.crea);
                    };
                    // taps for both lanes, one 2-lane stage call, then per-lane containment
                    double tv[2] = {0.0, 0.0}, rv[2];
                    const int route = S.cfg.route;
                    const bool stereoRoute = nc == 2 && route == int(dsp::Route::Stereo);
                    const auto av = dsp::routeVector(dsp::Route(route));
                    const bool active = nc == 1 ? dsp::routeAvailableMono(dsp::Route(route)) : true;
                    if (!active) continue;
                    if (nc == 1) tv[0] = selTap(S.lane[0], bus[0]);
                    else if (stereoRoute) { tv[0] = selTap(S.lane[0], bus[0]); tv[1] = selTap(S.lane[1], bus[1]); }
                    else tv[0] = selTap(S.lane[0], av.l * bus[0] + av.r * bus[1]);
                    if (soundRev_ >= 1) {
                        if (!envDone) {   // newest config's taps drive the shared scale; linked stereo uses max(L^2, R^2)
                            const double p = stereoRoute ? std::max(tv[0] * tv[0], tv[1] * tv[1]) : tv[0] * tv[0];
                            B.clipEnv += B.clipEnvAlpha * (p - B.clipEnv);
                            if (B.clipEnv < 1e-300) B.clipEnv = 0.0;
                            envDone = true;
                        }
                        // hardware-denormal floor only (-300 dB): true silence gives v = 0 and an exact zero residual
                        Tth = std::max(std::sqrt(2.0 * B.clipEnv) * B.tth, 1e-15);
                    }
                    clipStage(b, si).tick(tv, Tth, knee, rv);
                    if (nc == 1) contrib[0] += ws * contain(S.lane[0], rv[0]);
                    else if (stereoRoute) { contrib[0] += ws * contain(S.lane[0], rv[0]); contrib[1] += ws * contain(S.lane[1], rv[1]); }
                    else { const double r = contain(S.lane[0], rv[0]); contrib[0] += ws * av.l * r; contrib[1] += ws * av.r * r; }
                }
                for (int c = 0; c < nc; ++c) {
                    const double v = wgt * contrib[c];
                    x[c] += v;
                    B.clipEnergyAcc += v * v;
                    if (b == audBand_ && audKind_ == AuditionKind::Delta) mon[c] += v;
                }
            }
        }
    }

    // ---- Group 5: line output valve
    if (!diag.linearizeLine)
        for (int c = 0; c < nc; ++c) x[c] = valve_[c].tick(x[c], 0.04);
    io[0] = x[0]; io[1] = nc == 2 ? x[1] : 0.0;
}

// ============================================================================ PUMP gain
double Engine::pumpGainDb(int b) noexcept {
    auto& B = bands_[b];
    const TStamp& s = curStamp_;
    const double qpsR = s.bpm / (60.0 * F_);              // quarters per host sample
    const double q = s.quarters + (curPhase_ ? 0.5 * qpsR : 0.0);
    const double P = dsp::pumpPeriodQuarters(B.rateIdx, B.timingIdx);
    const double Tsec = 60.0 * P / std::max(1e-9, s.bpm);
    // seek / division change -> evaluate both phase laws over a 3 ms (<= 10% T) crossfade
    if (curPhase_ == 0) {
        bool seek = false;
        if (B.havePrevStamp) {
            const double expected = B.prevStampQ + qpsR;
            if (std::fabs(s.quarters - expected) > 0.5 * qpsR + 1e-9) { seek = true; B.pumpSeekDelta = expected - s.quarters; }
        }
        const bool div = P != B.pumpPeriodQ;
        if (seek || div) {
            B.pumpPeriodOld = B.pumpPeriodQ;
            if (!seek) B.pumpSeekDelta = 0.0;
            B.pumpXfLen = std::max(1, int(std::lround(std::min(0.003, 0.1 * Tsec) * R_)));
            B.pumpXfPos = 0;
            B.pumpPeriodQ = P;
        }
    }
    const auto shape = dsp::pumpShape(B.attack.v, B.release.v);
    double E = dsp::pumpEnvelope(dsp::pumpPhase(q, P, B.offsetFrac), shape);
    if (B.pumpXfPos < B.pumpXfLen) {
        const double w = raisedCos(double(B.pumpXfPos) / B.pumpXfLen);
        const double Eo = dsp::pumpEnvelope(dsp::pumpPhase(q + B.pumpSeekDelta, B.pumpPeriodOld, B.offsetFrac), shape);
        E = (1.0 - w) * Eo + w * E;
        ++B.pumpXfPos;
        if (B.pumpXfPos >= B.pumpXfLen) B.pumpSeekDelta = 0.0;
    }
    // stopped without movement -> unity via 5 ms fade
    B.runW += aP_ * ((s.playing ? 1.0 : 0.0) - B.runW);
    if (std::fabs(B.runW - (s.playing ? 1.0 : 0.0)) < 1e-9) B.runW = s.playing ? 1.0 : 0.0;
    const double d = B.pumpDepth.v * E * B.runW;
    B.pumpGainDb = d;
    meters_.band[b].gainDb = d;
    return d;
}

// ============================================================================ audition Solo
double Engine::soloSample(int b, const double* ana, int c) noexcept {
    auto& B = bands_[b];
    const Cfg& cfg = B.slot[B.cur].cfg;
    Lane& l0 = B.slot[B.cur].lane[0];
    Lane& l1 = B.slot[B.cur].lane[1];
    const bool shelfSel = bandHasShape(b) && cfg.shape == 0;
    auto tap = [&](Lane& l, double v) {
        if (l.fresh & kSolo) { cellDC(l.solo.cell, v); l.soloOne.z = v; l.fresh &= ~unsigned(kSolo); }
        if (shelfSel) { const auto o = l.soloOne.tick(v, B.onePoleU); return b == 0 ? o.lo : o.hi; }
        return l.solo.tick(v, B.crea);
    };
    if (channels_ == 1) return dsp::routeAvailableMono(dsp::Route(cfg.route)) ? tap(l0, ana[0]) : 0.0;
    if (cfg.route == int(dsp::Route::Stereo)) return tap(c == 0 ? l0 : l1, ana[c]);
    // projected: compute once on channel 0, cache for channel 1
    const auto a = dsp::routeVector(dsp::Route(cfg.route));
    if (c == 0) soloCache_ = tap(l0, a.l * ana[0] + a.r * ana[1]);
    return (c == 0 ? a.l : a.r) * soloCache_;
}

} // namespace mq5
