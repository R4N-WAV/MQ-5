#include "vst3/mq5_processor.h"

#include <cmath>
#include <algorithm>
#include <cstring>
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/vst/utility/processcontextrequirements.h"
#include "vst3/mq5_ids.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace mq5vst {
static_assert(std::atomic<double>::is_always_lock_free, "lock-free parameter shadow required");

namespace {
// Read/write a whole IBStream into memory (non-RT).
bool readAll(IBStream* s, std::vector<uint8_t>& out) {
    out.clear();
    uint8_t buf[4096]; int32 got = 0;
    while (s->read(buf, sizeof buf, &got) == kResultTrue && got > 0) {
        out.insert(out.end(), buf, buf + got);
        if (out.size() > (1u << 20) + 64) return false;
        if (got < int32(sizeof buf)) break;
    }
    return !out.empty();
}
} // namespace

Processor::Processor() {
    setControllerClass(kControllerUID);
    processContextRequirements.needTempo().needProjectTimeMusic().needTransportState();
    const auto& T = mq5::paramTable();
    for (int i = 0; i < mq5::kParamCount; ++i) shadow_[size_t(i)].store(mq5::toNormalized(T[size_t(i)], T[size_t(i)].def));
}

tresult PLUGIN_API Processor::initialize(FUnknown* context) {
    const tresult r = AudioEffect::initialize(context);
    if (r != kResultOk) return r;
    addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
    return kResultOk;
}
tresult PLUGIN_API Processor::terminate() { liveUnregister(liveId_); return AudioEffect::terminate(); }

// Tell the controller where the live view data is (see vst3/mq5_live.h).
tresult PLUGIN_API Processor::connect(IConnectionPoint* other) {
    const tresult r = AudioEffect::connect(other);
    if (r == kResultTrue) {
        if (IPtr<IMessage> msg = owned(allocateMessage())) {
            msg->setMessageID(kLiveMessage);
            msg->getAttributes()->setInt("id", liveId_);
            sendMessage(msg);
        }
    }
    return r;
}

// The controller announces the sound revision of a sound it loads (A/B toggle, preset, Init, Copy): it is not a
// host parameter, so it travels as a message and is applied at the next block boundary.
tresult PLUGIN_API Processor::notify(IMessage* message) {
    if (message && message->getMessageID() && std::strcmp(message->getMessageID(), kRevMessage) == 0) {
        int64 rev = mq5::kSoundRevisionCurrent;
        if (message->getAttributes() && message->getAttributes()->getInt("rev", rev) == kResultOk)
            rev_.store(int(std::clamp<int64>(rev, 0, mq5::kSoundRevisionCurrent)));
        return kResultOk;
    }
    return AudioEffect::notify(message);
}

// After each block (audio thread): module activity for the editor's live curves.
void Processor::publishLive(int n) noexcept {
    auto& L = *live_;
    const auto& m = engine_.meters();
    for (int b = 0; b < 5; ++b) {
        L.dynDb[size_t(b)].store(float(m.band[size_t(b)].gainDb), std::memory_order_relaxed);
        const double e = engine_.takeClipEnergy(b);   // accumulated at the 2x line rate
        const double rms = n > 0 ? std::sqrt(e / (2.0 * n)) : 0.0;
        L.clipDb[size_t(b)].store(float(-20.0 * std::log10(1.0 + 4.0 * rms)), std::memory_order_relaxed);
        const double pk = engine_.takeDeclipPeak(b);
        L.declipDb[size_t(b)].store(float(20.0 * std::log10(1.0 + 2.0 * pk)), std::memory_order_relaxed);
    }
    L.blocks.fetch_add(1, std::memory_order_relaxed);
}

tresult PLUGIN_API Processor::setBusArrangements(SpeakerArrangement* inputs, int32 numIns, SpeakerArrangement* outputs, int32 numOuts) {
    // Matching mono->mono and stereo->stereo only; reject anything else without altering state.
    if (numIns != 1 || numOuts != 1) return kResultFalse;
    if (inputs[0] != outputs[0]) return kResultFalse;
    if (inputs[0] != SpeakerArr::kMono && inputs[0] != SpeakerArr::kStereo) return kResultFalse;
    return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
}
tresult PLUGIN_API Processor::canProcessSampleSize(int32 s) { return (s == kSample32 || s == kSample64) ? kResultTrue : kResultFalse; }

