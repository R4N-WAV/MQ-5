#pragma once
// mq5_engine: the complete MQ-5 signal graph (D02) without any host, SDK or GUI.
// All allocation happens in prepare(); process() is real-time safe.
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include "dsp/clip_stage.h"
#include "dsp/declip.h"
#include "dsp/dynamics.h"
#include "dsp/eq.h"
#include "dsp/kweight.h"
#include "dsp/pump.h"
#include "dsp/routing.h"
#include "dsp/valve.h"
#include "engine/params.h"

namespace mq5 {

struct Config { double rate{48000}; int maxBlock{4096}; int channels{2}; };

/// Finite raised-cosine ramp between 0 and 1 (exact endpoints, fixed length): B-class and audition fades.
struct Ramp {
    int pos{0}, len{1}; int dir{0};
    double value() const noexcept { return pos <= 0 ? 0.0 : (pos >= len ? 1.0 : 0.5 - 0.5 * std::cos(3.14159265358979323846 * double(pos) / len)); }
    void set(bool on) noexcept { dir = on ? 1 : -1; }
    void jump(bool on) noexcept { pos = on ? len : 0; dir = 0; }
    double tick() noexcept { if (dir > 0 && pos < len) ++pos; else if (dir < 0 && pos > 0) --pos; return value(); }
    bool atZero() const noexcept { return pos == 0; }
    bool atOne() const noexcept { return pos >= len; }
};

struct Transport {
    bool playing{false};
    bool tempoValid{false};
    double bpm{120.0};
    bool positionValid{false};
    double quarters{0.0};      // project musical position at the first sample of the block
};

struct ParamEvent { int offset; uint32_t id; double value; }; // normalized; sorted by offset

enum class Mode : int { EQ = 0, PUMP = 1, COMP = 2, CLIP = 3 };
enum class AuditionKind : int { None = 0, Solo, Delta };

struct BandMeters {
    double gainDb{};          // instantaneous dynamic gain (PUMP/COMP/EXPAND), excludes makeup for COMP
    double reductionDb{};     // COMP gain reduction before makeup
    double expandDb{};        // EXPAND applied gain
    double clipEnergy{};      // mean square of weighted correction (block)
    double declipPeak{};      // peak declip correction this block
    double declipConf{};
    unsigned declipAccepted{};
};
struct Meters {
    double inPeak[2]{}, outPeak[2]{};
    double autoGainDb{};
    std::array<BandMeters, kBands> band{};
    bool pumpSynced{false};
    unsigned nonFiniteInputs{};
    unsigned magneticExcursions{};
};

class Engine {
public:
    Engine();   // allocates parameter targets with defaults (valid before prepare)
    bool prepare(const Config& cfg);
    void reset() noexcept;
    unsigned latency() const noexcept { return unsigned(D_); }
    unsigned tail() const noexcept;
    bool prepared() const noexcept { return prepared_; }

    /// Set a parameter target immediately (non-RT state load / initialize). Normalized value.
    void setParamImmediate(uint32_t id, double normalized) noexcept;
    double paramNormalized(uint32_t id) const noexcept;
    /// Initialize all parameters to defaults (D10), settle smoothers.
    void initializeDefaults() noexcept;

    /// Process n host frames. in/out may alias (in-place). Channels per prepare().
    template <class T>
    void process(const T* const* in, T* const* out, int n, const ParamEvent* ev, int nev, const Transport& tr) noexcept;

    /// Transient audition (never saved or automated). band 0..4, kind None clears.
    void setAudition(int band, AuditionKind kind) noexcept { audReqBand_ = band; audReqKind_ = kind; }
    void markDiscontinuity() noexcept;
    /// Sound revision of the loaded sound (not a parameter): 0 = legacy beta.2 EQ/CLIP laws for recalled old
    /// sessions and presets, dsp::kSoundRevCurrent for new instances and Init. Call between blocks.
    void setSoundRevision(int rev) noexcept;
    int soundRevision() const noexcept { return soundRev_; }

