#pragma once

#include "modes.hpp"
#include <memory>
#include <string_view>

namespace addi::linux_host {

inline constexpr std::string_view virtualOutput = "mutter:virtual";

struct DesktopFrame {
    const std::uint8_t* pixels;
    int width, height, stride;
    bool fresh;
};

class VirtualDisplay {
public:
    explicit VirtualDisplay(const RequestedMode& mode);
    ~VirtualDisplay();
    DesktopFrame frame();

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
