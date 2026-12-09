#pragma once
#include "touch.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace addi {
class PointerTouch final : public TouchOutput {
    using Clock = std::chrono::steady_clock;
    HMONITOR monitor_;
    std::wstring displayName_;
    std::optional<unsigned> contact_;
    Clock::time_point lastInput_{};
    std::mutex lock_;
    std::condition_variable_any changed_;
    std::jthread watchdog_;

    RECT monitorBounds() const {
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor_, &info) || displayName_ != info.szDevice)
            throw std::runtime_error("The addiDisplay monitor changed. Reconnect to resume pointer input.");
        return info.rcMonitor;
    }

    static LONG absoluteCoordinate(LONG pixel, LONG origin, int extent) {
        if (extent <= 0 || pixel < origin || pixel - origin >= extent)
            throw std::runtime_error("The Windows display layout changed. Reconnect to resume pointer input.");
        // Target the center of the pixel in SendInput's 0–65535 coordinate space.
        return static_cast<LONG>((2LL * (pixel - origin) + 1) * 65536 / (2LL * extent));
    }

    static void inject(DWORD flags, LONG x = 0, LONG y = 0) {
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dx = x;
        input.mi.dy = y;
        input.mi.dwFlags = flags;
        if (SendInput(1, &input, sizeof(input)) != 1)
            throw std::runtime_error("Windows could not send pointer input (error " + std::to_string(GetLastError()) + ").");
    }

    void release() {
        if (!contact_) return;
        inject(MOUSEEVENTF_LEFTUP);
        contact_.reset();
    }

    void watch(std::stop_token stop) {
        using namespace std::chrono_literals;
        std::unique_lock lock(lock_);
        while (!stop.stop_requested()) {
            changed_.wait_for(lock, stop, 50ms, [] { return false; });
            if (stop.stop_requested() || !contact_ || Clock::now() - lastInput_ < 500ms) continue;
            try { release(); }
            catch (const std::exception&) {
                // Retry if Windows temporarily blocks input during a desktop switch.
            }
        }
    }

public:
    PointerTouch(HMONITOR monitor, const std::wstring& displayName) : monitor_(monitor), displayName_(displayName) {
        checkTouchDesktop();
        (void)monitorBounds();
        watchdog_ = std::jthread([this](std::stop_token stop) { watch(stop); });
    }

    ~PointerTouch() override {
        watchdog_.request_stop();
        watchdog_.join();
        try { release(); } catch (const std::exception&) {}
    }

    void submit(AddiTouchFrame& frame) override {
        std::lock_guard lock(lock_);
        lastInput_ = Clock::now();
        for (const auto& contact : std::span(frame.contacts).first(frame.count)) {
            if (contact_ ? contact.id != *contact_ : contact.phase != 1) continue;
            checkTouchDesktop();
            const auto bounds = monitorBounds();
            const auto x = bounds.left + MulDiv(contact.x, bounds.right - bounds.left - 1, 65535);
            const auto y = bounds.top + MulDiv(contact.y, bounds.bottom - bounds.top - 1, 65535);
            DWORD action = contact.phase == 1 ? MOUSEEVENTF_LEFTDOWN :
                contact.phase == 3 ? MOUSEEVENTF_LEFTUP : 0;
            inject(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | action,
                absoluteCoordinate(x, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_CXVIRTUALSCREEN)),
                absoluteCoordinate(y, GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN)));
            if (contact.phase == 1) contact_ = contact.id;
            if (contact.phase == 3) contact_.reset();
            return;
        }
    }

    void heartbeat() override {
        std::lock_guard lock(lock_);
        lastInput_ = Clock::now();
    }

    void cancel() override {
        std::lock_guard lock(lock_);
        release();
    }
};
}
