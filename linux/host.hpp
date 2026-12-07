#pragma once

#include "quality.hpp"
#include "encoder.hpp"
#include "virtual-display.hpp"

#include <mutex>
#include <string>
#include <thread>

namespace addi::linux_host {

struct Settings {
    std::string port, output;
    unsigned divisor = 1, fps = 60;
    StreamQuality image;
    EncoderChoice encoder = EncoderChoice::automatic;
    bool touch = false;
    TouchMode touchMode = TouchMode::pointer;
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
};

class Host {
public:
    Host();
    ~Host();
    void start(Settings settings);
    void pause();
    Status status() const;

private:
    mutable std::mutex mutex_;
    Settings settings_;
    Status status_;
    bool enabled_ = false;
    unsigned revision_ = 0;
    std::jthread worker_;

    void run(std::stop_token stop);
};
}
