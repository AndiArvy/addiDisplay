// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#include "native-touch.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <gio/gio.h>
#include <libudev.h>
#include <linux/uinput.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <vector>

namespace addi::linux_host {
namespace {
using namespace std::chrono_literals;
constexpr unsigned short vendor = 0xad01, product = 0x0001;
constexpr auto mappingPath = "/org/gnome/desktop/peripherals/touchscreens/ad01:0001/";
constexpr auto schemaName = "org.gnome.desktop.peripherals.touchscreen";

void checked(int result, const char* operation) {
    if (result < 0) throw std::system_error(errno, std::generic_category(), operation);
}

void awaitTouchDevice(int fd) {
    char sysname[64]{};
    checked(ioctl(fd, UI_GET_SYSNAME(sizeof sysname), sysname), "Identify the Linux touchscreen device");
    const std::unique_ptr<udev, decltype(&udev_unref)> context(udev_new(), udev_unref);
    if (!context) throw std::runtime_error("Connect to Linux device discovery");
    const std::unique_ptr<udev_device, decltype(&udev_device_unref)> parent(
        udev_device_new_from_subsystem_sysname(context.get(), "input", sysname), udev_device_unref);
    if (!parent) throw std::runtime_error("Find the Linux touchscreen device");

    const auto deadline = std::chrono::steady_clock::now() + 2s;
    do {
        const std::unique_ptr<udev_enumerate, decltype(&udev_enumerate_unref)> devices(
            udev_enumerate_new(context.get()), udev_enumerate_unref);
        if (!devices) throw std::runtime_error("Enumerate Linux input devices");
        udev_enumerate_add_match_parent(devices.get(), parent.get());
        udev_enumerate_add_match_sysname(devices.get(), "event*");
        udev_enumerate_add_match_property(devices.get(), "ID_INPUT_TOUCHSCREEN", "1");
        udev_enumerate_scan_devices(devices.get());
        if (udev_enumerate_get_list_entry(devices.get())) return;
        std::this_thread::sleep_for(20ms);
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("Linux did not register the virtual touchscreen");
}
}

struct NativeTouchscreen::State {
    struct Slot { bool down = false; unsigned trackingId = 0; int x = 0, y = 0; };
    std::array<Slot, 10> slots{};
    std::vector<input_event> events{{}};
    int fd = -1, maxX = 0, maxY = 0;
    unsigned nextTrackingId = 0;
    bool created = false, down = false;
    GSettings* settings = nullptr;
    GVariant* original = nullptr;
    GVariant* mapping = nullptr;

    ~State() {
        destroy();
        if (settings && mapping) {
            auto* current = g_settings_get_user_value(settings, "output");
            if (current && g_variant_equal(current, mapping)) {
                if (original) g_settings_set_value(settings, "output", original);
                else g_settings_reset(settings, "output");
                g_settings_sync();
            }
            if (current) g_variant_unref(current);
        }
        if (original) g_variant_unref(original);
        if (mapping) g_variant_unref(mapping);
        if (settings) g_object_unref(settings);
        if (fd >= 0) close(fd);
    }

    void destroy() {
        if (created) ioctl(fd, UI_DEV_DESTROY);
        created = false;
    }

    void axis(unsigned short code, int maximum, int resolution = 0) {
        uinput_abs_setup axis{};
        axis.code = code;
        axis.absinfo.maximum = maximum;
        axis.absinfo.resolution = resolution;
        checked(ioctl(fd, UI_ABS_SETUP, &axis), "Configure the Linux touchscreen axis");
    }

