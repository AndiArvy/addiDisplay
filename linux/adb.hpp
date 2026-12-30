// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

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
void installReceiver(const std::string& serial, const std::string& apk, unsigned build);

class AdbReverse {
public:
    explicit AdbReverse(std::string serial);
    ~AdbReverse();
    void launch(const std::string& token, unsigned divisor, unsigned fps, bool temporary) const;

private:
    AdbReverse(const AdbReverse&) = delete;
    AdbReverse& operator=(const AdbReverse&) = delete;
    std::string serial_;
};

}
