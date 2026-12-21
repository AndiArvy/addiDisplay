// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include <chrono>

namespace addi {
// A still desktop may legitimately produce no new frames for hours. Only
// losing the capture target starts recovery. The first accepted replacement
// frame ends it, not a successful display configuration call.
class DisplayRecovery {
    using Time = std::chrono::steady_clock::time_point;
    enum class Phase { streaming, waiting, binding, opening, stopped };
    Phase phase_ = Phase::streaming;
    Time deadline_{}, stableSince_{};
    unsigned attempts_ = 0;
public:
    enum class Action { none, suspend, reopen, capture, stop };
    bool suspended() const { return phase_ != Phase::streaming; }
    unsigned attempts() const { return attempts_; }

    Action poll(Time now, bool targetValid) {
        using namespace std::chrono_literals;
        if (phase_ == Phase::stopped) return Action::none;
        if (phase_ == Phase::streaming) {
            // Do not let a game that repeatedly resets the desktop trigger
            // an unbounded series of mode switches after a single good frame.
            if (now - stableSince_ >= 3s) attempts_ = 0;
            if (targetValid) return Action::none;
            phase_ = Phase::waiting;
            deadline_ = now + 500ms;
            return Action::suspend;
        }
        if (phase_ == Phase::binding && now < deadline_) return Action::capture;
        if (phase_ == Phase::opening || phase_ == Phase::binding) {
            if (targetValid && now < deadline_) return Action::none;
            phase_ = Phase::waiting;
            deadline_ = now + (attempts_ == 1 ? 1s : 3s);
            if (attempts_ < 3) return Action::suspend;
        }
        if (now < deadline_ && attempts_ < 3) return Action::none;
        if (attempts_ >= 3) {
            phase_ = Phase::stopped;
            return Action::stop;
        }
        ++attempts_;
        phase_ = Phase::opening;
        deadline_ = now + 3s;
        return Action::reopen;
    }

    // WGC may reject a newly available HMONITOR for a short time. Retry
    // capture independently, without applying another desktop configuration.
    void binding() { phase_ = Phase::binding; }
    void opened(Time now) {
        phase_ = Phase::opening;
        deadline_ = now + std::chrono::seconds(3);
    }

    bool acceptedFrame(Time now) {
        if (phase_ != Phase::opening) return false;
        phase_ = Phase::streaming;
        stableSince_ = now;
        return true;
    }
};
}
