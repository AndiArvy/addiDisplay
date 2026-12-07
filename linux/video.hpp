#pragma once

#include "encoder.hpp"
#include <memory>
#include <string>

namespace addi::linux_host {

class DesktopVideo {
public:
    DesktopVideo(const std::string& output, const RequestedMode& mode, unsigned targetMbps, EncoderChoice choice);
    ~DesktopVideo();

    const HevcEncoder& encoder() const;
    std::vector<std::uint8_t> frame(std::uint64_t pts, double& encodeMs, bool& fresh);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
