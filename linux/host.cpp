// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include "host.hpp"
#include "usb.hpp"
#include "video.hpp"
#include "wifi.hpp"
#include "virtual-display.hpp"
#include "frame_timeline.hpp"
#include "touch-input.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <optional>
#include <utility>
#include <openssl/crypto.h>
#include <openssl/rand.h>

namespace addi::linux_host {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

struct Interrupted {};
struct PairingTimeout {};

std::string token() {
    std::array<unsigned char, 16> bytes{};
    if (RAND_bytes(bytes.data(), bytes.size()) != 1)
        throw std::runtime_error("Could not generate the stream session token.");
    std::string result;
    for (auto byte : bytes) {
        result += "0123456789abcdef"[byte >> 4];
        result += "0123456789abcdef"[byte & 15];
    }
    return result;
}

class Wire {
public:
    explicit Wire(Usb& usb) : usb_(&usb) {}
    explicit Wire(StreamSocket& socket) : socket_(&socket) {}

    void send(Type type, std::span<const std::uint8_t> data = {}, std::uint64_t session = 0,
              unsigned sequence = 0, std::uint64_t pts = 0) {
        if (data.size() > max_payload) throw std::runtime_error("Video packet exceeds the protocol limit");
        write(encode({type, static_cast<unsigned>(data.size()), session, sequence, 1, pts}));
        write(data);
    }

    template<class Cancel>
    void read(std::span<std::uint8_t> data, Cancel cancel, Clock::time_point deadline) {
        while (!data.empty()) {
            const auto now = Clock::now();
            if (cancel()) {
                if (!usb_ || !partial_) throw Interrupted{};
                // Finish an in-flight packet before reusing the USB connection.
                deadline = std::min(deadline, now + 250ms);
            }
            if (now >= deadline) {
                if (partial_) throw std::runtime_error("Incomplete Android packet");
                throw PairingTimeout{};
            }
            const auto size = receive(data);
            data = data.subspan(size);
            partial_ += size;
        }
    }

