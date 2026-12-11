#pragma once
// Live view data from the processor to the editor (spectrum and module activity), in the same process.
//
// The processor owns a LiveLink and registers it under a process-unique id; it sends the id to its controller
// with an IMessage ("MQ5Live") when the host connects the two. The controller looks the id up and keeps a
// shared_ptr, so the link outlives whichever side is destroyed first. A host that runs the processor in another
// process simply never resolves the id: the editor then shows no spectrum and static module curves.
//
// Audio thread: writes only (wait-free, no allocation). Editor thread: reads only. The rings overwrite: the
// editor always reads the latest history, and a torn frame only affects one analysis of a display.
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace mq5vst {

struct LiveRing {
    static constexpr uint32_t kFrames = 1u << 15;   // per ring; >= 0.68 s at 48 kHz
    std::vector<float> buf = std::vector<float>(size_t(kFrames) * 2, 0.0f);   // interleaved L/R
    std::atomic<uint32_t> w{0};
    template <class T>
    void write(const T* l, const T* r, int n) noexcept {
        uint32_t p = w.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i, ++p) {
            const uint32_t k = p & (kFrames - 1);
            buf[2 * k] = float(l[i]); buf[2 * k + 1] = float(r ? r[i] : l[i]);
        }
        w.store(p, std::memory_order_release);
    }
    /// Copy the frames written since `from` (at most kFrames / 2) into dst; returns the count and advances `from`.
    int read(uint32_t& from, std::vector<float>& dst) const {
        const uint32_t end = w.load(std::memory_order_acquire);
        uint32_t n = end - from;
        if (n > kFrames / 2) { n = kFrames / 2; from = end - n; }
        dst.resize(size_t(n) * 2);
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t k = (from + i) & (kFrames - 1);
            dst[2 * i] = buf[2 * k]; dst[2 * i + 1] = buf[2 * k + 1];
        }
        from = end;
        return int(n);
    }
};

struct LiveLink {
    std::atomic<bool> viewOn{false};          // the editor is open with the display shown: write the rings
    std::atomic<double> rate{48000.0};
    LiveRing pre, post;                       // input before processing, output after
    // per band, latest block: dynamic gain of PUMP / COMP / EXPAND (dB), clip and declip activity (dB of correction)
    std::array<std::atomic<float>, 5> dynDb{}, clipDb{}, declipDb{};
    std::atomic<uint32_t> blocks{0};          // processed blocks (the editor knows audio is running)
};

inline std::mutex& liveRegistryMutex() { static std::mutex m; return m; }
inline std::map<int64_t, std::weak_ptr<LiveLink>>& liveRegistry() { static std::map<int64_t, std::weak_ptr<LiveLink>> r; return r; }
inline int64_t liveRegister(const std::shared_ptr<LiveLink>& l) {
    static std::atomic<int64_t> next{0x4D5135000001};
    const int64_t id = next.fetch_add(1);
    std::lock_guard<std::mutex> g(liveRegistryMutex());
    auto& r = liveRegistry();
    for (auto it = r.begin(); it != r.end();) it = it->second.expired() ? r.erase(it) : std::next(it);
    r[id] = l;
    return id;
}
inline std::shared_ptr<LiveLink> liveLookup(int64_t id) {
    std::lock_guard<std::mutex> g(liveRegistryMutex());
    auto it = liveRegistry().find(id);
    return it == liveRegistry().end() ? nullptr : it->second.lock();
}
inline void liveUnregister(int64_t id) {
    std::lock_guard<std::mutex> g(liveRegistryMutex());
    liveRegistry().erase(id);
}
constexpr const char* kLiveMessage = "MQ5Live";
constexpr const char* kRevMessage = "MQ5Rev";   // controller -> processor: sound revision (attribute "rev")
} // namespace mq5vst
