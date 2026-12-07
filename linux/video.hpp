#pragma once

#include "modes.hpp"
#include <memory>
#include <string>

namespace addi::linux_host {

class DesktopVideo {
public:
    DesktopVideo(const std::string& output, const RequestedMode& mode, unsigned targetMbps);
    ~DesktopVideo();

    std::vector<std::uint8_t> configuration() const;
    std::vector<std::uint8_t> frame(std::uint64_t pts, double& encodeMs);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
