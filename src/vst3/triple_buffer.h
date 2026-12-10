#pragma once
// Wait-free single-producer/single-consumer triple buffer (no locks, no allocation after construction).
#include <atomic>
#include <cstdint>

namespace mq5vst {
template <class T>
class TripleBuffer {
public:
    static_assert(std::atomic<uint32_t>::is_always_lock_free, "lock-free cursor required");
    /// Producer (non-RT): write into back(), then publish().
    T& back() noexcept { return buf_[back_]; }
    void publish() noexcept {
        // swap back with middle, mark fresh
        const uint32_t prev = mid_.exchange(back_ | kFresh, std::memory_order_acq_rel);
        back_ = prev & kIndex;
    }
    /// Consumer (RT): returns true and points `out` at the newest snapshot if one was published.
    bool consume(const T*& out) noexcept {
        if (!(mid_.load(std::memory_order_acquire) & kFresh)) return false;
        const uint32_t prev = mid_.exchange(front_, std::memory_order_acq_rel);
        front_ = prev & kIndex;
        out = &buf_[front_];
        return true;
    }
private:
    static constexpr uint32_t kFresh = 4, kIndex = 3;
    T buf_[3]{};
    uint32_t back_{0}, front_{1};
    std::atomic<uint32_t> mid_{2};
};
} // namespace mq5vst
