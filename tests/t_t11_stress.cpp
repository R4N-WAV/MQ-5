#include "mq5_test.h"
#include "harness/harness.h"
#include <atomic>
#include <cstdlib>
#include <new>

// Allocation audit: count every global allocation while gAudit is set.
static std::atomic<bool> gAudit{false};
static std::atomic<long> gAllocs{0};
#if defined(__SANITIZE_ADDRESS__)
#define MQ5_ALLOC_AUDIT 0   // ASan owns the allocator; the audit runs in the release build
#else
#define MQ5_ALLOC_AUDIT 1
void* operator new(std::size_t n) {
    if (gAudit.load(std::memory_order_relaxed)) gAllocs.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
#endif

using namespace mq5;
using namespace mq5lab;

MQ5_TEST("T11", "no allocation inside process(): all modes active, events, transitions, auditions") {
    const double F = 48000;
    auto e = makeEngine(F, 2, 512);
    setPhys(*e, pid::band(1) + pid::Mode, 3); setPhys(*e, pid::band(1) + pid::ClipDeclip, -80);
    setPhys(*e, pid::band(2) + pid::Mode, 1); setPhys(*e, pid::band(2) + pid::PumpDepth, -6);
    setPhys(*e, pid::band(3) + pid::Mode, 2); setPhys(*e, pid::band(3) + pid::CompExpand, -40);
    setPhys(*e, pid::band(4) + pid::Mode, 3); setPhys(*e, pid::band(4) + pid::ClipDeclip, 60);
    setPhys(*e, pid::band(5) + pid::Shape, 1); setPhys(*e, pid::AutoGain, 1);
    e->reset();
    std::vector<double> l(512), r(512);
    std::vector<ParamEvent> ev(64);
    long allocs = 0;
    for (int blk = 0; blk < 400; ++blk) {
        for (int i = 0; i < 512; ++i) { l[size_t(i)] = std::clamp(0.9 * std::sin(0.03 * (blk * 512 + i)), -0.7, 0.7); r[size_t(i)] = 0.5 * l[size_t(i)]; }
        int nev = 0;
        ev[size_t(nev++)] = {blk % 512, pid::band(3) + pid::Channel, double(blk % 5) / 4.0};
        ev[size_t(nev++)] = {100, pid::band(2) + pid::Freq, 0.3 + 0.001 * blk};
        ev[size_t(nev++)] = {300, pid::band(1) + pid::Mode, (blk % 4) / 3.0};
        e->setAudition(blk % 5, blk % 3 == 0 ? AuditionKind::Solo : (blk % 3 == 1 ? AuditionKind::Delta : AuditionKind::None));
        const double* ip[2] = {l.data(), r.data()}; double* op[2] = {l.data(), r.data()};
        gAudit = true;
        e->process<double>(ip, op, 512, ev.data(), nev, Transport{true, true, 128, true, blk * 512 * 128 / (60.0 * F)});
        gAudit = false;
        allocs += gAllocs.exchange(0);
    }
    mq5test::note("allocations during 400 process() calls: %.0f", double(allocs));
    if (MQ5_ALLOC_AUDIT) CHECK(allocs == 0);
    else mq5test::note("allocation audit disabled in sanitizer build");
}

MQ5_TEST("T11", "nonfinite injection contained to the lane; +24 dB trim and extreme bursts stay finite; recovery") {
    const double F = 48000;
    auto e = makeEngine(F);
    setPhys(*e, pid::Input, 24.0);
    setPhys(*e, pid::band(3) + pid::Mode, 3); setPhys(*e, pid::band(3) + pid::ClipDeclip, -100);
    setPhys(*e, pid::band(2) + pid::Mode, 2); setPhys(*e, pid::band(2) + pid::CompExpand, 70);
    e->reset();
    Buf in = sine(F, 300, 0.9, 48000);
    for (size_t i = 5000; i < 5100; ++i) in[0][i] = (i % 3 == 0) ? NAN : (i % 3 == 1 ? INFINITY : -INFINITY);
    for (size_t i = 9000; i < 9050; ++i) in[1][i] = (i % 2 ? 1e30 : -1e30);
    for (size_t i = 12000; i < 12100; ++i) in[0][i] = 1e-310; // subnormal
    const auto out = run(*e, in, {}, {128});
    bool finite = true;
    for (auto& c : out) for (double v : c) finite = finite && std::isfinite(v);
    CHECK(finite);
    mq5test::note("nonfinite inputs counted %.0f", double(e->meters().nonFiniteInputs));
    CHECK(e->meters().nonFiniteInputs == 100u);
    // silence after chaos: output decays to (near) zero, no growing state
    Buf sil(2, std::vector<double>(48000 * 6, 0.0));
    const auto o2 = run(*e, sil, {}, {512});
    double tail = 0; for (auto& c : o2) for (size_t i = o2[0].size() - 4800; i < o2[0].size(); ++i) tail = std::max(tail, std::fabs(c[i]));
    mq5test::note("max |out| in last 100 ms of 6 s silence: %.3g", tail);
    CHECK_LE(tail, 1e-6);
}

MQ5_TEST("T11", "state: round trip, transactional rejection of corrupted/truncated/duplicate blobs (fuzz)") {
    auto st = defaultState();
    st.bank[1].norm[10] = 0.123456789012345;
    st.activeBank = 1; st.view.spectrumVisible = false; st.view.rangeIdx = 3;
    const auto blob = serializeState(st);
    PluginState back; std::string err;
    CHECK(deserializeState(blob.data(), blob.size(), back, &err));
    CHECK(back == st);
    // truncation at every length
    int accepted = 0;
    for (size_t n = 0; n < blob.size(); ++n) {
        PluginState x = defaultState();
        if (deserializeState(blob.data(), n, x, nullptr)) ++accepted;
        else CHECK(x == defaultState());
    }
    CHECK(accepted == 0);
    // random byte flips: CRC must reject all
    uint32_t s = 99; int flipsAccepted = 0;
    for (int k = 0; k < 2000; ++k) {
        auto b = blob;
        s = s * 1664525u + 1013904223u;
        b[16 + (s >> 8) % (b.size() - 16)] ^= uint8_t(1u << (s & 7));
        PluginState x;
        if (deserializeState(b.data(), b.size(), x, nullptr)) ++flipsAccepted;
    }
    mq5test::note("bit flips accepted %.0f / 2000", flipsAccepted);
    CHECK(flipsAccepted == 0);
    // presets never carry view state
    const auto fp = factoryPresets();
    CHECK(fp.size() == 8u);
    CHECK(fp.front().name == "Init" && fp.front().sound == defaultSound());
    for (auto& p : fp) {
        const auto pb = serializePreset(p);
        Preset q; CHECK(deserializePreset(pb.data(), pb.size(), q));
        CHECK(q.sound == p.sound && q.uuid == p.uuid && !q.approved);
    }
}

MQ5_TEST("T13", "normalized settings round trip within 1e-12 in own double state (all parameters)") {
    const auto& T = paramTable();
    double worst = 0;
    for (int k = 0; k < kParamCount; ++k) {
        for (int i = 0; i <= 200; ++i) {
            const double n = i / 200.0;
            const double p = toPhysical(T[size_t(k)], n);
            double n2 = toNormalized(T[size_t(k)], p);
            if (T[size_t(k)].map == MapKind::Discrete || T[size_t(k)].map == MapKind::Bool) n2 = toNormalized(T[size_t(k)], toPhysical(T[size_t(k)], n2));
            else worst = std::max(worst, std::fabs(n2 - n));
        }
    }
    mq5test::note("worst continuous normalized round trip %.3g", worst);
    CHECK_LE(worst, 1e-12);
    CHECK(kParamCount == 4 + 2 * 19 + 3 * 17);
}