tresult PLUGIN_API Processor::setupProcessing(ProcessSetup& setup) {
    if (!mq5::supportedRate(setup.sampleRate)) return kResultFalse;   // clear setup failure
    live_->rate.store(setup.sampleRate);
    return AudioEffect::setupProcessing(setup);
}

int Processor::channels() const {
    auto* bus = FCast<AudioBus>(audioInputs.at(0));
    return bus && bus->getArrangement() == SpeakerArr::kMono ? 1 : 2;
}

tresult PLUGIN_API Processor::setActive(TBool state) {
    if (state) {
        mq5::Config c; c.rate = processSetup.sampleRate; c.maxBlock = processSetup.maxSamplesPerBlock; c.channels = channels();
        // apply shadow (state may have been set while inactive)
        for (int i = 0; i < mq5::kParamCount; ++i) engine_.setParamImmediate(mq5::paramTable()[size_t(i)].id, shadow_[size_t(i)].load());
        engine_.setSoundRevision(rev_.load());
        if (!engine_.prepare(c)) return kResultFalse;
        events_.assign(size_t(1) << 16, mq5::ParamEvent{0, 0, 0.0});
        silence_.assign(size_t(std::max(1, c.maxBlock)), 0.0);
        active_ = true;
    } else {
        active_ = false;
    }
    return AudioEffect::setActive(state);
}
tresult PLUGIN_API Processor::setProcessing(TBool state) {
    processing_.store(state != 0);
    if (state && engine_.prepared()) engine_.reset();   // start of a new processing run: aligned, flushed
    return kResultOk;
}

uint32 PLUGIN_API Processor::getLatencySamples() { return engine_.prepared() ? engine_.latency() : uint32(mq5::latencyPlan(processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000).D); }
uint32 PLUGIN_API Processor::getTailSamples() { return engine_.prepared() ? engine_.tail() : kNoTail; }