    const Meters& meters() const noexcept { return meters_; }
    /// View activity (audio thread, after process): band b's clip correction energy and declip peak since the last call.
    double takeClipEnergy(int b) noexcept { const double e = bands_[size_t(b)].clipEnergyAcc; bands_[size_t(b)].clipEnergyAcc = 0.0; return e; }
    double takeDeclipPeak(int b) noexcept { const double p = meters_.band[size_t(b)].declipPeak; meters_.band[size_t(b)].declipPeak = 0.0; return p; }

    // ---- Analyzer post tap (D13): wait-free SPSC ring, written only while enabled (view visible).
    // Captures the normal output before temporary audition. Never affects audio (T14).
    void setAnalyzerTap(bool on) noexcept { tapOn_.store(on, std::memory_order_relaxed); }
    /// Consumer (UI worker): copies up to maxFrames interleaved L/R floats; returns frames read.
    int readAnalyzerTap(float* dst, int maxFrames) noexcept;
    unsigned long long analyzerTapWrites() const noexcept { return tapWrites_.load(std::memory_order_relaxed); }
    bool takeAnalyzerGap() noexcept { return tapGap_.exchange(false); }
    double rate() const noexcept { return F_; }

    // Diagnostics for tests (not part of the host API)
    struct Diag { bool linearizeLine{false}; bool coldPassSwitch{false}; } diag;   // coldPassSwitch: beta.2 ablation

private:
    // ---------------------------------------------------------------- types
    struct Cfg { int mode{0}, shape{0}, slope{1}, route{0}; bool operator==(const Cfg&) const = default; };
    struct Lane {                                     // per channel lane, per config slot
        dsp::PassFilter pass;
        dsp::Bell bell; dsp::Shelf shelf;              // static EQ
        dsp::CreativeTap dynTap; dsp::Shelf dynShelf;  // dynamic application
        dsp::DcBlock thick;                            // COMP thickness correction DC state
        dsp::CreativeTap clipTap; dsp::OnePole clipOne;
        dsp::CreativeTap contTap; dsp::OnePole contOne;
        dsp::CreativeTap solo; dsp::OnePole soloOne;   // audition
        dsp::OnePole thickOne;                         // shelf thickness tap
        unsigned fresh{0xFFFFFFFFu};                   // per-element lazy DC init bits
    };
    struct Slot { Cfg cfg; std::array<Lane, 2> lane; dsp::PassCoef pass{}; double passKeyF{-1}, passKeyQ{-1}; int passKeySlope{-1}; };
    struct Smooth {
        double v{}, target{}, alpha{}, snap{}; bool centerLanding{false};
        double tick() noexcept {
            if (v == target) return v;
            v += alpha * (target - v);
            if (std::fabs(target - v) <= snap) v = target;
            if (centerLanding && target == 0.0 && std::fabs(v) <= snap * 1e6) v = 0.0;
            return v;
        }
    };
    struct Band {
        std::array<Slot, 2> slot;
        int cur{0};                 // slot index of newest config
        double xf{1.0};             // weight of slot[cur] (raised cosine progress 0..1)
        int xfPos{0}, xfLen{1};
        bool xfActive{false};
        bool pendingValid{false}; Cfg pending{};
        // continuous controls (smoothed at R)
        Smooth logF, logQ, eqGain, pumpDepth, compAmt, clipAmt, makeup, softness, contain, attack, release;
        double offsetFrac{}, offsetTarget{};
        double bypassW{0.0}, bypassTarget{0.0}; // 1 = bypassed
        Ramp bypassRamp{};
        // F-rate declip controls
        Smooth fLogF, fLogQ, fAmt;
        // detectors (per lane, shared across slots so history stays warm)
        dsp::CreativeTap anaTap[2]; dsp::OnePole anaOne[2];
        double pow[2]{};
        dsp::OpticalCell optic[2];
        dsp::ExpandDetector expand[2];
        double compGainDb[2]{}, reduction[2]{}, expandDb[2]{};
        // pump
        double pumpPhaseOld{}, pumpXf{1.0}; double pumpPeriodQ{1.0}, pumpPeriodOld{1.0}, pumpSeekDelta{};
        int pumpXfPos{0}, pumpXfLen{1};
        // clip weights (current and previous W row)
        double clipWeight{1.0}, declipWeight{1.0};
        double clipEnergyAcc{};
        // cached physical discrete values
        int rateIdx{2}, timingIdx{0};
        // coefficient caches (R)
        double keyF{-1}, keyQ{-1}, keyEq{1e300};
        dsp::CreativeCoef crea{}; dsp::BellCoef bell{}; dsp::ShelfCoef shelf{}; double onePoleU{}, detU{};
        dsp::MatchedCoef meq{};      // rev >= 1 conventional bell/shelf descriptor (slope-matched, D3.3)
        double clipEnv{};            // rev >= 1 CLIP level-relative scale: smoothed tap power (S2.2)
        double clipEnvAlpha{};
        double alphaE{};
        // F-rate caches
        double keyFF{-1}, keyQF{-1}; dsp::CreativeCoef creaF{}; double onePoleUF{};
        // delayed clip controls (30 R) so weights/containment follow the tap's time
        std::array<double, dsp::ClipStage::kLatencyR + 1> aRing{}, cRing{}; int ringPos{};
        double aDel{}, cDel{};
        int aNonZero{};                 // count of nonzero entries in aRing (exact idle test)
        double tthKey{-1}, tth{1};      // cached clip threshold for the current amount
        double wKeyF{-1}, wKeyQ{-1}; int wKeyCfg{-1};   // overlap geometry key
        bool clipIdle{true};
        double runW{1.0};
        double prevStampQ{}; bool havePrevStamp{false};
        double pumpGainDb{};
        double thickMix[2]{};
        double eta{};
        dsp::CreativeTap dTap[2]; dsp::OnePole dOne[2];   // DECLIP residual selector at F (band level)
        bool settled{false};   // all R-rate smoothers at target: their ticks are exact no-ops
        // D3.6 continuously warm pass bank (edge bands in pass shape): all four orders on the current route, so a
        // slope change starts the incoming slot from fully warmed state instead of a DC-primed cold state.
        struct PassBank { dsp::OnePole p1; dsp::Cell s12, s18, s24a, s24b; };
        std::array<PassBank, 2> pb{};
        std::array<dsp::PassCoef, 4> pbc{};
        double pbKeyF{-1}, pbKeyQ{-1}; int pbRoute{-1}; bool pbWarm{false};
    };

