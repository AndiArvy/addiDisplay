// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#include "../linux/session.hpp"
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
    std::cout << "Linux session negotiation, profiles and metrics passed\n";
}
