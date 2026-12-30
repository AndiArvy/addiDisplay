// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#pragma once

#include "encoder.hpp"
#include <memory>
#include <string>

namespace addi::linux_host {

class VirtualDisplay;
enum class TouchMode : unsigned;

class DesktopVideo {
public:
    DesktopVideo(const std::string& output, const RequestedMode& mode, unsigned targetMbps, EncoderChoice choice,
                 TouchMode touchMode);
    ~DesktopVideo();

    const HevcEncoder& encoder() const;
    bool changeBitrate(unsigned targetMbps);
    void enableEco(bool enabled);
    VirtualDisplay* touchscreen() const;
    std::string connector() const;
    const std::string& touchFailure() const;
    std::vector<std::uint8_t> frame(std::uint64_t pts, double& encodeMs, bool& fresh);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