    // ---------------------------------------------------------------- helpers
    void computeLatency();
    const double* frameAt(long long t) const noexcept;
    void applyFrameToBands(const double* fr, bool atR) noexcept;
    void applyDeclipFrame(const double* fr) noexcept;
    void updateDiscrete(int b, const double* fr) noexcept;
    Cfg cfgFromFrame(int b, const double* fr) const noexcept;
    void startTransition(int b, const Cfg& c) noexcept;
    void processHostSample(const double in[2], double out[2]) noexcept;
    void lineTick(double io[2], double mon[2]) noexcept;
    double pumpGainDb(int b) noexcept;
    double soloSample(int b, const double* ana, int c) noexcept;
    void transportAdvance(const Transport& tr, int i) noexcept;
    void updateClipWeights() noexcept;
    double selectorCorner(int b) const noexcept;
    double effFreq(double f) const noexcept { return std::min(f, 0.475 * F_); }

    // ---------------------------------------------------------------- state
    bool prepared_{false};
    int soundRev_{dsp::kSoundRevCurrent};
    double F_{48000}, R_{96000};
    int channels_{2}, maxBlock_{4096};
    int M_{}, H_{}, L0_{}, D_{}, upDelayHost_{};
    std::array<ParamInfo, kParamCount> const* table_{};
    std::vector<double> targetNorm_;               // latest target (host side, current source time)
    std::vector<double> frames_; int frameLen_{}; long long frameBase_{};
    // per-block event scratch (preallocated)
    std::vector<int> firstEv_, curEv_, nextSame_, evIdx_, active_;
    std::vector<double> rampV0_; std::vector<int> rampT0_;
    std::vector<long long> frameVer_;                       // change version of each frame
    long long verCounter_{0}; bool immediateDirty_{true};
    long long applied0_{-1}, applied1_{-1}, applied3_{-1};  // last frame version applied per consumer
    static constexpr int kMaxEvents = 1 << 16;
    std::vector<unsigned char> isContinuous_;
    long long t_{};                                // absolute source sample index of next input

