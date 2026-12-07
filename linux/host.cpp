#include "host.hpp"
#include "usb.hpp"
#include "video.hpp"
#include "virtual-display.hpp"
#include "frame_timeline.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <optional>
#include <random>

namespace addi::linux_host {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

struct Interrupted {};
struct PairingTimeout {};

std::string token() {
    std::random_device random;
    std::string result(32, '0');
    for (auto& character : result) character = "0123456789abcdef"[random() & 15];
    return result;
}

class Wire {
public:
    explicit Wire(Usb& usb) : usb_(usb) {}

    void send(Type type, std::span<const std::uint8_t> data = {}, std::uint64_t session = 0,
              unsigned sequence = 0, std::uint64_t pts = 0) {
        if (data.size() > max_payload) throw std::runtime_error("Video packet exceeds the protocol limit");
        usb_.write(encode({type, static_cast<unsigned>(data.size()), session, sequence, 1, pts}));
        usb_.write(data);
    }

    template<class Cancel>
    void read(std::span<std::uint8_t> data, Cancel cancel, Clock::time_point deadline) {
        while (!data.empty()) {
            if (cancel()) throw Interrupted{};
            if (Clock::now() >= deadline) {
                if (partial_) throw std::runtime_error("Incomplete Android USB packet");
                throw PairingTimeout{};
            }
            if (pending_.empty()) pending_ = usb_.read(100);
            auto size = std::min(data.size(), pending_.size());
            std::ranges::copy(pending_.first(size), data.begin());
            pending_ = pending_.subspan(size);
            data = data.subspan(size);
            partial_ += size;
        }
    }

    template<class Cancel>
    RequestedMode hello(std::string_view token, const Settings& settings, Cancel cancel) {
        std::array<std::uint8_t, 40> prelude{};
        std::ranges::copy(token, prelude.begin());
        put(prelude, 32, settings.divisor, 4);
        put(prelude, 36, settings.fps, 4);
        send(Type::hello, prelude);

        const auto deadline = Clock::now() + 5s;
        while (true) {
            const auto header = receiveHeader(cancel, deadline);
            // Android acknowledges a previous stop using the same open descriptor.
            if (header.type == Type::stop && !header.payload_size) continue;
            if (header.type != Type::hello || header.session || header.payload_size != 48)
                throw std::runtime_error("Invalid Android hello");
            std::array<std::uint8_t, 48> body{};
            read(body, cancel, deadline);
            if (std::equal(token.begin(), token.end(), body.begin()))
                return requestedMode(std::span(body).subspan(32));
            // A reply to a superseded host hello can arrive during Apply.
        }
    }

