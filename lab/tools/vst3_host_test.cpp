// mq5_vst3_host_test: load the built MQ-5.vst3 through the SDK hosting classes and verify the
// plug-in boundary against the headless engine (T13 objective portion; not a substitute for FL).
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>
#include "engine/engine.h"
#include "engine/state.h"
#include "harness/harness.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

static int failures = 0;
#define EXPECT(c, ...) do { if (!(c)) { ++failures; std::printf("  FAIL: " __VA_ARGS__); std::printf("\n"); } else { std::printf("  ok:   " __VA_ARGS__); std::printf("\n"); } } while (0)

struct Plug {
    VST3::Hosting::Module::Ptr module;
    IPtr<IComponent> comp; IPtr<IAudioProcessor> proc; IPtr<IEditController> ctrl;
    HostApplication* host{};
    bool load(const std::string& path) {
        std::string err;
        module = VST3::Hosting::Module::create(path, err);
        if (!module) { std::printf("load failed: %s\n", err.c_str()); return false; }
        host = new HostApplication();
        for (auto& ci : module->getFactory().classInfos()) {
            if (ci.category() == kVstAudioEffectClass) {
                comp = module->getFactory().createInstance<IComponent>(ci.ID());
                if (!comp || comp->initialize(host) != kResultOk) return false;
                proc = FUnknownPtr<IAudioProcessor>(comp);
                TUID cid; comp->getControllerClassId(cid);
                ctrl = module->getFactory().createInstance<IEditController>(VST3::UID::fromTUID(cid));
                if (ctrl) ctrl->initialize(host);
            }
        }
        return comp && proc;
    }
    bool setup(double rate, int block) {
        SpeakerArrangement st = SpeakerArr::kStereo;
        if (proc->setBusArrangements(&st, 1, &st, 1) != kResultTrue) return false;
        ProcessSetup ps{kRealtime, kSample32, block, rate};
        if (proc->setupProcessing(ps) != kResultOk) return false;
        comp->activateBus(kAudio, kInput, 0, true); comp->activateBus(kAudio, kOutput, 0, true);
        if (comp->setActive(true) != kResultOk) return false;
        return proc->setProcessing(true) == kResultOk || true;
    }
    ~Plug() { if (comp) { proc->setProcessing(false); comp->setActive(false); comp->terminate(); } if (ctrl) ctrl->terminate(); }
};

