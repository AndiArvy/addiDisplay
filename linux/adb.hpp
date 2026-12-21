// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include <string>
#include <vector>

namespace addi::linux_host {

inline constexpr unsigned adbPort = 27183;

struct AdbDevice {
    std::string serial, name, state;
    bool authorized() const { return state == "device"; }
};

struct AdbDevices {
    std::vector<AdbDevice> devices;
    std::string error;
};

AdbDevices adbDevices();

class AdbReverse {
public:
    explicit AdbReverse(std::string serial);
    ~AdbReverse();
    void launch(const std::string& token, unsigned divisor, unsigned fps) const;

private:
    AdbReverse(const AdbReverse&) = delete;
    AdbReverse& operator=(const AdbReverse&) = delete;
    std::string serial_;
};

}
