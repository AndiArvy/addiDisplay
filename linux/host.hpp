// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#pragma once

#include "adb.hpp"
#include "session.hpp"
#include "encoder.hpp"
#include "virtual-display.hpp"

#include <atomic>
#include <mutex>
#include <memory>
#include <string>
#include <thread>

namespace addi::linux_host {

class WifiIdentity;

struct Settings : Profile {
    std::string port, output;
    EncoderChoice encoder = EncoderChoice::automatic;
    bool touch = false;
    TouchMode touchMode = TouchMode::pointer;
    std::shared_ptr<std::atomic<unsigned>> touchRequest;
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
    DisplayControls controls{0, 0, false, "auto", 120, 40};
    std::uint64_t session = 0;
    unsigned receiverBuild = 0, feedbackCount = 0, dropped = 0, newDrops = 0, missed = 0;
    unsigned renderUs = 0, decoderWaitMs = 0;
    double sendMs = 0, captureMs = 0;
    bool automatic = false, temporarySupported = false, temporary = false, pipeline = false;
    bool adaptive = false, idle = false;
    WifiFeedback feedback{};
    std::string_view diagnosis = "startup";
    std::string usbSpeed{};
    std::string connector{};
    std::string port{};
    bool liveTouch = false;
    unsigned touchState = 0;
};

class Host {
public:
    Host();
    ~Host();
    void start(Settings settings);
    void pause(Transport transport);
    bool switchTouch(TouchMode mode);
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