    template<class Cancel>
    Header receiveHeader(Cancel cancel, Clock::time_point deadline) {
        std::array<std::uint8_t, header_size> bytes{};
        partial_ = 0;
        read(bytes, cancel, deadline);
        return decode(bytes);
    }

private:
    Usb& usb_;
    std::span<const std::uint8_t> pending_;
    std::size_t partial_ = 0;
};

std::string usbFailure(const UsbError& error) {
    if (error.code == EACCES || error.code == EPERM)
        return "USB permission denied. Install the Linux USB access rule and reconnect the cable.";
    if (error.code == ENODEV || error.code == ESHUTDOWN)
        return "USB device disconnected. Reconnect the cable to resume.";
    if (error.code == ETIMEDOUT)
        return "Open addiDisplay on Android, select USB Accessory and allow USB access.";
    if (error.code == EBUSY)
        return "USB accessory is busy. Close the other USB host and reconnect.";
    return error.what();
}

template<class Cancel, class Publish>
void stream(Wire& wire, Status& state, const Settings& settings, Cancel cancel, Publish publish) {
    const auto mode = state.mode;
    DesktopVideo video(settings.output, mode, state.targetMbps, settings.encoder);
    state.encoder = video.encoder().choice();
    state.encoderFallback = video.encoder().fallback();
    if (cancel()) return;
    const auto& csd = video.encoder().configuration();
    std::vector<std::uint8_t> config(20 + csd.size());
    put(config, 0, 1, 4);
    put(config, 4, mode.width, 4);
    put(config, 8, mode.height, 4);
    put(config, 12, mode.fps, 4);
    put(config, 16, csd.size(), 4);
    std::ranges::copy(csd, config.begin() + 20);
    auto session = static_cast<std::uint64_t>(Clock::now().time_since_epoch().count());
    unsigned sequence = 1;
    wire.send(Type::config, config, session, sequence++);

    std::atomic<bool> stopped = false;
    std::exception_ptr controlFailure;
    std::jthread control([&](std::stop_token stop) {
        try {
            const auto header = wire.receiveHeader([&] { return stop.stop_requested(); }, Clock::time_point::max());
            if (header.type != Type::stop || header.payload_size)
                throw std::runtime_error("Unexpected Android control packet");
        } catch (const Interrupted&) {
        } catch (...) {
            controlFailure = std::current_exception();
        }
        stopped = true;
    });

    FrameTimeline timeline(mode.fps);
    const auto start = Clock::now();
    auto sampleStart = start;
    unsigned frames = 0, captured = 0;
    std::uint64_t bytes = 0;
    double encodeMs = 0;
    while (!cancel() && !stopped && sequence != UINT32_MAX) {
        std::this_thread::sleep_until(start + std::chrono::nanoseconds(timeline.deadlineNs()));
        if (cancel() || stopped) break;
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
        // Allow wakeup jitter within the current frame interval.
        const auto slack = 1000000000 / static_cast<std::int64_t>(mode.fps) - 1;
        const auto pts = timeline.take(std::max<std::int64_t>(0, elapsed - slack));
        double frameMs = 0;
        bool fresh = false;
        const auto data = video.frame(pts, frameMs, fresh);
        if (cancel() || stopped) break;
        wire.send(Type::video, data, session, sequence++, pts);
        ++frames;
        if (fresh) ++captured;
        bytes += data.size();
        encodeMs += frameMs;

        if (state.phase != Phase::streaming) {
            state.phase = Phase::streaming;
            state.detail = settings.output == virtualOutput ? "Drag a window onto your Android display." :
                "Sending X11 output " + settings.output + " to your Android display.";
            publish(state);
        }

        const auto now = Clock::now();
        const auto seconds = std::chrono::duration<double>(now - sampleStart).count();
        if (seconds >= 1.0) {
            state.sentFps = frames / seconds;
            state.captureFps = captured / seconds;
            state.encodeMs = encodeMs / frames;
            state.mbps = bytes * 8 / seconds / 1e6;
            ++state.sample;
            publish(state);
            sampleStart = now;
            frames = 0;
            captured = 0;
            bytes = 0;
            encodeMs = 0;
        }
    }
    control.request_stop();
    control.join();
    if (controlFailure) std::rethrow_exception(controlFailure);
    wire.send(Type::stop);
}
}

Host::Host() : worker_([this](std::stop_token stop) { run(stop); }) {}
Host::~Host() = default;

void Host::start(Settings settings) {
    std::lock_guard lock(mutex_);
    settings_ = std::move(settings);
    enabled_ = true;
    ++revision_;
    status_ = {Phase::waiting, "Looking for an Android USB device.", {}};
}

void Host::pause() {
    std::lock_guard lock(mutex_);
    enabled_ = false;
    ++revision_;
    status_ = {Phase::paused, "Auto-connect paused. Select Connect to resume.", {}};
}

Status Host::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

