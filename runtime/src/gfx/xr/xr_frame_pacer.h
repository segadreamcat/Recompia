// SPDX-License-Identifier: GPL-3.0-or-later
// Optional stereo-pair pacing against the runtime's display clock. Frame synthesis remains the runtime's job.
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace nxrt::xr::detail {
class FramePacer {
    std::mutex mutex_;
    std::condition_variable changed_;
    bool visible_ = false;
    uint32_t rate_ = 0;
    int64_t period_ns_ = 0;
    uint64_t tick_ = 0, next_ = 0;

  public:
    void rate(uint32_t rate) {
        std::lock_guard lock(mutex_);
        if (rate_ == rate)
            return;
        rate_ = rate;
        next_ = 0;
        changed_.notify_all();
    }
    void display_tick(bool visible, int64_t period_ns) {
        std::lock_guard lock(mutex_);
        visible_ = visible && period_ns >= 5000000 && period_ns <= 34000000;
        period_ns_ = visible_ ? period_ns : 0;
        ++tick_;
        if (!visible_)
            next_ = 0;
        changed_.notify_all();
    }
    void wait_pair() {
        std::unique_lock lock(mutex_);
        if (!rate_ || !visible_)
            return;
        // Never delay a right eye, hold a tracking lock, or catch up with bursts after a missed interval.
        changed_.wait_for(lock, std::chrono::milliseconds(60), [&] { return !rate_ || !visible_ || tick_ >= next_; });
        if (rate_ && visible_ && period_ns_) {
            const uint64_t denominator = uint64_t{rate_} * period_ns_;
            const uint64_t ticks = (1000000000ull + denominator / 2) / denominator;
            // A runtime already throttled by spacewarp needs one tick, rather than another halving.
            next_ = tick_ + (ticks ? ticks : 1);
        }
    }
};
} // namespace nxrt::xr::detail
