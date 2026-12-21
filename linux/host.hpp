// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include "adb.hpp"
#include "quality.hpp"
#include "encoder.hpp"
#include "virtual-display.hpp"

#include <mutex>
#include <memory>
#include <string>
#include <thread>

namespace addi::linux_host {

enum class Transport { usb, adb, wifi };
class WifiIdentity;

struct Settings {
    std::string port, output;
    unsigned divisor = 1, fps = 60;
    StreamQuality image;
    EncoderChoice encoder = EncoderChoice::automatic;
    bool touch = false;
    TouchMode touchMode = TouchMode::pointer;
    Transport transport = Transport::usb;
};

enum class Phase { paused, waiting, pairing, streaming, error };

struct Status {
    Phase phase = Phase::paused;
    std::string detail = "Connect an Android device using a USB data cable.";
    std::string device;
    RequestedMode mode{};
    double sentFps = 0, encodeMs = 0, mbps = 0;
    unsigned targetMbps = 0;
    unsigned sample = 0;
    EncoderChoice encoder = EncoderChoice::automatic;
    std::string encoderFallback{};
    double captureFps = 0;
    std::string touchStatus{};
    bool wifiReady = false, wifiDiscovery = false, resettingWifi = false;
    double renderedFps = -1;
};

class Host {
public:
    Host();
    ~Host();
    void start(Settings settings);
    void pause(Transport transport);
    Status status() const;
    AdbDevices adbStatus() const;
    std::string wifiPairingCode(const std::string& address) const;
    void resetWifiPairing();

private:
    mutable std::mutex mutex_;
    Settings settings_;
    Status status_;
    AdbDevices adbStatus_;
    std::shared_ptr<const WifiIdentity> wifiIdentity_;
    bool enabled_ = false, resetWifi_ = false;
    unsigned revision_ = 0;
    std::jthread worker_;

    void run(std::stop_token stop);
};
}
