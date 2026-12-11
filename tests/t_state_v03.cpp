// 0.3.0 S6/D3.7 compatibility: sound revision per bank, beta.2 projects and presets recall the legacy laws,
// editor size persists, Init is the first factory preset.
#include "mq5_test.h"
#include "harness/harness.h"
#include "engine/state.h"
#include <string>

using namespace mq5;
using namespace mq5lab;

namespace {
std::vector<uint8_t> fixture(const char* name) {
    std::vector<uint8_t> b;
    const std::string p = std::string(MQ5_SOURCE_DIR) + "/lab/fixtures/" + name;
    CHECK(readFile(p, b) && !b.empty());
    return b;
}
} // namespace

MQ5_TEST("ST6", "a real beta.2 project state loads both banks with the legacy (rev 0) laws; its view scale is kept for migration") {
    const auto b = fixture("beta2_project_state.mq5s");
    PluginState s; std::string err; std::vector<std::string> mig;
    CHECK(deserializeState(b.data(), b.size(), s, &err, &mig));
    CHECK(s.bank[0].rev == 0 && s.bank[1].rev == 0);
    CHECK(s.activeBank == 1);
    CHECK_NEAR(s.view.scale, 1.4, 1e-12);
    CHECK(s.view.width == 0 && s.view.height == 0);
    const int gi = paramIndex(pid::band(2) + pid::EqGain);
    CHECK_NEAR(toPhysical(paramTable()[size_t(gi)], s.bank[0].norm[size_t(gi)]), -18.0, 1e-9);
    // round trip in 0.3.0 keeps rev 0 explicitly (an old mix stays old after a save in the new version)
    const auto b2 = serializeState(s, true);
    PluginState t; CHECK(deserializeState(b2.data(), b2.size(), t));
    CHECK(t == s);
}

MQ5_TEST("ST6", "new state: rev 1 per bank, mixed-revision A/B and editor size round trip; beta.2 user preset recalls rev 0") {
    PluginState s = defaultState();
    CHECK(s.bank[0].rev == kSoundRevisionCurrent && s.bank[1].rev == kSoundRevisionCurrent);
    s.bank[0].rev = 0; s.view.width = 1388; s.view.height = 802;
    const auto b = serializeState(s, true);
    PluginState t; CHECK(deserializeState(b.data(), b.size(), t));
    CHECK(t.bank[0].rev == 0 && t.bank[1].rev == 1 && t.view.width == 1388 && t.view.height == 802);
    const auto pb = fixture("beta2_user_preset.mq5p");
    Preset p; CHECK(deserializePreset(pb.data(), pb.size(), p));
    CHECK(p.sound.rev == 0);
    CHECK(factoryPresets().front().name == "Init" && factoryPresets().front().sound.rev == kSoundRevisionCurrent);
    Preset q = factoryPresets()[1]; const auto qb = serializePreset(q); Preset r; CHECK(deserializePreset(qb.data(), qb.size(), r));
    CHECK(r.sound.rev == kSoundRevisionCurrent && r.sound == q.sound);
}

MQ5_TEST("ST6", "engine: the beta.2 project's bank A renders identically to the frozen beta.2 law at rev 0 and changes at rev 1") {
    const auto b = fixture("beta2_project_state.mq5s");
    PluginState s; CHECK(deserializeState(b.data(), b.size(), s));
    const double F = 48000; const Buf in = sine(F, 100.0, 0.25, 48000);
    auto render = [&](int rev) {
        auto e = makeEngine(F); e->diag.linearizeLine = true; e->setSoundRevision(rev);
        for (int i = 0; i < kParamCount; ++i) e->setParamImmediate(paramTable()[size_t(i)].id, s.bank[0].norm[size_t(i)]);
        e->setParamImmediate(pid::band(1) + pid::ClipDeclip, 0.5);   // isolate the EQ for this check
        e->reset(); return run(*e, in, {}, {512});
    };
    const auto y0 = render(0), y1 = render(1);
    const double g0 = 20 * std::log10(rms(y0[0], 24000, 48000) / rms(in[0], 24000, 48000));
    const double g1 = 20 * std::log10(rms(y1[0], 24000, 48000) / rms(in[0], 24000, 48000));
    mq5test::note("100 Hz through the saved -18 dB/200 Hz/Q .7 cut: rev0 %.2f dB (beta.2 render -6.95), rev1 %.2f dB", g0, g1);
    CHECK_NEAR(g0, -6.95, 0.1);
    CHECK_NEAR(g1, -10.93, 0.1);
}
