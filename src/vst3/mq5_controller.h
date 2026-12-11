#pragma once
#include <memory>
#include "engine/state.h"
#include "vst3/mq5_live.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace mq5vst {
class Controller : public Steinberg::Vst::EditController {
public:
    static Steinberg::FUnknown* createInstance(void*) { return static_cast<Steinberg::Vst::IEditController*>(new Controller); }
    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API getParamStringByValue(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue v, Steinberg::Vst::String128 out) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API getParamValueByString(Steinberg::Vst::ParamID id, Steinberg::Vst::TChar* text, Steinberg::Vst::ParamValue& v) SMTG_OVERRIDE;
    Steinberg::Vst::ParamValue PLUGIN_API normalizedParamToPlain(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue v) SMTG_OVERRIDE;
    Steinberg::Vst::ParamValue PLUGIN_API plainParamToNormalized(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue v) SMTG_OVERRIDE;
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString name) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) SMTG_OVERRIDE;

    /// Live spectrum and module activity from the processor (null until the host connects the two, or if it runs
    /// the processor in another process).
    std::shared_ptr<LiveLink> live;

    // Project-only view state and local A/B snapshots (D10.2). New instances: visible, +-6 dB.
    mq5::PluginState local = mq5::defaultState();
    bool restoredFromProject = false;   // setState() restored a saved project (size migration of old projects)
    /// Tell the processor the sound revision of the sound just loaded into the active bank (A/B, preset, Init).
    void sendRevision(int rev);
};
} // namespace mq5vst
