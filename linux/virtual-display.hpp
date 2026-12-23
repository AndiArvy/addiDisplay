// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#pragma once

#include "modes.hpp"
#include <memory>
#include <string_view>

namespace addi::linux_host {

inline constexpr std::string_view virtualOutput = "mutter:virtual";
enum class TouchMode { off, native, pointer };

struct DesktopFrame {
    const std::uint8_t* pixels;
    int width, height, stride;
    bool fresh;
};

class VirtualDisplay {
public:
    VirtualDisplay(const RequestedMode& mode, TouchMode touch);
    ~VirtualDisplay();
    DesktopFrame frame();
    void touch(unsigned slot, unsigned phase, unsigned short x = 0, unsigned short y = 0);
    void finishTouchFrame();

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
