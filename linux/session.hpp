// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#pragma once

#include "display-controls.hpp"
#include "stream_health.hpp"

namespace addi::linux_host {
enum class Transport { usb, wifi, adb };

struct Profile {
    unsigned divisor = 1, fps = 60;
    DisplayControls controls{0, 0, false, "auto", 120, 40};
    StreamQuality legacy{};
    bool temporary = false;

    void selectPreset(unsigned id) {
        if (id > 6) throw std::invalid_argument("Unknown quick preset");
        if (!id) {
            controls.preset = 0;
            return;
        }
        controls.select(id);
        divisor = id == 2 ? 85 : id == 3 ? 75 : id == 6 ? 2 : 1;
        fps = id == 2 ? 0 : id == 3 || id == 5 ? 120 : id == 6 ? 30 : 60;
    }
};

struct SessionOptions {
    DisplayControls controls;
    bool shared, automatic;
    unsigned flags, targetMbps, receiverBuild;
    std::array<std::uint8_t, 8> encoded;

    SessionOptions(const Profile& profile, Transport transport, const RequestedMode& mode, std::uint64_t hello)
        : controls(profile.controls), shared(hello & shared_controls_hello), automatic(((hello >> 13) & 7) == 7),
          flags(0), targetMbps(0), receiverBuild((hello >> 16) & 65535) {
        const bool quick = (shared || transport == Transport::usb) && (hello & quick_presets);
        if (profile.divisor != mode.divisor || profile.fps != (automatic ? 0 : mode.fps)) controls.preset = 0;
        if (auto id = requestedPreset(hello, quick)) controls.select(id);
        if (shared) controls.apply(hello);
        if (controls.quality == "legacy") {
            controls.manual = profile.legacy.targetMbps(mode.width);
            controls.quality = "custom";
        }
        StreamQuality quality;
        quality.bandwidth = controls.cap;
        targetMbps = quality.streamingTarget(controls.quality, mode.width, mode.height, mode.fps, controls.manual);
        flags = timingFeatures(hello, controls.timing);
        if (shared) flags |= shared_controls_config;
        if (quick) flags |= quick_presets;
        if (transport == Transport::wifi && (hello & wifi_feedback)) flags |= wifi_feedback;
        if (profile.temporary && (hello & temporary_mode)) flags |= temporary_mode;
        encoded = controls.encode(panelLimit(hello), 0);
    }

    bool metrics() const { return flags & stream_metrics; }
    bool render() const { return flags & render_feedback; }
    bool pipeline() const { return flags & pipeline_feedback; }
    bool feedback() const { return metrics() || (flags & wifi_feedback); }

    std::vector<std::uint8_t> configuration(const RequestedMode& mode, std::span<const std::uint8_t> csd,
                                             unsigned touchFlags) const {
        const auto features = flags | touchFlags;
        std::vector<std::uint8_t> data(20 + csd.size() + (features ? 4 : 0) + (shared ? encoded.size() : 0));
        put(data, 0, 1, 4);
        put(data, 4, mode.width, 4);
        put(data, 8, mode.height, 4);
        put(data, 12, mode.fps, 4);
        put(data, 16, csd.size(), 4);
        std::ranges::copy(csd, data.begin() + 20);
        if (features) put(data, 20 + csd.size(), features, 4);
        if (shared) std::ranges::copy(encoded, data.end() - encoded.size());
        return data;
    }
};

inline std::array<std::uint8_t, 28> hostSample(double sent, double fresh, double encodeMs, double sendMs,
                                               double mbps, unsigned dropped, unsigned encoder) {
    std::array<std::uint8_t, 28> data{};
    auto field = [&](unsigned offset, double value) {
        put(data, offset, static_cast<unsigned>(std::clamp(value + 0.5, 0.0, 2147483647.0)), 4);
    };
    field(0, sent * 1000);
    field(4, fresh * 1000);
    field(8, encodeMs * 1000);
    field(12, sendMs * 1000);
    field(16, mbps * 1000);
    field(20, dropped);
    field(24, encoder);
    return data;
}
}