void Host::run(std::stop_token stop) {
    std::optional<Usb> link;
    std::optional<Wire> wire;
    std::string port, node, name, sessionToken;
    unsigned tokenRevision = 0;
    while (!stop.stop_requested()) {
        Settings settings;
        unsigned revision;
        bool enabled;
        {
            std::lock_guard lock(mutex_);
            settings = settings_;
            revision = revision_;
            enabled = enabled_;
        }
        auto cancel = [&] {
            std::lock_guard lock(mutex_);
            return stop.stop_requested() || revision != revision_;
        };
        auto publish = [&](const Status& state) {
            std::lock_guard lock(mutex_);
            if (revision == revision_ && !stop.stop_requested()) status_ = state;
        };
        auto close = [&] { wire.reset(); link.reset(); };
        auto wait = [&](auto duration) {
            const auto deadline = Clock::now() + duration;
            while (!cancel() && Clock::now() < deadline) std::this_thread::sleep_for(100ms);
        };
        if (!enabled) {
            close();
            wait(200ms);
            continue;
        }

        bool paired = false;
        Status state{Phase::waiting, "Connect an Android device using a USB data cable.", {}};
        try {
            if (settings.output.empty()) {
                close();
                publish({Phase::error, "Select an active X11 output or a GNOME Wayland virtual display.", {}});
                wait(1s);
                continue;
            }
            if (tokenRevision != revision) {
                sessionToken = token();
                tokenRevision = revision;
            }

            const auto devices = usbDevices();
            const UsbDevice* device = nullptr;
            const auto& desiredPort = settings.port.empty() && link ? port : settings.port;
            if (!desiredPort.empty()) {
                auto found = std::ranges::find(devices, desiredPort, &UsbDevice::port);
                if (found != devices.end()) device = &*found;
            } else if (devices.size() == 1) {
                device = &devices.front();
            }
            if (!device) {
                close();
                if (devices.size() > 1) state.detail = "Choose an Android device in Device details.";
                if (!std::filesystem::exists("/dev/bus/usb"))
                    state.detail = "USB device nodes are unavailable. Run addiDisplay in the local Linux session.";
                publish(state);
                wait(500ms);
                continue;
            }
            if (port != device->port) name.clear();
            if (!device->accessory() || name.empty()) name = device->name;
            state.device = name;
            state.phase = Phase::pairing;
            if (!device->accessory()) {
                state.detail = "Switching the Android device to USB Accessory mode.";
            } else {
                state.detail = "Open addiDisplay on Android, select USB Accessory and allow USB access.";
                if (settings.output == virtualOutput)
                    state.detail += " The monitor appears in Displays once streaming starts.";
            }
            publish(state);
            if (!link || node != device->node || port != device->port) {
                close();
                port = device->port;
                node = device->node;
                link.emplace(*device);
                if (!device->accessory()) {
                    link->startAccessory();
                    close();
                    // Remember the physical port across re-enumeration. Never
                    // pair with a different device while the phone is switching.
                    const auto deadline = Clock::now() + 6s;
                    bool switched = false;
                    while (!cancel() && Clock::now() < deadline) {
                        const auto current = usbDevices();
                        switched = std::ranges::any_of(current, [&](const UsbDevice& candidate) {
                            return candidate.port == port && candidate.accessory();
                        });
                        if (switched) break;
                        wait(200ms);
                    }
                    if (!switched && !cancel()) throw std::runtime_error("Android did not enter accessory mode. Reconnect the USB cable.");
                    continue;
                }
                link->claimAccessory();
                wire.emplace(*link);
            }
            state.mode = wire->hello(sessionToken, settings, cancel);
            paired = true;
            state.detail = "Starting the HEVC encoder.";
            state.targetMbps = settings.image.targetMbps(state.mode.width);
            publish(state);
            stream(*wire, state, settings, cancel, publish);
        } catch (const Interrupted&) {
            // A hello may be partially read. Reopen and negotiate a fresh session.
            close();
        } catch (const PairingTimeout&) {
            wait(700ms);
        } catch (const UsbError& error) {
            const bool waitingForAndroid = wire && !paired && error.code == ETIMEDOUT;
            close();
            if (waitingForAndroid) {
                wait(700ms);
            } else {
                publish({Phase::error, usbFailure(error), state.device});
                wait(1200ms);
            }
        } catch (const std::exception& error) {
            if (paired && !cancel()) {
                std::string message(error.what());
                message.resize(std::min<std::size_t>(message.size(), 1024));
                try {
                    wire->send(Type::error, {reinterpret_cast<const std::uint8_t*>(message.data()), message.size()});
                } catch (const std::exception&) {}
            }
            close();
            publish({Phase::error, error.what(), state.device});
            wait(2s);
        }
    }
}
}