    void emit(unsigned short type, unsigned short code, int value) {
        events.push_back({{}, type, code, value});
    }
};

NativeTouchscreen::NativeTouchscreen(const MonitorId& monitor, const RequestedMode& mode)
    : state_(std::make_unique<State>()) {
    auto& s = *state_;
    s.fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (s.fd < 0 && (errno == ENOENT || errno == EACCES || errno == EPERM))
        throw std::runtime_error("Native touchscreen needs write access to /dev/uinput. See the Linux setup guide.");
    checked(s.fd, "Open /dev/uinput");
    if (flock(s.fd, LOCK_EX | LOCK_NB) != 0) {
        if (errno == EWOULDBLOCK) throw std::runtime_error("Another addiDisplay native touchscreen is active");
        checked(-1, "Reserve the addiDisplay touchscreen");
    }

    auto* source = g_settings_schema_source_get_default();
    auto* schema = source ? g_settings_schema_source_lookup(source, schemaName, true) : nullptr;
    if (!schema) throw std::runtime_error("GNOME touchscreen settings are unavailable");
    s.settings = g_settings_new_full(schema, nullptr, mappingPath);
    g_settings_schema_unref(schema);
    s.original = g_settings_get_user_value(s.settings, "output");
    const char* id[] = {monitor[0].c_str(), monitor[1].c_str(), monitor[2].c_str()};
    s.mapping = g_variant_ref_sink(g_variant_new_strv(id, 3));
    if (!g_settings_set_value(s.settings, "output", s.mapping))
        throw std::runtime_error("GNOME touchscreen output mapping is locked");
    g_settings_sync();

    checked(ioctl(s.fd, UI_SET_EVBIT, EV_KEY), "Enable Linux touchscreen buttons");
    checked(ioctl(s.fd, UI_SET_KEYBIT, BTN_TOUCH), "Enable Linux touchscreen contact");
    checked(ioctl(s.fd, UI_SET_EVBIT, EV_ABS), "Enable Linux touchscreen coordinates");
    checked(ioctl(s.fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT), "Enable direct Linux touch input");
    s.maxX = mode.width - 1;
    s.maxY = mode.height - 1;
    s.axis(ABS_X, s.maxX, 10);
    s.axis(ABS_Y, s.maxY, 10);
    s.axis(ABS_MT_SLOT, s.slots.size() - 1);
    s.axis(ABS_MT_TRACKING_ID, 65535);
    s.axis(ABS_MT_POSITION_X, s.maxX, 10);
    s.axis(ABS_MT_POSITION_Y, s.maxY, 10);

    uinput_setup setup{};
    setup.id = {BUS_VIRTUAL, vendor, product, 1};
    constexpr char name[] = "addiDisplay Virtual Touchscreen";
    std::copy(std::begin(name), std::end(name), setup.name);
    checked(ioctl(s.fd, UI_DEV_SETUP, &setup), "Configure the Linux touchscreen");
    checked(ioctl(s.fd, UI_DEV_CREATE), "Create the Linux touchscreen");
    s.created = true;
    awaitTouchDevice(s.fd);
}

NativeTouchscreen::~NativeTouchscreen() = default;

void NativeTouchscreen::contact(unsigned slot, unsigned phase, unsigned short x, unsigned short y) {
    auto& s = *state_;
    if (!s.created) return;
    auto& active = s.slots[slot];
    s.emit(EV_ABS, ABS_MT_SLOT, slot);
    if (phase == 3) {
        s.emit(EV_ABS, ABS_MT_TRACKING_ID, -1);
        active.down = false;
        return;
    }
    if (phase == 1) {
        // Ten contacts can be active, so do not recycle a tracking ID still in use.
        do {
            s.nextTrackingId = (s.nextTrackingId + 1) & 65535;
        } while (std::ranges::any_of(s.slots, [&](const auto& other) {
            return other.down && other.trackingId == s.nextTrackingId;
        }));
        active.trackingId = s.nextTrackingId;
        active.down = true;
        s.emit(EV_ABS, ABS_MT_TRACKING_ID, active.trackingId);
    }
    active.x = (x * static_cast<unsigned>(s.maxX) + 32767) / 65535;
    active.y = (y * static_cast<unsigned>(s.maxY) + 32767) / 65535;
    s.emit(EV_ABS, ABS_MT_POSITION_X, active.x);
    s.emit(EV_ABS, ABS_MT_POSITION_Y, active.y);
}

void NativeTouchscreen::flush() {
    auto& s = *state_;
    if (!s.created || s.events.size() == 1) return;
    const auto primary = std::ranges::find_if(s.slots, &State::Slot::down);
    const bool down = primary != s.slots.end();
    if (down) {
        s.emit(EV_ABS, ABS_X, primary->x);
        s.emit(EV_ABS, ABS_Y, primary->y);
    }
    s.emit(EV_SYN, SYN_REPORT, 0);
    // If BTN_TOUCH changes, evdev expects it before the absolute coordinates.
    std::size_t first = 1;
    if (s.down != down) {
        s.events[0] = {{}, EV_KEY, BTN_TOUCH, down};
        first = 0;
    }
    const auto bytes = (s.events.size() - first) * sizeof(input_event);
    ssize_t written;
    do {
        written = write(s.fd, s.events.data() + first, bytes);
    } while (written < 0 && errno == EINTR);
    if (written != static_cast<ssize_t>(bytes)) {
        const int error = written < 0 ? errno : EIO;
        s.destroy();
        throw std::system_error(error, std::generic_category(), "Send native touch");
    }
    s.down = down;
    s.events.resize(1);
}

}
