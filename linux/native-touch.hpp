// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include "modes.hpp"
#include <array>
#include <memory>
#include <string>

namespace addi::linux_host {

// Mutter identifies a monitor by its vendor, product and serial.
using MonitorId = std::array<std::string, 3>;

class NativeTouchscreen {
public:
    NativeTouchscreen(const MonitorId& monitor, const RequestedMode& mode);
    ~NativeTouchscreen();
    void contact(unsigned slot, unsigned phase, unsigned short x, unsigned short y);
    void flush();

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
