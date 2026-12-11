#pragma once
#include <array>
#include <atomic>
#include <vector>
#include "engine/engine.h"
#include "engine/state.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "vst3/mq5_live.h"
#include "vst3/triple_buffer.h"

namespace mq5vst {
class Processor : public Steinberg::Vst::AudioEffect {
public:
    Processor();
    static Steinberg::FUnknown* createInstance(void*) { return static_cast<Steinberg::Vst::IAudioProcessor*>(new Processor); }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API terminate() SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setBusArrangements(Steinberg::Vst::SpeakerArrangement* inputs, Steinberg::int32 numIns,
                                                     Steinberg::Vst::SpeakerArrangement* outputs, Steinberg::int32 numOuts) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API canProcessSampleSize(Steinberg::int32 symbolicSampleSize) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setupProcessing(Steinberg::Vst::ProcessSetup& setup) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setProcessing(Steinberg::TBool state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) SMTG_OVERRIDE;
    Steinberg::uint32 PLUGIN_API getLatencySamples() SMTG_OVERRIDE;
    Steinberg::uint32 PLUGIN_API getTailSamples() SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API connect(Steinberg::Vst::IConnectionPoint* other) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) SMTG_OVERRIDE;

private:
    int channels() const;
    mq5::Engine engine_;
    std::vector<mq5::ParamEvent> events_;
    std::array<std::atomic<double>, mq5::kParamCount> shadow_{};   // latest values for getState (any thread)
    TripleBuffer<mq5::SoundSnapshot> pending_;
    std::atomic<bool> processing_{false};
    std::atomic<int> rev_{mq5::kSoundRevisionCurrent};   // sound revision of the active sound (EQ/CLIP laws)
    std::vector<double> silence_;
    bool active_{false};
    void publishLive(int n) noexcept;
    std::shared_ptr<LiveLink> live_ = std::make_shared<LiveLink>();
    int64_t liveId_ = liveRegister(live_);
};
} // namespace mq5vst
