#pragma once
// Lab harness: drive the engine with absolute-time events and arbitrary block partitions.
#include <functional>
#include <memory>
#include <vector>
#include "engine/engine.h"
#include "engine/state.h"

namespace mq5lab {
struct AbsEvent { long long time; uint32_t id; double value; }; // normalized value
using Buf = std::vector<std::vector<double>>;

struct TransportPlan {
    bool playing{true};
    bool provideTempo{true};
    bool providePosition{true};
    double bpm{120.0};
    double startQuarters{0.0};
    // optional jumps: at host sample `at`, position becomes `toQuarters`
    std::vector<std::pair<long long, double>> jumps;
    bool frozen{false};   // host reports a constant position (stopped transport in a DAW)
};

inline mq5::Transport transportAt(const TransportPlan& tp, long long start, double F) {
    mq5::Transport t;
    t.playing = tp.playing; t.tempoValid = tp.provideTempo; t.bpm = tp.bpm; t.positionValid = tp.providePosition;
    double q = tp.startQuarters + double(start) * tp.bpm / (60.0 * F);
    for (auto& j : tp.jumps) if (start >= j.first) q = j.second + double(start - j.first) * tp.bpm / (60.0 * F);
    t.quarters = tp.frozen ? tp.startQuarters : q;
    return t;
}

/// Physical -> normalized helper.
inline double norm(uint32_t id, double phys) {
    const int i = mq5::paramIndex(id);
    return mq5::toNormalized(mq5::paramTable()[size_t(i)], phys);
}
inline void setPhys(mq5::Engine& e, uint32_t id, double phys) { e.setParamImmediate(id, norm(id, phys)); }

/// Run; partition sizes are cycled. Output same shape as input. float path if useFloat.
inline Buf run(mq5::Engine& eng, const Buf& in, const std::vector<AbsEvent>& events, const std::vector<int>& partition,
               const TransportPlan& tp = {}, bool useFloat = false, std::function<void(long long)> perBlock = {}) {
    const int nc = int(in.size());
    const long long N = (long long)in[0].size();
    Buf out(static_cast<size_t>(nc), std::vector<double>(static_cast<size_t>(N)));
    std::vector<mq5::ParamEvent> ev;
    size_t ei = 0, pi = 0;
    std::vector<std::vector<double>> bi(static_cast<size_t>(nc)), bo(static_cast<size_t>(nc));
    std::vector<std::vector<float>> fi(static_cast<size_t>(nc));
    for (long long s = 0; s < N;) {
        int n = partition[pi++ % partition.size()];
        if (n == 0) { // zero-sample flush call
            ev.clear();
            const double* ip[2] = {nullptr, nullptr}; double* op[2] = {nullptr, nullptr};
            eng.process<double>(ip, op, 0, ev.data(), 0, transportAt(tp, s, eng.rate()));
            continue;
        }
        n = int(std::min<long long>(n, N - s));
        ev.clear();
        while (ei < events.size() && events[ei].time < s + n) {
            if (events[ei].time >= s) ev.push_back({int(events[ei].time - s), events[ei].id, events[ei].value});
            ++ei;
        }
        const auto tr = transportAt(tp, s, eng.rate());
        if (useFloat) {
            for (int c = 0; c < nc; ++c) { fi[size_t(c)].assign(in[size_t(c)].begin() + s, in[size_t(c)].begin() + s + n); }
            const float* ip[2] = {fi[0].data(), nc > 1 ? fi[1].data() : nullptr};
            float* op[2] = {fi[0].data(), nc > 1 ? fi[1].data() : nullptr}; // in-place
            eng.process<float>(ip, op, n, ev.data(), int(ev.size()), tr);
            for (int c = 0; c < nc; ++c) for (int k = 0; k < n; ++k) out[size_t(c)][size_t(s + k)] = fi[size_t(c)][size_t(k)];
        } else {
            for (int c = 0; c < nc; ++c) { bi[size_t(c)].assign(in[size_t(c)].begin() + s, in[size_t(c)].begin() + s + n); bo[size_t(c)].assign(size_t(n), 0.0); }
            const double* ip[2] = {bi[0].data(), nc > 1 ? bi[1].data() : nullptr};
            double* op[2] = {bo[0].data(), nc > 1 ? bo[1].data() : nullptr};
            eng.process<double>(ip, op, n, ev.data(), int(ev.size()), tr);
            for (int c = 0; c < nc; ++c) for (int k = 0; k < n; ++k) out[size_t(c)][size_t(s + k)] = bo[size_t(c)][size_t(k)];
        }
        if (perBlock) perBlock(s);
        s += n;
    }
    return out;
}

inline Buf sine(double F, double f, double amp, long long n, int nc = 2, double phase = 0.0) {
    Buf b(static_cast<size_t>(nc), std::vector<double>(static_cast<size_t>(n)));
    for (long long i = 0; i < n; ++i) for (int c = 0; c < nc; ++c) b[size_t(c)][size_t(i)] = amp * std::sin(2 * M_PI * f * double(i) / F + phase);
    return b;
}
inline double maxAbsDiff(const Buf& a, const Buf& b, long long from = 0) {
    double m = 0;
    for (size_t c = 0; c < a.size(); ++c) for (size_t i = size_t(from); i < a[c].size(); ++i) m = std::max(m, std::fabs(a[c][i] - b[c][i]));
    return m;
}
inline double rms(const std::vector<double>& x, size_t from, size_t to) {
    double s = 0; for (size_t i = from; i < to; ++i) s += x[i] * x[i]; return std::sqrt(s / double(std::max<size_t>(1, to - from)));
}
inline std::unique_ptr<mq5::Engine> makeEngine(double F, int nc = 2, int maxBlock = 4096) {
    auto e = std::make_unique<mq5::Engine>();
    mq5::Config c; c.rate = F; c.channels = nc; c.maxBlock = maxBlock;
    e->prepare(c);
    return e;
}
} // namespace mq5lab
