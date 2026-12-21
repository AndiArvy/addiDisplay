// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include <chrono>
#include <cstdint>
#include <utility>

namespace addi {
// One pending uncompressed frame. The producer and consumer serialize access
// under the capture lock. Only the consumer reads the current frame's timing.
template<class Frame>
class LatestFrame {
    using Clock = std::chrono::steady_clock;
    struct Timing {
        Clock::time_point arrival{};
        unsigned retries = 0;
    } pending_, current_;
    Frame latest_{nullptr};
public:
    explicit operator bool() const { return bool(latest_); }
    void publish(Frame frame, Clock::time_point now = Clock::now()) {
        if (latest_) latest_.Close();
        latest_ = std::move(frame);
        pending_ = {now, 0};
    }
    Frame take() {
        current_ = latest_ ? pending_ : Timing{};
        return std::exchange(latest_, Frame{nullptr});
    }
    // The desktop might stay still indefinitely. Preserve the original arrival
    // time across retries, unless the producer has already supplied a newer image.
    void retryUnlessSuperseded(Frame& frame) {
        if (latest_ || !frame) return;
        latest_ = std::exchange(frame, Frame{nullptr});
        pending_ = {current_.arrival, current_.retries + 1};
    }
    std::int64_t ageUs(Clock::time_point now = Clock::now()) const {
        return std::chrono::duration_cast<std::chrono::microseconds>(now - current_.arrival).count();
    }
    unsigned retryCount() const { return current_.retries; }
};
}
