// MQ-5 engine: logical source-time pipeline (D02, D05-D12 engine side).
//
// Time bases (host samples, t = absolute index of the newest input sample):
//   C0 = t - H                      DECLIP read head, restored input, Input trim
//   C1 = C0 - upDelay               line controls at R (after main interpolation delay)
//   C2 = C1 - 15                    CLIP weights/containment (handled by a 30 R delay of the
//                                   smoothed controls, so they belong to the tap's time)
//   C3 = t - D                      Output, Auto Gain, Bypass
// Parameter targets are written into a ring of complete frames at source time and each
// consumer reads the frame belonging to its own time base.
#include "engine/engine.h"

#include <algorithm>
#include <cstring>
#include "math/transfer.h"

namespace mq5 {
namespace {
enum FreshBit : unsigned { kPass = 1, kEq = 2, kDyn = 4, kClipTap = 8, kCont = 16, kDecl = 32, kSolo = 64, kAna = 128, kThick = 256 };
inline double raisedCos(double p) noexcept { return 0.5 - 0.5 * std::cos(kPi * std::clamp(p, 0.0, 1.0)); }
} // namespace

// ------------------------------------------------------------------ prepare / reset
Engine::Engine() {
    table_ = &paramTable();
    targetNorm_.assign(kParamCount, 0.0);
    for (int i = 0; i < kParamCount; ++i) targetNorm_[size_t(i)] = toNormalized((*table_)[size_t(i)], (*table_)[size_t(i)].def);
}

bool Engine::prepare(const Config& cfg) {
    prepared_ = false;
    if (!supportedRate(cfg.rate) || cfg.maxBlock <= 0 || (cfg.channels != 1 && cfg.channels != 2)) return false;
    F_ = cfg.rate; R_ = 2.0 * F_; channels_ = cfg.channels; maxBlock_ = cfg.maxBlock;
    table_ = &paramTable();
    const auto lp = latencyPlan(F_);
    M_ = lp.M; H_ = lp.H; L0_ = lp.L0; D_ = lp.D;
    upDelayHost_ = (L0_ - 1) / 4;  // interpolator delay (L0-1)/2 at R = (L0-1)/4 host samples

    // Parameters persist across re-preparation (rate change, suspend/resume): defaults only once.
    const bool firstPrepare = targetNorm_.size() != size_t(kParamCount);
    if (firstPrepare) targetNorm_.assign(kParamCount, 0.0);
    isContinuous_.assign(kParamCount, 0);
    for (int i = 0; i < kParamCount; ++i) {
        const auto& p = (*table_)[i];
        isContinuous_[i] = (p.map == MapKind::Linear || p.map == MapKind::Expo || p.map == MapKind::Bipolar) ? 1 : 0;
        if (firstPrepare) targetNorm_[i] = toNormalized(p, p.def);
    }
    frameLen_ = D_ + 8;
    frames_.assign(size_t(frameLen_) * kParamCount, 0.0);
    firstEv_.assign(kParamCount, -1); curEv_.assign(kParamCount, -1); active_.assign(kParamCount, 0);
    rampV0_.assign(kParamCount, 0.0); rampT0_.assign(kParamCount, -1);
    nextSame_.assign(kMaxEvents, -1); evIdx_.assign(kMaxEvents, -1);
    frameVer_.assign(size_t(D_ + 8), 0);

    const auto hMain = dsp::designHalfband(L0_);
    for (int c = 0; c < 2; ++c) {
        up_[c].prepare(hMain); down_[c].prepare(hMain); monDown_[c].prepare(hMain);
        valve_[c].setup(R_);
        alignRing_[c].assign(dsp::ClipStage::kLatencyR + 1, 0.0);
        monRing_[c].assign(dsp::ClipStage::kLatencyR + 1, 0.0);
        declip_[c].prepare(F_);
        rawFifo_[c].assign(size_t(D_), 0.0);
        declipMonFifo_[c].assign(size_t(D_ - H_), 0.0);
        kDry_[c].setup(F_); kWet_[c].setup(F_);
    }
    tap_.assign(size_t(kTapFrames) * 2, 0.0f);
    magP_ = dsp::magneticParams(R_);
    for (int k = 0; k < 128; ++k) wFreq_[size_t(k)] = 10.0 * std::pow(0.475 * F_ / 10.0, k / 127.0);
    opticA_ = dsp::OpticalCell::alphas(R_);
    for (auto& cs : clip_) cs.prepare();
    tRing_.assign(size_t(frameLen_), TStamp{0, 120, 0, 0});

    aG_ = onePoleAlpha(0.005, R_); aFQ_ = onePoleAlpha(0.008, R_); aI_ = onePoleAlpha(0.004, R_);
    aP_ = onePoleAlpha(0.005, R_); aGF_ = onePoleAlpha(0.005, F_); aB_ = onePoleAlpha(0.005, F_);
    xfLenR_ = int(std::lround(0.010 * R_));
    agAlpha_ = onePoleAlpha(0.4, F_);
    agSmoothAlpha_ = onePoleAlpha(1.5, F_);
    agFadeAlpha_ = onePoleAlpha(0.05, F_);
    agTickLen_ = int(std::lround(0.010 * F_));
    prepared_ = true;
    reset();
    return true;
}

void Engine::reset() noexcept {
    if (!prepared_) return;
    t_ = 0;
    for (int c = 0; c < 2; ++c) {
        up_[c].reset(); down_[c].reset(); monDown_[c].reset();
        prevOdd_[c] = monPrevOdd_[c] = 0.0;
        mag_[c].reset(); valve_[c].reset();
        std::fill(alignRing_[c].begin(), alignRing_[c].end(), 0.0);
        std::fill(monRing_[c].begin(), monRing_[c].end(), 0.0);
        declip_[c].reset();
        std::fill(rawFifo_[c].begin(), rawFifo_[c].end(), 0.0);
        std::fill(declipMonFifo_[c].begin(), declipMonFifo_[c].end(), 0.0);
        kDry_[c].reset(); kWet_[c].reset();
    }
    alignPos_ = rawPos_ = declipMonPos_ = 0;
    // Fill frame ring with current targets so every consumer starts from the same state.
    for (int f = 0; f < frameLen_; ++f)
        std::memcpy(&frames_[size_t(f) * kParamCount], targetNorm_.data(), sizeof(double) * kParamCount);
    frameBase_ = 0;
    for (auto& ts : tRing_) ts = {0, 120, 0, 0};
    lastQuarters_ = 0; lastBpm_ = 120; everValid_ = false; haveLast_ = false; runW_ = 1.0;
    lastBlockHostQ_ = 0; haveBlockHost_ = false; blockHost_ = false;
    eDry_ = eWet_ = 0; agSmooth_ = agTarget_ = agApplied_ = 0; agTick_ = 0;
    audBand_ = -1; audKind_ = AuditionKind::None; audW_ = 0.0; audReqBand_ = -1; audReqKind_ = AuditionKind::None;
    W_ = {}; Wprev_ = {}; wTick_ = -1;
    meters_ = {};
    for (auto& cs : clip_) cs.reset();
    std::fill(frameVer_.begin(), frameVer_.end(), 0);
    verCounter_ = 0; immediateDirty_ = false;
    applied0_ = applied1_ = applied3_ = 0;   // frames already applied below (version 0)

    // Settle all controls exactly at current targets (fresh instance / reset).
    const double* fr = targetNorm_.data();
    for (int b = 0; b < kBands; ++b) {
        auto& B = bands_[b];
        B = Band{};
        for (auto& s : B.slot) for (auto& l : s.lane) l.fresh = 0xFFFFFFFFu;
        const Cfg c0 = cfgFromFrame(b, fr);
        B.slot[0].cfg = B.slot[1].cfg = c0;
        B.xfActive = false; B.xf = 1.0; B.cur = 0;
        for (int c = 0; c < 2; ++c) B.expand[c].setup(R_, 1000.0);
    }
    applyFrameToBands(fr, true);
    applyDeclipFrame(fr);
    for (auto& B : bands_) {
        for (Smooth* s : {&B.logF, &B.logQ, &B.eqGain, &B.pumpDepth, &B.compAmt, &B.clipAmt, &B.makeup, &B.softness,
                          &B.contain, &B.attack, &B.release, &B.fLogF, &B.fLogQ, &B.fAmt})
            s->v = s->target;
        B.offsetFrac = B.offsetTarget;
        B.bypassRamp.len = int(std::lround(0.005 * R_));
        B.bypassRamp.jump(B.bypassTarget >= 0.5);
        B.bypassW = B.bypassRamp.value();
        for (int c = 0; c < 2; ++c) B.expand[c].setup(R_, std::exp(B.logF.v));
    }
    const auto& T = *table_;
    inGain_.target = inGain_.v = toPhysical(T[paramIndex(pid::Input)], fr[paramIndex(pid::Input)]);
    outGain_.target = outGain_.v = toPhysical(T[paramIndex(pid::Output)], fr[paramIndex(pid::Output)]);
    bypassW_ = bypassTarget_ = fr[paramIndex(pid::Bypass)] >= 0.5 ? 1.0 : 0.0;
    bypassRamp_.len = audRamp_.len = int(std::lround(0.005 * F_));
    bypassRamp_.jump(bypassTarget_ >= 0.5);
    audRamp_.jump(false);
    autoGainOn_ = fr[paramIndex(pid::AutoGain)] >= 0.5;
}

void Engine::initializeDefaults() noexcept {
    for (int i = 0; i < kParamCount; ++i) targetNorm_[size_t(i)] = toNormalized((*table_)[size_t(i)], (*table_)[size_t(i)].def);
    immediateDirty_ = true;
}

void Engine::setParamImmediate(uint32_t id, double normalized) noexcept {
    const int i = paramIndex(id);
    if (i < 0 || !std::isfinite(normalized)) return;
    targetNorm_[size_t(i)] = clamp01(normalized);
    immediateDirty_ = true;
}
double Engine::paramNormalized(uint32_t id) const noexcept {
    const int i = paramIndex(id);
    return i < 0 ? 0.0 : targetNorm_[size_t(i)];
}

int Engine::readAnalyzerTap(float* dst, int maxFrames) noexcept {
    if (tap_.empty()) return 0;
    const uint32_t r = tapR_.load(std::memory_order_relaxed), w = tapW_.load(std::memory_order_acquire);
    const int avail = int(std::min<uint32_t>(w - r, uint32_t(maxFrames)));
    for (int k = 0; k < avail; ++k) {
        const uint32_t i = (r + uint32_t(k)) & uint32_t(kTapFrames - 1);
        dst[2 * k] = tap_[2 * i]; dst[2 * k + 1] = tap_[2 * i + 1];
    }
    tapR_.store(r + uint32_t(avail), std::memory_order_release);
    return avail;
}

unsigned Engine::tail() const noexcept { return unsigned(D_) + unsigned(std::ceil(5.0 * F_)); }

void Engine::setSoundRevision(int rev) noexcept {
    rev = std::clamp(rev, dsp::kSoundRevLegacy, dsp::kSoundRevCurrent);
    if (rev == soundRev_) return;
    soundRev_ = rev;
    for (auto& B : bands_) { B.keyEq = 1e300; B.tthKey = -1.0; B.settled = false; }   // re-derive coefficients
}

void Engine::markDiscontinuity() noexcept {
    for (auto& d : declip_) d.seam();
}

const double* Engine::frameAt(long long t) const noexcept {
    if (t < 0) t = 0;
    return &frames_[size_t(t % frameLen_) * kParamCount];
}

// ------------------------------------------------------------------ discrete config
Engine::Cfg Engine::cfgFromFrame(int b, const double* fr) const noexcept {
    const auto& T = *table_;
    auto val = [&](uint32_t off) -> int {
        const int i = paramIndex(pid::band(b + 1) + off);
        return i < 0 ? 0 : int(toPhysical(T[i], fr[i]));
    };
    Cfg c;
    c.mode = val(pid::Mode);
    c.shape = bandHasShape(b) ? val(pid::Shape) : 0;
    c.slope = bandHasShape(b) ? val(pid::Slope) : 1;
    c.route = val(pid::Channel);
    return c;
}

void Engine::updateDiscrete(int b, const double* fr) noexcept {
    auto& B = bands_[b];
    const auto& T = *table_;
    const Cfg c = cfgFromFrame(b, fr);
    B.rateIdx = int(toPhysical(T[paramIndex(pid::band(b + 1) + pid::Rate)], fr[paramIndex(pid::band(b + 1) + pid::Rate)]));
    B.timingIdx = int(toPhysical(T[paramIndex(pid::band(b + 1) + pid::Timing)], fr[paramIndex(pid::band(b + 1) + pid::Timing)]));
    const Cfg newest = B.xfActive && B.pendingValid ? B.pending : B.slot[B.cur].cfg;
    if (!(c == newest)) startTransition(b, c);
}

void Engine::startTransition(int b, const Cfg& c) noexcept {
    auto& B = bands_[b];
    if (B.xfActive) { B.pending = c; B.pendingValid = true; return; } // coalesce: newest wins
    const int nxt = 1 - B.cur;
    B.slot[nxt].cfg = c;
    for (auto& l : B.slot[nxt].lane) l.fresh = 0xFFFFFFFFu;
    B.slot[nxt].passKeySlope = -1;
    B.cur = nxt;
    B.xfActive = true; B.xfPos = 0; B.xfLen = xfLenR_; B.xf = 0.0;
}

// ------------------------------------------------------------------ control application
void Engine::applyFrameToBands(const double* fr, bool /*atR*/) noexcept {
    const auto& T = *table_;
    for (int b = 0; b < kBands; ++b) {
        auto& B = bands_[b];
        const uint32_t base = pid::band(b + 1);
        auto phys = [&](uint32_t off) { const int i = paramIndex(base + off); return toPhysical(T[i], fr[i]); };
        updateDiscrete(b, fr);
        const double f = phys(pid::Freq), q = phys(pid::Q);
        B.settled = false;
        B.logF.target = std::log(f); B.logF.alpha = aFQ_; B.logF.snap = 1e-12;
        B.logQ.target = std::log(q); B.logQ.alpha = aFQ_; B.logQ.snap = 1e-12;
        auto set = [](Smooth& s, double tgt, double a, double range, bool center) {
            s.target = tgt; s.alpha = a; s.snap = 1e-12 * range; s.centerLanding = center;
        };
        set(B.eqGain, phys(pid::EqGain), aG_, 18.0, true);
        set(B.pumpDepth, phys(pid::PumpDepth), aP_, 18.0, true);
        set(B.compAmt, phys(pid::CompExpand) / 100.0, aI_, 1.0, true);
        set(B.clipAmt, phys(pid::ClipDeclip) / 100.0, aI_, 1.0, true);
        set(B.makeup, phys(pid::Makeup), aG_, 30.0, false);
        set(B.softness, phys(pid::Softness) / 100.0, aG_, 1.0, false);
        set(B.contain, phys(pid::Containment) / 100.0, aG_, 1.0, false);
        set(B.attack, phys(pid::Attack), aFQ_, 100.0, false);
        set(B.release, phys(pid::Release), aFQ_, 100.0, false);
        B.offsetTarget = phys(pid::Offset) / 100.0;
        B.bypassTarget = phys(pid::BandBypass) >= 0.5 ? 1.0 : 0.0;
    }
}

void Engine::applyDeclipFrame(const double* fr) noexcept {
    const auto& T = *table_;
    for (int b = 0; b < kBands; ++b) {
        auto& B = bands_[b];
        const uint32_t base = pid::band(b + 1);
        auto phys = [&](uint32_t off) { const int i = paramIndex(base + off); return toPhysical(T[i], fr[i]); };
        const int mode = int(phys(pid::Mode));
        const double amt = mode == int(Mode::CLIP) ? std::max(0.0, phys(pid::ClipDeclip) / 100.0) : 0.0;
        const double byp = phys(pid::BandBypass) >= 0.5 ? 0.0 : 1.0;
        B.fAmt.target = amt * byp; B.fAmt.alpha = onePoleAlpha(0.004, F_); B.fAmt.snap = 1e-12; B.fAmt.centerLanding = true;
        B.fLogF.target = std::log(std::min(phys(pid::Freq), 0.475 * F_)); B.fLogF.alpha = onePoleAlpha(0.008, F_); B.fLogF.snap = 1e-12;
        B.fLogQ.target = std::log(phys(pid::Q)); B.fLogQ.alpha = onePoleAlpha(0.008, F_); B.fLogQ.snap = 1e-12;
    }
}

// ------------------------------------------------------------------ geometry for overlap
double Engine::selectorCorner(int b) const noexcept { return effFreq(std::exp(bands_[b].logF.v)); }

void Engine::updateClipWeights() noexcept {
    // W_ij = cosine similarity of 128 log-spaced |C|^2 samples x routing overlap.
    std::array<std::array<double, 128>, kBands> mag{};
    for (int b = 0; b < kBands; ++b) {
        const auto& B = bands_[b];
        const auto& c = B.slot[B.cur].cfg;
        const double fc = selectorCorner(b), q = std::exp(B.logQ.v);
        const bool shelfTap = bandHasShape(b) && c.shape == 0;
        for (int k = 0; k < 128; ++k) {
            const double f = wFreq_[size_t(k)];
            if (shelfTap) {
                const auto H = b == 0 ? xfer::onePoleLow(f, R_, fc) : xfer::onePoleHigh(f, R_, fc);
                mag[b][k] = std::norm(H);
            } else {
                const auto s = xfer::svf(xfer::pAt(f, R_, std::tan(kPi * fc / R_)), 1.0 / q);
                mag[b][k] = std::norm(s.bp / q);
            }
        }
    }
    auto routeOverlap = [&](int ri, int rj) {
        if (channels_ == 1) return 1.0;
        const bool si = ri == int(dsp::Route::Stereo), sj = rj == int(dsp::Route::Stereo);
        if (si && sj) return 1.0;                                  // tr(I I)/sqrt(2*2)
        if (si || sj) return 1.0 / std::sqrt(2.0);                 // tr(I aa^T)/sqrt(2*1)
        const auto a = dsp::routeVector(dsp::Route(ri)), bb = dsp::routeVector(dsp::Route(rj));
        const double d = a.l * bb.l + a.r * bb.r;
        return d * d;
    };
    Wprev_ = W_;
    for (int i = 0; i < kBands; ++i)
        for (int j = 0; j < kBands; ++j) {
            if (i == j) { W_[i][j] = 1.0; continue; }
            double dot = 0, ni = 0, nj = 0;
            for (int k = 0; k < 128; ++k) { dot += mag[i][k] * mag[j][k]; ni += mag[i][k] * mag[i][k]; nj += mag[j][k] * mag[j][k]; }
            const double cs = dot / std::sqrt(std::max(ni * nj, 1e-300));
            W_[i][j] = cs * routeOverlap(bands_[i].slot[bands_[i].cur].cfg.route, bands_[j].slot[bands_[j].cur].cfg.route);
        }
}

// ------------------------------------------------------------------ transport
void Engine::transportAdvance(const Transport& tr, int i) noexcept {
    // S2.1: the PUMP lane is an oscillator on the musical timeline that never waits for audio or for "play".
    // While the host plays (or an offline render advances the position without a playing flag) it follows the host
    // position; when the transport is stopped, or the host gives no position, it free-runs on the sample clock from
    // the last phase at the last valid tempo (startup fallback 120 BPM). Jumps between the two (play, seek,
    // recovered PPQ) are re-anchored by the existing 3 ms two-envelope crossfade in pumpGainDb().
    const double bpm = tr.tempoValid && tr.bpm > 0 ? tr.bpm : (everValid_ ? lastBpm_ : 120.0);
    const double qps = bpm / (60.0 * F_);
    if (i == 0) {
        const bool hostAdvanced = tr.positionValid && haveBlockHost_ && std::fabs(tr.quarters - lastBlockHostQ_) > 1e-9;
        blockHost_ = tr.positionValid && (tr.playing || hostAdvanced);
        if (tr.positionValid) { lastBlockHostQ_ = tr.quarters; haveBlockHost_ = true; }
    }
    double q;
    if (blockHost_) { q = tr.quarters + double(i) * qps; everValid_ = true; }
    else q = haveLast_ ? lastQuarters_ + qps : double(t_) * qps;
    lastQuarters_ = q; lastBpm_ = bpm; haveLast_ = true;
    tRing_[size_t(t_ % frameLen_)] = {q, bpm, (unsigned char)(blockHost_ ? 1 : 0), (unsigned char)1};
}

} // namespace mq5
