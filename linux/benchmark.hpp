// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "session.hpp"

namespace addi::linux_host {

// Same six measured windows and scoring criteria as the Windows benchmark.
struct BenchmarkSample {
    static constexpr unsigned warmup = 2, samples = 6;
    unsigned windows = 0, dropped = 0, missed = 0;
    double rendered = 0, p99Ms = 0, roundTripMs = 0;

    bool accept(unsigned fps, const WifiFeedback& feedback, unsigned roundTripUs,
                unsigned newDrops, unsigned newMissed) {
        if (feedback.thermal >= 3) throw std::runtime_error("Android is too warm. Let it cool before retesting.");
        if (++windows <= warmup) return false;
        if (feedback.windowUs < 750000 || feedback.windowUs > 1500000 || !feedback.renderedMilliFps ||
            feedback.renderedMilliFps > fps * 1250 || !feedback.p99Us || !roundTripUs)
            throw std::runtime_error("Incomplete Android render feedback.");
        rendered += feedback.renderedMilliFps / (1000.0 * samples);
        p99Ms = std::max(p99Ms, feedback.p99Us / 1000.0);
        roundTripMs += roundTripUs / (1000.0 * samples);
        dropped += newDrops;
        missed += newMissed;
        return windows == warmup + samples;
    }

    bool stable(unsigned fps) const {
        return windows == warmup + samples && rendered >= fps * .95 &&
               p99Ms * fps <= 2001 && dropped + missed <= fps * .05 * samples;
    }

    double score(unsigned fps, unsigned divisor) const {
        const double delivery = std::min(1.0, rendered / fps);
        return rendered + (divisor == 1 ? 32 : 0) - 100 * (1 - delivery)
            - 10 * std::max(0.0, p99Ms * fps / 1000 - 1) - roundTripMs / 5
            - (dropped + missed) * 100.0 / (fps * samples);
    }
};

inline std::vector<Profile> benchmarkCandidates(Profile original, const RequestedMode& active) {
    original.temporary = true;
    original.divisor = active.divisor;
    original.fps = active.fps;
    original.controls.preset = 0;
    original.controls.eco = false;
    std::vector<Profile> candidates{original};
    auto add = [&](unsigned divisor, unsigned fps, unsigned timing, bool lighter) {
        auto rate = std::ranges::find(streamRates, fps);
        if (active.rateMask && !(active.rateMask & (1u << (rate - streamRates - 1)))) return;
        auto next = original;
        next.divisor = divisor;
        next.fps = fps;
        next.controls.timing = timing;
        if (lighter) {
            if (next.controls.quality == "custom") next.controls.manual = std::max(3u, next.controls.manual * 3 / 4);
            else next.controls.quality = "low";
        }
        if (divisor != original.divisor || fps != original.fps || next.controls.timing != original.controls.timing ||
            next.controls.quality != original.controls.quality || next.controls.manual != original.controls.manual)
            candidates.push_back(next);
    };
    add(1, 90, latency_adaptive, false);
    add(2, 120, latency_adaptive, true);
    add(2, 60, 0, true);
    return candidates;
}
}