    template<class Cancel>
    RequestedMode hello(std::string_view token, const Settings& settings, Cancel cancel, std::uint64_t& features) {
        if (usb_) {
            std::array<std::uint8_t, 40> prelude{};
            std::ranges::copy(token, prelude.begin());
            put(prelude, 32, settings.divisor, 4);
            put(prelude, 36, settings.fps, 4);
            send(Type::hello, prelude);
        }

        const auto deadline = Clock::now() + 5s;
        while (true) {
            const auto header = receiveHeader(cancel, deadline);
            // Android may still have queued a final decoder, touch or statistics packet.
            if (usb_ && staleUsbControl(header)) {
                std::array<std::uint8_t, WifiFeedback::pipelineSize> stale{};
                read(std::span(stale).first(header.payload_size), cancel, deadline);
                continue;
            }
            if (header.type != Type::hello || header.session || header.payload_size != 48)
                throw std::runtime_error("Invalid Android hello");
            std::array<std::uint8_t, 48> body{};
            read(body, cancel, deadline);
            if (CRYPTO_memcmp(token.data(), body.data(), token.size()) == 0) {
                features = header.timestamp_us;
                auto mode = requestedMode(std::span(body).subspan(32));
                mode.rateMask = rateMask(header.timestamp_us);
                return mode;
            }
            // A reply to a superseded host hello can arrive during Apply.
            if (!usb_) throw NetworkError("Android session token did not match.");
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
    void write(std::span<const std::uint8_t> data) {
        if (usb_) usb_->write(data);
        else socket_->write(data);
    }

    std::size_t receive(std::span<std::uint8_t> data) {
        if (!usb_) return socket_->read(data, 100);
        if (pending_.empty()) pending_ = usb_->read(100);
        const auto size = std::min(data.size(), pending_.size());
        std::ranges::copy(pending_.first(size), data.begin());
        pending_ = pending_.subspan(size);
        return size;
    }

    Usb* usb_ = nullptr;
    StreamSocket* socket_ = nullptr;
    std::span<const std::uint8_t> pending_;
    std::size_t partial_ = 0;
};

class TouchOutput {
public:
    TouchOutput(VirtualDisplay* display, TouchMode touchMode) : display_(display), touchMode_(touchMode) {}
    ~TouchOutput() { release(); }

    void change(TouchMode mode) {
        release();
        display_->setTouchMode(mode);
        touchMode_ = mode;
    }

    void submit(const AddiTouchFrame& frame) {
        lastInput_ = Clock::now();
        for (unsigned i = 0; i < frame.count; ++i) {
            const auto& contact = frame.contacts[i];
            auto& active = slots_[contact.id];
            if (contact.phase == 1) {
                if (touchMode_ == TouchMode::pointer && std::ranges::any_of(slots_, &Slot::down)) continue;
                active = {true, contact.x, contact.y};
                if (touchMode_ == TouchMode::native) display_->touch(contact.id, 1, contact.x, contact.y);
            } else if (active.down) {
                const bool moved = contact.x != active.x || contact.y != active.y;
                if (touchMode_ == TouchMode::pointer && press_.needsDown(contact.phase == 3, moved)) {
                    display_->touch(contact.id, 1, active.x, active.y);
                    press_.down();
                }
                if (moved) {
                    display_->touch(contact.id, 2, contact.x, contact.y);
                    active.x = contact.x;
                    active.y = contact.y;
                }
                if (contact.phase == 3) {
                    display_->touch(contact.id, 3);
                    press_.up();
                    active.down = false;
                }
            }
        }
        display_->finishTouchFrame();
    }

    void heartbeat() { lastInput_ = Clock::now(); }
    void expire() {
        if (Clock::now() - lastInput_ >= 500ms) release();
    }

    void release() noexcept {
        if (!display_) return;
        for (unsigned i = 0; i < slots_.size(); ++i) {
            if (!slots_[i].down) continue;
            try {
                if (touchMode_ == TouchMode::native || press_.pressed()) display_->touch(i, 3);
                press_.up();
                slots_[i].down = false;
            } catch (const std::exception&) {
                // Mutter also releases session-owned touches when the session stops.
            }
        }
        try {
            display_->finishTouchFrame();
        } catch (const std::exception&) {
            // Destroying the uinput device clears its active contacts.
        }
    }

private:
    struct Slot { bool down = false; unsigned short x = 0, y = 0; };
    std::array<Slot, 10> slots_{};
    PointerPress press_;
    VirtualDisplay* display_;
    TouchMode touchMode_;
    Clock::time_point lastInput_ = Clock::now();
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
void stream(Wire& wire, Status& state, const Settings& settings, std::uint64_t features, Cancel cancel, Publish publish) {
    const auto mode = state.mode;
    const SessionOptions options(settings, settings.transport, mode, features);
    state.controls = options.controls;
    state.automatic = options.automatic;
    state.receiverBuild = options.receiverBuild;
    state.temporarySupported = features & temporary_mode;
    state.temporary = options.flags & temporary_mode;
    state.pipeline = options.pipeline();
    state.targetMbps = options.targetMbps;
    state.adaptive = options.controls.quality == "auto" &&
        ((settings.transport == Transport::usb && options.pipeline()) || (options.flags & wifi_feedback));
    publish(state);
    const bool androidTouch = features & native_touch;
    const bool virtualDisplay = settings.output == virtualOutput;
    const auto touchMode = settings.touch && androidTouch && virtualDisplay ? settings.touchMode : TouchMode::off;
    DesktopVideo video(settings.output, mode, state.targetMbps, settings.encoder, touchMode);
    video.enableEco(options.controls.eco);
    auto* touch = video.touchscreen();
    state.connector = video.connector();
    if (touch) state.touchStatus = touchMode == TouchMode::native ?
        "Native touchscreen active on the addiDisplay monitor." : "Touch input active on the Android display. Pointer mode.";
    else if (!settings.touch) state.touchStatus = "Touch input is off.";
    else if (!virtualDisplay) state.touchStatus = "Touch input requires the GNOME Wayland virtual display.";
    else if (!androidTouch) state.touchStatus = "Update addiDisplay on Android to enable touch input.";
    else state.touchStatus = video.touchFailure();
    state.encoder = video.encoder().choice();
    state.encoderFallback = video.encoder().fallback();
    if (cancel()) return;
    state.liveTouch = touch && options.shared && (features & live_touch_hello) && (features & touch_ack_hello);
    state.touchState = touch ? static_cast<unsigned>(touchMode) : 0;
    const auto touchFlags = (touch ? native_touch : 0) | (state.liveTouch ? live_touch_config | touch_ack_config : 0);
    const auto config = options.configuration(mode, video.encoder().configuration(), touchFlags);
    const auto session = state.session = static_cast<std::uint64_t>(Clock::now().time_since_epoch().count());
    unsigned sequence = 1;
    wire.send(Type::config, config, session, sequence++);
    const auto configured = Clock::now();
    auto sendTouch = [&](unsigned value) {
        const std::uint8_t selection = value & 3u;
        wire.send(Type::capabilities, {&selection, 1}, session, sequence++, touchRevision(value));
    };

    struct Report { WifiFeedback feedback; Clock::time_point received; };
    std::mutex reportMutex;
    std::optional<Report> pendingReport;
    struct TouchNotice { unsigned value; std::string detail; };
    std::optional<TouchNotice> pendingTouch;
    std::atomic<bool> ready = false;
    std::atomic<bool> stopped = false;
    std::atomic<bool> touchFailed = false;
    std::string touchFailure;
    std::exception_ptr controlFailure;
    std::jthread control([&](std::stop_token stop) {
        TouchInput input(session, 1);
        TouchOutput output(touch, touchMode);
        GestureGate gesture;
        unsigned applied = state.touchState;
        if (state.liveTouch) gesture.switchOutput(touchRevision(applied));
        auto switchMode = [&] {
            const auto requested = settings.touchRequest->load();
            if (requested == applied) return;
            const auto mode = requested & 1u ? static_cast<TouchMode>(requested & 3u) : TouchMode::off;
            std::string detail;
            try {
                output.change(mode);
                applied = requested;
                detail = mode == TouchMode::pointer ? "Pointer mode is active." : mode == TouchMode::native ?
                    "Native touchscreen active on the addiDisplay monitor." : "Touch paused for this session.";
            } catch (const std::exception& error) {
                output.change(TouchMode::off);
                applied = requested & ~1u;
                auto expected = requested;
                settings.touchRequest->compare_exchange_strong(expected, applied);
                detail = error.what();
            }
            gesture.switchOutput(touchRevision(applied));
            std::lock_guard lock(reportMutex);
            pendingTouch = TouchNotice{applied, std::move(detail)};
        };
        unsigned feedbackSequence = 0;
        Clock::time_point lastFeedback{};
        auto poll = [&] {
            if (state.liveTouch && !touchFailed && !stop.stop_requested()) switchMode();
            if (touch && !touchFailed) output.expire();
            return stop.stop_requested();
        };
        try {
            while (true) {
                const auto header = wire.receiveHeader(poll, Clock::time_point::max());
                if (header.type == Type::stop && !header.payload_size) break;
                if (options.pipeline() && !ready && decoderReady(header, session)) {
                    ready = true;
                    continue;
                }
                if (options.feedback() && header.type == Type::stats) {
                    const auto size = WifiFeedback::payloadSize(options.metrics(), options.render(), options.pipeline());
                    if (header.payload_size != size) throw std::invalid_argument("Unexpected Android statistics size");
                    std::array<std::uint8_t, WifiFeedback::pipelineSize> bytes{};
                    auto payload = std::span(bytes).first(size);
                    wire.read(payload, poll, Clock::now() + 500ms);
                    const auto sample = readWifiFeedback(header, payload, session, feedbackSequence,
                                                         options.metrics(), options.render(), options.pipeline());
                    feedbackSequence = header.sequence;
                    const auto now = Clock::now();
                    if (now - lastFeedback >= 750ms) {
                        std::lock_guard lock(reportMutex);
                        pendingReport = Report{sample, now};
                        lastFeedback = now;
                    }
                    continue;
                }
                if (!touch || header.payload_size > max_touch_payload)
                    throw std::runtime_error("Unexpected Android control packet");
                std::array<std::uint8_t, max_touch_payload> bytes{};
                auto payload = std::span(bytes).first(header.payload_size);
                wire.read(payload, poll, Clock::now() + 500ms);
                if (stop.stop_requested()) break;
                if (state.liveTouch && header.type == Type::capabilities) {
                    const auto requested = input.acceptMode(header, payload);
                    auto previous = settings.touchRequest->load();
                    while (!settings.touchRequest->compare_exchange_weak(previous, ((previous & ~3u) + 4) | requested)) {}
                    continue;
                }
                const auto frame = input.accept(header, payload);
                if (touchFailed) continue;
                try {
                    if (header.type == Type::cancel) {
                        output.release();
                        gesture.cancel(header.timestamp_us);
                    }
                    if (state.liveTouch && !gesture.accept(input.any(), applied, settings.touchRequest->load())) continue;
                    if (header.type == Type::touch) output.submit(frame);
                    if (header.type == Type::heartbeat && input.any()) output.heartbeat();
                } catch (const std::exception& error) {
                    output.release();
                    touchFailure = error.what();
                    touchFailed = true;
                }
            }
        } catch (const Interrupted&) {
        } catch (...) {
            controlFailure = std::current_exception();
        }
        output.release();
        stopped = true;
    });

    if (options.pipeline()) {
        while (!ready && !cancel() && !stopped && Clock::now() - configured < 1s)
            std::this_thread::sleep_for(1ms);
    }
    auto micros = [](auto duration) -> std::uint64_t {
        return std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
    };
    state.decoderWaitMs = micros(Clock::now() - configured) / 1000;
    if (state.liveTouch && !stopped && !cancel()) sendTouch(state.touchState);
    FrameTimeline timeline(mode.fps);
    WifiQuality wireless(mode.width, state.targetMbps);
    UsbQuality usbQuality(state.targetMbps, options.controls.cap);
    const auto start = Clock::now();
    auto sampleStart = start, previousReport = start, lastFresh = start;
    DeliveryWindow window, sample;
    unsigned previousHostDrops = 0;
    std::uint64_t previousSlot = 0;
    while (!cancel() && !stopped && sequence < UINT32_MAX - 2) {
        std::this_thread::sleep_until(start + std::chrono::nanoseconds(timeline.deadlineNs()));
        if (cancel() || stopped) break;
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
        // Allow wakeup jitter within the current frame interval.
        const auto slack = 1000000000 / static_cast<std::int64_t>(mode.fps) - 1;
        const auto pts = timeline.take(std::max<std::int64_t>(0, elapsed - slack));
        const auto slot = (pts * mode.fps + 500000) / 1000000;
        if (slot > previousSlot + 1) state.dropped += static_cast<unsigned>(slot - previousSlot - 1);
        previousSlot = slot;
        double frameMs = 0;
        bool fresh = false;
        const auto captureStart = Clock::now();
        const auto data = video.frame(pts, frameMs, fresh);
        if (cancel() || stopped) break;
        const auto sendStart = Clock::now();
        if (fresh) lastFresh = sendStart;
        state.idle = options.controls.eco && sendStart - lastFresh >= 1s;
        if (!data.empty()) {
            wire.send(Type::video, data, session, sequence++, pts);
            const auto sendUs = micros(Clock::now() - sendStart);
            const auto encodeUs = static_cast<std::uint64_t>(frameMs * 1000);
            const auto total = micros(sendStart - captureStart);
            for (auto* stats : {&window, &sample}) {
                stats->record(fresh, encodeUs, sendUs, total - std::min(total, encodeUs), data.size(), 0, 0, 0);
                ++stats->encoderFrames;
            }
        }
        if (state.phase != Phase::streaming) {
            state.phase = Phase::streaming;
            state.detail = settings.output == virtualOutput ? "Drag a window onto your Android display." :
                "Sending X11 output " + settings.output + " to your Android display.";
            publish(state);
        }
        std::optional<Report> report;
        std::optional<TouchNotice> notice;
        {
            std::lock_guard lock(reportMutex);
            report = std::exchange(pendingReport, std::nullopt);
            notice = std::exchange(pendingTouch, std::nullopt);
        }
        if (notice) {
            state.touchStatus = notice->detail;
            state.touchState = notice->value;
            sendTouch(notice->value);
            publish(state);
        }
        if (report) {
            const auto& f = report->feedback;
            const auto elapsedUs = micros(report->received - start);
            const auto interval = micros(report->received - previousReport);
            const auto hostDrops = counterDelta(state.dropped, previousHostDrops);
            const auto drops = counterDelta(f.drops, state.feedback.drops);
            state.missed = counterDelta(f.missed, state.feedback.missed);
            state.newDrops = hostDrops + drops;
            state.feedback = f;
            state.renderUs = f.renderRoundTripUs(elapsedUs);
            state.renderedFps = f.renderedMilliFps / 1000.0;
            ++state.feedbackCount;
            window.idle = state.idle;
            window.captureAgeUs = micros(report->received - lastFresh);
            if (options.pipeline())
                state.diagnosis = diagnose(window, f, mode.fps, interval, elapsedUs < 2000000,
                                           hostDrops, drops, state.missed);
            if (state.adaptive) {
                const unsigned next = settings.transport == Transport::usb ?
                    usbQuality.update(state.targetMbps, mode.fps, window, f, interval, elapsedUs < 3000000,
                                      state.newDrops, state.missed, state.renderUs) :
                    wireless.update(state.targetMbps, mode.fps, f.renderedMilliFps,
                                    f.arrivalDelayMs, f.renderGapMs, f.preset == 3);
                if (next != state.targetMbps) {
                    if (video.changeBitrate(next)) state.targetMbps = next;
                    else {
                        state.adaptive = false;
                        state.encoderFallback += " Live bitrate adjustment unavailable. Keeping the current target.";
                    }
                }
            }
            previousHostDrops = state.dropped;
            previousReport = report->received;
            window = {};
            publish(state);
        }
        const auto now = Clock::now();
        const auto seconds = std::chrono::duration<double>(now - sampleStart).count();
        if (seconds >= 1.0 && sample.sent) {
            if (touchFailed) state.touchStatus = touchFailure + ". Reconnect to retry touch.";
            state.sentFps = sample.sent / seconds;
            state.captureFps = sample.fresh / seconds;
            state.encodeMs = sample.encodeUs / (sample.sent * 1000.0);
            state.sendMs = sample.sendUs / (sample.sent * 1000.0);
            state.captureMs = sample.copyUs / (sample.sent * 1000.0);
            state.mbps = sample.bytes * 8 / seconds / 1e6;
            if (now - previousReport >= 3s) {
                state.renderedFps = -1;
                state.renderUs = 0;
                state.diagnosis = "unknown";
            }
            if (options.metrics()) {
                const unsigned encoderId = state.encoder == EncoderChoice::nvencFast ? 1 :
                                           state.encoder == EncoderChoice::nvencQuality ? 2 : 0;
                wire.send(Type::stats, hostSample(state.sentFps, state.captureFps, state.encodeMs, state.sendMs,
                                                  state.mbps, state.dropped, encoderId), session, sequence++);
            }
            ++state.sample;
            publish(state);
            sampleStart = now;
            sample = {};
        }
    }
    control.request_stop();
    control.join();
    if (controlFailure) std::rethrow_exception(controlFailure);
    wire.send(Type::stop);
}

void reportError(Wire& wire, std::string_view message) {
    try {
        wire.send(Type::error, {reinterpret_cast<const std::uint8_t*>(message.data()),
                                std::min<std::size_t>(message.size(), 1024)});
    } catch (const std::exception&) {}
}

std::string waitingFor(Transport transport) {
    switch (transport) {
    case Transport::adb: return "Connect Android with a USB data cable and enable USB debugging.";
    case Transport::wifi: return "Open addiDisplay on Android, select Wi-Fi and pair or reconnect to this PC.";
    case Transport::usb: return "Connect an Android device using a USB data cable.";
    }
    return {};
}

template<class Cancel, class Publish>
void networkSession(StreamSocket& socket, Status state, const Settings& settings, std::string_view token,
                    Cancel cancel, Publish publish) {
    Wire wire(socket);
    bool paired = false;
    try {
        std::uint64_t features = 0;
        state.mode = wire.hello(token, settings, cancel, features);
        paired = true;
        state.phase = Phase::pairing;
        state.detail = "Starting the HEVC encoder.";
        stream(wire, state, settings, features, cancel, publish);
    } catch (const Interrupted&) {
    } catch (const PairingTimeout&) {
    } catch (const NetworkError&) {
        // Android closed the socket or the transport stopped delivering data.
    } catch (const std::exception& error) {
        if (paired && !cancel()) {
            reportError(wire, error.what());
            state.phase = Phase::error;
            state.detail = error.what();
            publish(state);
            for (int i = 0; i < 15 && !cancel(); ++i) std::this_thread::sleep_for(100ms);
        }
    }
}

std::string adbWaiting(const AdbDevices& list, std::string_view serial) {
    const auto matches = [&](std::string_view state) {
        return std::ranges::any_of(list.devices, [&](const auto& device) {
            return (serial.empty() || serial == device.serial) && device.state == state;
        });
    };
    if (matches("unauthorized")) return "Unlock Android and approve the USB debugging prompt.";
    if (matches("no permissions")) return "ADB cannot open the device. Install Android udev rules and reconnect.";
    if (matches("offline")) return "ADB reports the device offline. Reconnect the USB cable.";
    if (!serial.empty()) return "The selected ADB device is disconnected.";
    return waitingFor(Transport::adb);
}
}

Host::Host() : worker_([this](std::stop_token stop) { run(stop); }) {}
Host::~Host() = default;

void Host::start(Settings settings) {
    std::lock_guard lock(mutex_);
    settings.touchRequest = std::make_shared<std::atomic<unsigned>>(static_cast<unsigned>(settings.touchMode));
    settings_ = std::move(settings);
    enabled_ = true;
    ++revision_;
    wifiIdentity_.reset();
    status_ = {Phase::waiting, waitingFor(settings_.transport), {}};
}

bool Host::switchTouch(TouchMode mode) {
    std::lock_guard lock(mutex_);
    if (!enabled_ || !settings_.touch || status_.phase != Phase::streaming || !status_.liveTouch) return false;
    settings_.touchMode = mode;
    auto previous = settings_.touchRequest->load();
    while (!settings_.touchRequest->compare_exchange_weak(previous, ((previous & ~3u) + 4) | static_cast<unsigned>(mode))) {}
    return true;
}

void Host::pause(Transport transport) {
    std::lock_guard lock(mutex_);
    settings_.transport = transport;
    enabled_ = false;
    ++revision_;
    wifiIdentity_.reset();
    status_ = {Phase::paused, "Auto-connect paused. Select Connect to resume.", {}};
}

Status Host::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

AdbDevices Host::adbStatus() const {
    std::lock_guard lock(mutex_);
    return adbStatus_;
}

std::string Host::wifiPairingCode(const std::string& address) const {
    std::lock_guard lock(mutex_);
    return wifiIdentity_ && status_.wifiReady && status_.phase == Phase::waiting ? wifiIdentity_->pairingCode(address) : std::string{};
}

void Host::resetWifiPairing() {
    std::lock_guard lock(mutex_);
    if (settings_.transport != Transport::wifi || status_.resettingWifi) return;
    resetWifi_ = true;
    ++revision_;
    wifiIdentity_.reset();
    status_ = {enabled_ ? Phase::waiting : Phase::paused, "Resetting Wi-Fi pairing…", {}};
    status_.resettingWifi = true;
}

void Host::run(std::stop_token stop) {
    std::optional<Usb> link;
    std::optional<Wire> wire;
    std::string port, node, name, sessionToken;
    unsigned tokenRevision = 0;
    std::optional<unsigned> switchedRevision;
    while (!stop.stop_requested()) {
        Settings settings;
        unsigned revision;
        bool enabled, resetWifi;
        {
            std::lock_guard lock(mutex_);
            settings = settings_;
            revision = revision_;
            enabled = enabled_;
            resetWifi = std::exchange(resetWifi_, false);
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
        bool paired = false;
        Status state{Phase::waiting, waitingFor(settings.transport), {}};
        try {
            if (!enabled || settings.transport != Transport::usb) close();
            if (resetWifi) {
                try {
                    WifiIdentity::load(true);
                    state.detail = "Wi-Fi pairing reset. Scan a new pairing QR on Android.";
                    if (!enabled) publish({Phase::paused, "Wi-Fi pairing reset. Connect and pair Android again.", {}});
                } catch (const std::exception& error) {
                    std::lock_guard lock(mutex_);
                    if (revision == revision_) {
                        enabled_ = false;
                        status_ = {Phase::error, std::string("Could not reset Wi-Fi pairing. ") + error.what(), {}};
                    }
                    continue;
                }
            }
            auto scanAdb = [&] {
                auto devices = adbDevices();
                std::lock_guard lock(mutex_);
                if (revision == revision_) adbStatus_ = devices;
                return devices;
            };
            if (!enabled) {
                if (settings.transport == Transport::adb) scanAdb();
                wait(settings.transport == Transport::adb ? 1s : 200ms);
                continue;
            }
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

            if (settings.transport == Transport::wifi) {
                auto identity = WifiIdentity::load();
                WifiServer wifi(identity, sessionToken, settings.divisor, settings.fps);
                {
                    std::lock_guard lock(mutex_);
                    if (revision == revision_) wifiIdentity_ = identity;
                }
                state.wifiReady = true;
                while (!cancel()) {
                    state.wifiDiscovery = wifi.discoveryReady();
                    publish(state);
                    if (auto client = wifi.take(); client.socket) {
                        auto connected = state;
                        connected.device = std::move(client.name);
                        networkSession(*client.socket, connected, settings, sessionToken, cancel, publish);
                        state.detail = waitingFor(Transport::wifi);
                    } else wait(100ms);
                }
                continue;
            }

            if (settings.transport == Transport::adb) {
                const auto list = scanAdb();
                if (cancel()) continue;
                if (!list.error.empty()) throw std::runtime_error(list.error);
                const auto available = [&](const AdbDevice& device) {
                    return device.authorized() && (settings.port.empty() || device.serial == settings.port);
                };
                const auto count = std::ranges::count_if(list.devices, available);
                if (count != 1) {
                    state.detail = count > 1 ? "Choose an authorized ADB device in Device details." : adbWaiting(list, settings.port);
                    publish(state);
                    wait(800ms);
                    continue;
                }
                const auto& device = *std::ranges::find_if(list.devices, available);
                state.device = device.name;
                state.port = device.serial;
                state.phase = Phase::pairing;
                state.detail = "Setting up ADB reverse forwarding and opening addiDisplay on Android.";
                publish(state);
                TcpListener listener(adbPort, true);
                AdbReverse reverse(device.serial);
                if (!cancel()) reverse.launch(sessionToken, settings.divisor, settings.fps, settings.temporary);
                state.phase = Phase::waiting;
                state.detail = "Unlock Android and keep addiDisplay open. Waiting for the ADB stream.";
                publish(state);
                auto checkAt = Clock::now() + 1s;
                while (!cancel()) {
                    if (auto socket = listener.accept(100ms)) {
                        networkSession(*socket, state, settings, sessionToken, cancel, publish);
                        publish(state);
                    }
                    if (Clock::now() >= checkAt && !cancel()) {
                        const auto current = scanAdb();
                        if (current.error.empty() && std::ranges::none_of(current.devices, [&](const auto& candidate) {
                            return candidate.serial == device.serial && candidate.authorized();
                        })) break;
                        checkAt = Clock::now() + 1s;
                    }
                }
                continue;
            }

            const auto devices = usbDevices();
            const UsbDevice* device = nullptr;
            const bool justSwitched = std::exchange(switchedRevision, std::nullopt) == revision;
            const auto& desiredPort = settings.port.empty() && (link || justSwitched) ? port : settings.port;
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
            state.port = device->port;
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
                    if (switched) switchedRevision = revision;
                    continue;
                }
                link->claimAccessory();
                wire.emplace(*link);
            }
            std::uint64_t features = 0;
            state.usbSpeed = device->speed;
            state.mode = wire->hello(sessionToken, settings, cancel, features);
            paired = true;
            state.detail = "Starting the HEVC encoder.";
            stream(*wire, state, settings, features, cancel, publish);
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
            if (paired && !cancel()) reportError(*wire, error.what());
            close();
            publish({Phase::error, error.what(), state.device});
            wait(2s);
        }
    }
}
}