tresult PLUGIN_API Processor::process(ProcessData& data) {
    if (!engine_.prepared()) return kResultOk;
    // 1) state handoff from setState (wait-free)
    const mq5::SoundSnapshot* snap = nullptr;
    if (pending_.consume(snap)) {
        for (int i = 0; i < mq5::kParamCount; ++i) engine_.setParamImmediate(mq5::paramTable()[size_t(i)].id, snap->norm[size_t(i)]);
        engine_.setAudition(-1, mq5::AuditionKind::None);
    }
    engine_.setSoundRevision(rev_.load(std::memory_order_relaxed));   // no-op unless it changed
    // 2) parameter queues -> events (each queue is offset-ordered; engine links per parameter)
    int nev = 0;
    if (auto* pc = data.inputParameterChanges) {
        const int32 nq = pc->getParameterCount();
        for (int32 q = 0; q < nq; ++q) {
            IParamValueQueue* queue = pc->getParameterData(q);
            if (!queue) continue;
            const ParamID id = queue->getParameterId();
            const int idx = mq5::paramIndex(id);
            const int32 np = queue->getPointCount();
            for (int32 k = 0; k < np && nev < int(events_.size()); ++k) {
                int32 off; ParamValue v;
                if (queue->getPoint(k, off, v) != kResultTrue) continue;
                events_[size_t(nev++)] = {off, id, v};
                if (idx >= 0 && k == np - 1) shadow_[size_t(idx)].store(v, std::memory_order_relaxed);
            }
        }
    }
    // 3) transport
    mq5::Transport tr;
    if (auto* ctx = data.processContext) {
        tr.playing = (ctx->state & ProcessContext::kPlaying) != 0;
        tr.tempoValid = (ctx->state & ProcessContext::kTempoValid) != 0;
        tr.bpm = ctx->tempo;
        tr.positionValid = (ctx->state & ProcessContext::kProjectTimeMusicValid) != 0;
        tr.quarters = ctx->projectTimeMusic;
    }
    // 4) audio
    const int n = data.numSamples;
    const int nc = channels();
    if (n <= 0 || data.numInputs < 1 || data.numOutputs < 1 || !data.inputs || !data.outputs) {
        if (data.symbolicSampleSize == kSample64) engine_.process<double>(nullptr, nullptr, 0, events_.data(), nev, tr);
        else engine_.process<float>(nullptr, nullptr, 0, events_.data(), nev, tr);
        return kResultOk;
    }
    AudioBusBuffers& in = data.inputs[0];
    AudioBusBuffers& out = data.outputs[0];
    if (in.numChannels < nc || out.numChannels < nc) return kResultOk;
    if (data.symbolicSampleSize == kSample64) {
        const double* ip[2] = {in.channelBuffers64[0], nc > 1 ? in.channelBuffers64[1] : nullptr};
        double* op[2] = {out.channelBuffers64[0], nc > 1 ? out.channelBuffers64[1] : nullptr};
        if (!ip[0] || !op[0] || (nc > 1 && (!ip[1] || !op[1]))) return kResultOk;
        const bool view = live_->viewOn.load(std::memory_order_relaxed);
        if (view) live_->pre.write(ip[0], ip[1], n);   // before: in and out may alias
        engine_.process<double>(ip, op, n, events_.data(), nev, tr);
        if (view) live_->post.write(op[0], op[1], n);
    } else {
        const float* ip[2] = {in.channelBuffers32[0], nc > 1 ? in.channelBuffers32[1] : nullptr};
        float* op[2] = {out.channelBuffers32[0], nc > 1 ? out.channelBuffers32[1] : nullptr};
        if (!ip[0] || !op[0] || (nc > 1 && (!ip[1] || !op[1]))) return kResultOk;
        const bool view = live_->viewOn.load(std::memory_order_relaxed);
        if (view) live_->pre.write(ip[0], ip[1], n);   // before: in and out may alias
        engine_.process<float>(ip, op, n, events_.data(), nev, tr);
        if (view) live_->post.write(op[0], op[1], n);
    }
    publishLive(n);
    out.silenceFlags = 0;   // the engine drains its own state; never claim silence
    return kResultOk;
}

tresult PLUGIN_API Processor::setState(IBStream* state) {
    if (!state) return kResultFalse;
    std::vector<uint8_t> blob;
    if (!readAll(state, blob)) return kResultFalse;
    mq5::PluginState ps;
    if (!mq5::deserializeState(blob.data(), blob.size(), ps)) return kResultFalse;   // transactional
    const auto& snd = ps.bank[size_t(ps.activeBank)];
    // Never touch the engine here: the audio thread may be inside process(). The shadow is
    // applied exactly (settled) on the next setActive(true); while processing, the wait-free
    // handoff applies it at the next block boundary with the normal transition behaviour.
    for (int i = 0; i < mq5::kParamCount; ++i) shadow_[size_t(i)].store(snd.norm[size_t(i)]);
    rev_.store(snd.rev);   // pre-0.3.0 states have no revision record -> legacy laws
    pending_.back() = snd;
    pending_.publish();
    return kResultOk;
}

tresult PLUGIN_API Processor::getState(IBStream* state) {
    if (!state) return kResultFalse;
    mq5::PluginState ps = mq5::defaultState();
    for (int i = 0; i < mq5::kParamCount; ++i) ps.bank[0].norm[size_t(i)] = shadow_[size_t(i)].load();
    ps.bank[0].rev = rev_.load();
    ps.bank[1] = ps.bank[0];
    const auto blob = mq5::serializeState(ps, /*includeView=*/false);   // audio state only
    int32 written = 0;
    return state->write(const_cast<uint8_t*>(blob.data()), int32(blob.size()), &written) == kResultTrue && written == int32(blob.size()) ? kResultOk : kResultFalse;
}
} // namespace mq5vst