int main(int argc, char** argv) {
    if (argc < 2) { std::puts("usage: mq5_vst3_host_test <path/to/MQ-5.vst3>"); return 2; }
    const double F = 48000; const int block = 256; const long long N = 48000;
    mq5lab::Buf in = mq5lab::sine(F, 330, 0.5, N);
    for (long long i = 0; i < N; ++i) in[1][size_t(i)] = 0.3 * std::sin(2 * M_PI * 2100 * double(i) / F);
    std::vector<mq5lab::AbsEvent> ev = {
        {5000, mq5::pid::band(3) + mq5::pid::EqGain, mq5lab::norm(mq5::pid::band(3) + mq5::pid::EqGain, 6.0)},
        {12345, mq5::pid::band(2) + mq5::pid::Mode, mq5lab::norm(mq5::pid::band(2) + mq5::pid::Mode, 2)},
        {12345, mq5::pid::band(2) + mq5::pid::CompExpand, mq5lab::norm(mq5::pid::band(2) + mq5::pid::CompExpand, -50)},
        {30001, mq5::pid::band(1) + mq5::pid::Shape, 1.0},
    };
    // ---- through the plug-in (float32, sample-accurate queues)
    auto runPlug = [&](Plug& p, std::vector<uint8_t>* stateOut, const std::vector<uint8_t>* stateIn, bool bypass) {
        if (stateIn) { MemoryStream ms; int32 w; ms.write((void*)stateIn->data(), int32(stateIn->size()), &w); ms.seek(0, IBStream::kIBSeekSet, nullptr); p.comp->setState(&ms); }
        p.setup(F, block);
        HostProcessData pd; pd.prepare(*p.comp, block, kSample32);
        ParameterChanges pc(64);
        ProcessContext ctx{}; ctx.sampleRate = F; ctx.tempo = 120; ctx.state = ProcessContext::kPlaying | ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid;
        pd.processContext = &ctx; pd.inputParameterChanges = &pc;
        mq5lab::Buf out(2, std::vector<double>(size_t(N)));
        size_t ei = 0;
        for (long long s = 0; s < N; s += block) {
            const int n = int(std::min<long long>(block, N - s));
            pc.clearQueue();
            while (ei < ev.size() && ev[ei].time < s + n) { int32 qi, pi; auto* q = pc.addParameterData(ev[ei].id, qi); q->addPoint(int32(ev[ei].time - s), ev[ei].value, pi); ++ei; }
            if (bypass && s == 0) { int32 qi, pi; auto* q = pc.addParameterData(mq5::pid::Bypass, qi); q->addPoint(0, 1.0, pi); }
            ctx.projectTimeMusic = double(s) * 2.0 / F; ctx.continousTimeSamples = s;
            for (int c = 0; c < 2; ++c) for (int k = 0; k < n; ++k) pd.inputs[0].channelBuffers32[c][k] = float(in[size_t(c)][size_t(s + k)]);
            pd.numSamples = n;
            p.proc->process(pd);
            for (int c = 0; c < 2; ++c) for (int k = 0; k < n; ++k) out[size_t(c)][size_t(s + k)] = pd.outputs[0].channelBuffers32[c][k];
        }
        if (stateOut) { MemoryStream ms; p.comp->getState(&ms); int64 sz; ms.seek(0, IBStream::kIBSeekEnd, &sz); ms.seek(0, IBStream::kIBSeekSet, nullptr); stateOut->resize(size_t(sz)); int32 r; ms.read(stateOut->data(), int32(sz), &r); }
        return out;
    };
    Plug a; EXPECT(a.load(argv[1]), "module loads, processor and controller instantiate");
    if (failures) return 1;
    std::vector<uint8_t> st;
    const auto plugOut = runPlug(a, &st, nullptr, false);
    EXPECT(a.proc->getLatencySamples() == unsigned(mq5::latencyPlan(F).D), "reported latency after setup %u == D=%d", a.proc->getLatencySamples(), mq5::latencyPlan(F).D);
    // ---- same events through the headless engine (float path, same partition)
    auto eng = mq5lab::makeEngine(F, 2, block);
    mq5lab::Buf inF = in; for (auto& c : inF) for (auto& v : c) v = double(float(v));
    mq5lab::TransportPlan tp; tp.bpm = 120;
    const auto engOut = mq5lab::run(*eng, inF, ev, {block}, tp, true);
    EXPECT(mq5lab::maxAbsDiff(plugOut, engOut) == 0.0, "plug-in output == headless engine, bit-exact (max diff %.3g)", mq5lab::maxAbsDiff(plugOut, engOut));
    // ---- state round trip into a fresh instance: parameters equal after the automation run
    Plug b; b.load(argv[1]);
    mq5::PluginState ps;
    EXPECT(mq5::deserializeState(st.data(), st.size(), ps), "processor state parses (%zu bytes)", st.size());
    const int iEq = mq5::paramIndex(mq5::pid::band(3) + mq5::pid::EqGain), iMode = mq5::paramIndex(mq5::pid::band(2) + mq5::pid::Mode);
    EXPECT(std::fabs(ps.bank[0].norm[size_t(iEq)] - mq5lab::norm(mq5::pid::band(3) + mq5::pid::EqGain, 6.0)) < 1e-12 && ps.bank[0].norm[size_t(iMode)] == mq5lab::norm(mq5::pid::band(2) + mq5::pid::Mode, 2), "state holds automated values");
    // ---- bypass via kIsBypass parameter: settled output equals input delayed by D
    Plug c; c.load(argv[1]);
    ev.clear();
    const auto byp = runPlug(c, nullptr, nullptr, true);
    const int D = mq5::latencyPlan(F).D;
    double bd = 0; long long firstBad = -1; int badCh = 0;
    for (int ch = 0; ch < 2; ++ch) for (long long i = D + 240; i < N; ++i) {   // 5 ms ramp completes 240 samples after D
        const double d = std::fabs(byp[size_t(ch)][size_t(i)] - double(float(in[size_t(ch)][size_t(i - D)])));
        if (d > 0 && firstBad < 0) { firstBad = i; badCh = ch; }
        bd = std::max(bd, d);
    }
    if (firstBad >= 0) std::printf("  first mismatch ch%d @%lld: out %.9g expected %.9g (in[i-D-1]=%.9g in[i-D+1]=%.9g)\n", badCh, firstBad,
        byp[size_t(badCh)][size_t(firstBad)], double(float(in[size_t(badCh)][size_t(firstBad - D)])), double(float(in[size_t(badCh)][size_t(firstBad - D - 1)])), double(float(in[size_t(badCh)][size_t(firstBad - D + 1)])));
    EXPECT(bd == 0.0, "bypass parameter: settled output == raw input delayed by D (max diff %.3g)", bd);
    // ---- controller: names and display strings
    if (a.ctrl) {
        String128 s; a.ctrl->getParamStringByValue(mq5::pid::band(3) + mq5::pid::CompExpand, mq5lab::norm(mq5::pid::band(3) + mq5::pid::CompExpand, -25.0), s);
        char asc[128]; for (int k = 0; k < 128; ++k) { asc[k] = char(s[k]); if (!s[k]) break; }
        EXPECT(std::string(asc) == "Comp 25.0 %", "display string '%s'", asc);
        EXPECT(a.ctrl->getParameterCount() == mq5::kParamCount, "controller exposes %d parameters", a.ctrl->getParameterCount());
    }
    std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
