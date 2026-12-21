// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include "encoder.hpp"
#include <memory>
#include <string>

namespace addi::linux_host {

class VirtualDisplay;
enum class TouchMode;

class DesktopVideo {
public:
    DesktopVideo(const std::string& output, const RequestedMode& mode, unsigned targetMbps, EncoderChoice choice,
                 TouchMode touchMode);
    ~DesktopVideo();

    const HevcEncoder& encoder() const;
    VirtualDisplay* touchscreen() const;
    const std::string& touchFailure() const;
    std::vector<std::uint8_t> frame(std::uint64_t pts, double& encodeMs, bool& fresh);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
