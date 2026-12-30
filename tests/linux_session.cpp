// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#include "../linux/session.hpp"
#include "../linux/benchmark.hpp"
#include <iostream>

using namespace addi;
using namespace addi::linux_host;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main() {
    const RequestedMode mode{2560, 1600, 1, 60, 2560, 1600};
    const std::array<std::uint8_t, 5> csd{0, 0, 0, 1, 64};
    const std::uint64_t hello = shared_controls_hello | stream_metrics | render_feedback |
        pipeline_feedback | quick_presets | temporary_mode | (24ull << 16) | (0xffull << 56);
    Profile profile;
    const SessionOptions original(profile, Transport::usb, mode, 0);
    check(original.configuration(mode, csd, 0).size() == 25 && !original.feedback(), "legacy USB");
    const SessionOptions oldWifi(profile, Transport::wifi, mode, wifi_feedback);
    check(oldWifi.configuration(mode, csd, 0).size() == 29 && oldWifi.feedback() && !oldWifi.metrics(), "legacy Wi-Fi");
    const SessionOptions session(profile, Transport::adb, mode, hello);
    check(session.pipeline() && session.render() && session.metrics() && session.receiverBuild == 24, "Android 0.8.1");
    check(session.targetMbps == 28 && !(session.flags & temporary_mode), "resolution-aware Auto");
    const auto config = session.configuration(mode, csd, native_touch);
    check(config.size() == 37 && get(config, 25, 4) == (session.flags | native_touch), "CONFIG flags");
    check(get(config, 29, 1) == 0 && config[32] == 120 && config[33] == 40 && config[36] == 120, "shared controls");
    const unsigned divisors[] = {1, 1, 85, 75, 1, 1, 2};
    const unsigned rates[] = {60, 60, 0, 120, 60, 120, 30};
    for (unsigned id = 1; id <= 6; ++id) {
        profile.selectPreset(id);
        check(profile.divisor == divisors[id] && profile.fps == rates[id], "quick preset mode");
        const SessionOptions remote({}, Transport::usb, mode, hello | (id << 10));
        check(remote.controls.preset == id && remote.controls.timing == profile.controls.timing &&
              remote.controls.eco == profile.controls.eco && remote.controls.quality == profile.controls.quality,
              "Android preset");
    }
    profile.temporary = true;
    const auto edits = (4ull << 34) | (6ull << 37) | (1ull << 40) | (12ull << 41) | (43ull << 48);
    const SessionOptions custom(profile, Transport::wifi, mode, hello | edits | wifi_feedback);
    check(custom.targetMbps == 43 && custom.controls.cap == 12 && custom.controls.eco &&
          custom.controls.timing == latency_adaptive && (custom.flags & temporary_mode), "receiver changes");
    bool rejected = false;
    try { SessionOptions invalid(profile, Transport::adb, mode, hello | (6ull << 37)); }
    catch (const std::invalid_argument&) { rejected = true; }
    check(rejected, "reject invalid bitrate");
    const auto stats = hostSample(60, 37, 1.25, 0.2, 20.5, 8, 2);
    check(get(stats, 0, 4) == 60000 && get(stats, 8, 4) == 1250 && get(stats, 16, 4) == 20500 &&
          get(stats, 20, 4) == 8 && get(stats, 24, 4) == 2, "Android host metrics");
    auto active = mode;
    active.rateMask = 4; // Only the 60 FPS bit is present above the baseline.
    const auto candidates = benchmarkCandidates({}, active);
    check(candidates.size() == 2 && candidates[0].temporary && candidates[1].divisor == 2 &&
          candidates[1].controls.quality == "low", "benchmark respects panel rates");
    BenchmarkSample benchmark;
    WifiFeedback measurement{60000, 10, 17};
    measurement.p99Us = 17000;
    measurement.windowUs = 1000000;
    for (int i = 0; i < 8; ++i)
        check(benchmark.accept(60, measurement, 30000, 0, 0) == (i == 7), "warmup and sample count");
    check(benchmark.stable(60) && benchmark.score(60, 1) > benchmark.score(60, 2), "prefer stable native");
    benchmark.missed = 20;
    check(!benchmark.stable(60), "reject uneven frame delivery");
    std::cout << "Linux session negotiation, profiles, benchmark and metrics passed\n";
}