    std::array<Band, kBands> bands_{};               // heap-free: resettable without allocation
    std::array<dsp::ClipStageN<2>, kBands * 2> clip_{};   // [band][slot], both lanes, prepared once
    dsp::ClipStageN<2>& clipStage(int b, int s) noexcept { return clip_[size_t(b * 2 + s)]; }
    // line
    dsp::Upsampler2 up_[2]; dsp::Downsampler2 down_[2], monDown_[2];
    double prevOdd_[2]{}, monPrevOdd_[2]{};
    dsp::Magnetic mag_[2]; dsp::MagneticParams magP_{};
    dsp::Valve valve_[2];
    std::vector<double> alignRing_[2], monRing_[2]; int alignPos_{};
    dsp::DeclipChannel declip_[2];
    std::vector<double> rawFifo_[2]; int rawPos_{};
    std::vector<double> declipMonFifo_[2]; int declipMonPos_{};
    // F-rate smoothers
    Smooth inGain_, outGain_;
    double bypassW_{0.0};
    Ramp bypassRamp_{}, audRamp_{};
    // auto gain
    dsp::KWeight kDry_[2], kWet_[2];
    double eDry_{}, eWet_{}, agAlpha_{}, agSmooth_{}, agSmoothAlpha_{}, agTarget_{}, agApplied_{0.0}, agFadeAlpha_{};
    long long agTick_{}; int agTickLen_{1};
    bool autoGainOn_{false};
    // audition
    int audReqBand_{-1}; AuditionKind audReqKind_{AuditionKind::None};
    int audBand_{-1}; AuditionKind audKind_{AuditionKind::None};
    double audW_{0.0};
    // transport ring (per host sample)
    struct TStamp { double quarters, bpm; unsigned char valid, playing; };
    std::vector<TStamp> tRing_;
    TStamp curStamp_{0, 120, 0, 1}; int curPhase_{0};
    double soloCache_{};
    double bypassTarget_{0.0};
    dsp::OpticalCell::Alphas opticA_{};
    double lastQuarters_{0.0}, lastBpm_{120.0}; bool everValid_{false}, haveLast_{false};
    double lastBlockHostQ_{0.0}; bool haveBlockHost_{false}, blockHost_{false};
    double runW_{0.0};
    // clip overlap weights
    std::array<double, kBands> clipA_{}, declipA_{};
    std::array<std::array<double, kBands>, kBands> W_{}, Wprev_{};
    long long wTick_{-1}; int wInterp_{128};
    std::array<double, 128> wFreq_{};   // log-spaced overlap grid (precomputed)
    bool wDirty_{true};
    // control alphas
    double aG_{}, aFQ_{}, aI_{}, aP_{}, aGF_{}, aB_{};
    int xfLenR_{}, pumpXfMax_{};
    Meters meters_{};
    bool linearizedPrev_{false};
    static constexpr int kTapFrames = 1 << 15;
    std::vector<float> tap_;                       // kTapFrames * 2, allocated in prepare
    std::atomic<uint32_t> tapW_{0}, tapR_{0};
    std::atomic<bool> tapOn_{false}, tapGap_{false};
    std::atomic<unsigned long long> tapWrites_{0};
    static_assert(std::atomic<uint32_t>::is_always_lock_free, "lock-free cursor required");
    template <class T> friend struct EngineProcessHelper;
};

} // namespace mq5
