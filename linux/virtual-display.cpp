// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include "virtual-display.hpp"
#include "native-touch.hpp"

#include <algorithm>
#include <chrono>
#include <gio/gio.h>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>
#include <linux/input-event-codes.h>
#include <string>
#include <thread>
#include <vector>

namespace addi::linux_host {
namespace {
using namespace std::chrono_literals;
constexpr auto service = "org.gnome.Mutter.ScreenCast";
constexpr auto root = "/org/gnome/Mutter/ScreenCast";
constexpr auto sessionInterface = "org.gnome.Mutter.ScreenCast.Session";
constexpr auto streamInterface = "org.gnome.Mutter.ScreenCast.Stream";
constexpr auto remoteService = "org.gnome.Mutter.RemoteDesktop";
constexpr auto remoteRoot = "/org/gnome/Mutter/RemoteDesktop";
constexpr auto remoteInterface = "org.gnome.Mutter.RemoteDesktop.Session";
constexpr auto propertiesInterface = "org.freedesktop.DBus.Properties";
constexpr auto displayService = "org.gnome.Mutter.DisplayConfig";
constexpr auto displayPath = "/org/gnome/Mutter/DisplayConfig";
constexpr guint pointerDevice = 2;

void checkError(const char* operation, GError* error) {
    if (!error) return;
    std::string message = std::string(operation) + ": " + error->message;
    g_error_free(error);
    throw std::runtime_error(message);
}

void checkDisplayBackend(GDBusConnection* bus) {
    auto* reply = g_dbus_connection_call_sync(bus, displayService, displayPath,
        displayService, "GetCurrentState", nullptr, nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, 1500, nullptr, nullptr);
    if (!reply) return;
    auto* properties = g_variant_get_child_value(reply, g_variant_n_children(reply) - 1);
    const gchar* renderer = nullptr;
    const bool xorg = g_variant_lookup(properties, "renderer", "&s", &renderer) &&
                      std::string_view(renderer) == "xrandr";
    g_variant_unref(properties);
    g_variant_unref(reply);
    if (xorg) throw std::runtime_error("The active GNOME session is Xorg. Sign in to Ubuntu on Wayland for a virtual display.");
}

struct VirtualMonitor {
    std::string connector;
    MonitorId id;
};

std::vector<VirtualMonitor> activeVirtualMonitors(GVariant* state) {
    std::vector<VirtualMonitor> result;
    auto* logical = g_variant_get_child_value(state, 2);
    for (gsize i = 0; i < g_variant_n_children(logical); ++i) {
        auto* monitor = g_variant_get_child_value(logical, i);
        auto* members = g_variant_get_child_value(monitor, 5);
        GVariantIter outputs;
        g_variant_iter_init(&outputs, members);
        const char *connector, *vendor, *product, *serial;
        while (g_variant_iter_next(&outputs, "(&s&s&s&s)", &connector, &vendor, &product, &serial)) {
            if (std::string_view(connector).starts_with("Meta-"))
                result.push_back({connector, {vendor, product, serial}});
        }
        g_variant_unref(members);
        g_variant_unref(monitor);
    }
    g_variant_unref(logical);
    return result;
}
}

struct VirtualDisplay::State {
    GMainContext* context = g_main_context_new();
    GDBusConnection* bus = nullptr;
    std::string session, stream, remoteSession;
    VirtualMonitor monitor;
    RequestedMode mode{};
    std::unique_ptr<NativeTouchscreen> touchscreen;
    unsigned width = 0, height = 0;
    guint streamSignal = 0, closeSignal = 0;
    guint node = 0;
    bool closed = false;
    GstElement* pipeline = nullptr;
    GstAppSink* sink = nullptr;
    GstVideoFrame mapped{};
    bool hasFrame = false;

    State() { g_main_context_push_thread_default(context); }
    ~State() {
        touchscreen.reset();
        if (hasFrame) gst_video_frame_unmap(&mapped);
        if (pipeline) gst_element_set_state(pipeline, GST_STATE_NULL);
        if (sink) gst_object_unref(sink);
        if (pipeline) gst_object_unref(pipeline);
        if (bus) {
            if (streamSignal) g_dbus_connection_signal_unsubscribe(bus, streamSignal);
            if (closeSignal) g_dbus_connection_signal_unsubscribe(bus, closeSignal);
            if (!remoteSession.empty() || !session.empty()) {
                const bool remote = !remoteSession.empty();
                const auto& path = remote ? remoteSession : session;
                auto* reply = g_dbus_connection_call_sync(bus, remote ? remoteService : service,
                    path.c_str(), remote ? remoteInterface : sessionInterface, "Stop",
                    nullptr, nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, 1000, nullptr, nullptr);
                if (reply) g_variant_unref(reply);
            }
            g_object_unref(bus);
        }
        g_main_context_pop_thread_default(context);
        g_main_context_unref(context);
    }

    GVariant* call(const char* destination, const char* path, const char* interface, const char* method,
                   GVariant* args, const GVariantType* resultType, int timeoutMs = 1800) {
        GError* error = nullptr;
        auto* result = g_dbus_connection_call_sync(bus, destination, path, interface, method, args,
            resultType, G_DBUS_CALL_FLAGS_NO_AUTO_START, timeoutMs, nullptr, &error);
        checkError(method, error);
        return result;
    }

    std::string createPath(const char* destination, const char* path, const char* interface, const char* method,
                           GVariant* args = nullptr) {
        auto* reply = call(destination, path, interface, method, args, G_VARIANT_TYPE("(o)"));
        const char* value = nullptr;
        g_variant_get(reply, "(&o)", &value);
        std::string response = value;
        g_variant_unref(reply);
        return response;
    }

    GVariant* property(const char* path, const char* interface, const char* name) {
        auto* reply = call(remoteService, path, propertiesInterface, "Get",
            g_variant_new("(ss)", interface, name), G_VARIANT_TYPE("(v)"));
        GVariant* value = nullptr;
        g_variant_get(reply, "(v)", &value);
        g_variant_unref(reply);
        return value;
    }

    std::vector<VirtualMonitor> virtualMonitors() {
        const std::unique_ptr<GVariant, decltype(&g_variant_unref)> reply(
            call(displayService, displayPath, displayService, "GetCurrentState", nullptr,
                 G_VARIANT_TYPE("(ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv})")), g_variant_unref);
        return activeVirtualMonitors(reply.get());
    }

    void dispatch() {
        while (g_main_context_iteration(context, false)) {}
        if (closed) throw std::runtime_error("GNOME closed the virtual display session");
    }

    void checkPipeline() {
        auto* messages = gst_element_get_bus(pipeline);
        auto* message = gst_bus_pop_filtered(messages, GstMessageType(GST_MESSAGE_ERROR | GST_MESSAGE_EOS));
        gst_object_unref(messages);
        if (!message) return;
        GError* error = nullptr;
        if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) gst_message_parse_error(message, &error, nullptr);
        gst_message_unref(message);
        checkError("Capture GNOME virtual display", error);
        throw std::runtime_error("GNOME virtual display stream ended");
    }

    bool pull(GstClockTime wait) {
        dispatch();
        checkPipeline();
        auto* sample = gst_app_sink_try_pull_sample(sink, wait);
        if (!sample) return false;
        if (hasFrame) gst_video_frame_unmap(&mapped);
        GstVideoInfo info{};
        hasFrame = gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) &&
                   GST_VIDEO_INFO_FORMAT(&info) == GST_VIDEO_FORMAT_BGRx &&
                   gst_video_frame_map(&mapped, &info, gst_sample_get_buffer(sample), GST_MAP_READ);
        gst_sample_unref(sample);
        if (!hasFrame) throw std::runtime_error("Could not map the GNOME virtual display frame");
        return true;
    }
};

VirtualDisplay::VirtualDisplay(const RequestedMode& mode, TouchMode touch) : state_(std::make_unique<State>()) {
    auto& s = *state_;
    s.width = mode.width;
    s.height = mode.height;
    GError* error = nullptr;
    if (!gst_init_check(nullptr, nullptr, &error)) checkError("Initialize GStreamer", error);
    s.bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    checkError("Open desktop session bus", error);
    checkDisplayBackend(s.bus);
    s.mode = mode;
    std::vector<VirtualMonitor> previousMonitors;
    bool monitorTracking = false;
    try {
        previousMonitors = s.virtualMonitors();
        monitorTracking = true;
    } catch (const std::exception&) {
        if (touch == TouchMode::native) throw;
    }

    GVariantBuilder properties;
    g_variant_builder_init(&properties, G_VARIANT_TYPE_VARDICT);
    if (touch != TouchMode::off) {
        auto* devices = s.property(remoteRoot, remoteService, "SupportedDeviceTypes");
        const bool supportsTouch = g_variant_is_of_type(devices, G_VARIANT_TYPE_UINT32) &&
            (g_variant_get_uint32(devices) & pointerDevice);
        g_variant_unref(devices);
        if (!supportsTouch) throw std::runtime_error("GNOME does not expose a virtual pointer");

        s.remoteSession = s.createPath(remoteService, remoteRoot, remoteService, "CreateSession");
        auto* id = s.property(s.remoteSession.c_str(), remoteInterface, "SessionId");
        if (!g_variant_is_of_type(id, G_VARIANT_TYPE_STRING)) {
            g_variant_unref(id);
            throw std::runtime_error("GNOME did not provide a remote desktop session ID");
        }
        g_variant_builder_add(&properties, "{sv}", "remote-desktop-session-id", id);
        g_variant_unref(id);
    }
    s.session = s.createPath(service, root, service, "CreateSession", g_variant_new("(a{sv})", &properties));
    g_variant_builder_init(&properties, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&properties, "{sv}", "cursor-mode", g_variant_new_uint32(1));
    s.stream = s.createPath(service, s.session.c_str(), sessionInterface, "RecordVirtual", g_variant_new("(a{sv})", &properties));
    s.streamSignal = g_dbus_connection_signal_subscribe(s.bus, service, streamInterface,
        "PipeWireStreamAdded", s.stream.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* params, gpointer data) {
            g_variant_get(params, "(u)", &static_cast<State*>(data)->node);
        }, &s, nullptr);
    s.closeSignal = g_dbus_connection_signal_subscribe(s.bus, service, sessionInterface,
        "Closed", s.session.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant*, gpointer data) {
            static_cast<State*>(data)->closed = true;
        }, &s, nullptr);
    g_variant_unref(!s.remoteSession.empty() ?
        s.call(remoteService, s.remoteSession.c_str(), remoteInterface, "Start", nullptr, G_VARIANT_TYPE_UNIT) :
        s.call(service, s.session.c_str(), sessionInterface, "Start", nullptr, G_VARIANT_TYPE_UNIT));
    auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!s.node && std::chrono::steady_clock::now() < deadline) {
        s.dispatch();
        if (!s.node) std::this_thread::sleep_for(10ms);
    }
    if (!s.node) throw std::runtime_error("GNOME did not start a PipeWire stream");

    // Mutter derives the virtual monitor refresh rate from max-framerate.
    // Individual PipeWire samples still arrive on damage and cursor updates.
    const auto pipeline = "pipewiresrc path=" + std::to_string(s.node) +
        " ! video/x-raw,format=BGRx,width=" + std::to_string(mode.width) +
        ",height=" + std::to_string(mode.height) +
        ",framerate=0/1,max-framerate=" + std::to_string(mode.fps) +
        "/1 ! appsink name=frames sync=false max-buffers=1 drop=true";
    s.pipeline = gst_parse_launch(pipeline.c_str(), &error);
    checkError("Create virtual monitor pipeline", error);
    s.sink = GST_APP_SINK(gst_bin_get_by_name(GST_BIN(s.pipeline), "frames"));
    if (gst_element_set_state(s.pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE)
        throw std::runtime_error("Start PipeWire capture");
    deadline = std::chrono::steady_clock::now() + 4s;
    while (!s.hasFrame && std::chrono::steady_clock::now() < deadline) s.pull(100 * GST_MSECOND);
    if (!s.hasFrame)
        throw std::runtime_error("No virtual monitor frames. Use a GNOME Wayland session with PipeWire enabled.");
    if (monitorTracking) {
        try {
            auto monitors = s.virtualMonitors();
            std::erase_if(monitors, [&](const auto& item) {
                return std::ranges::find(previousMonitors, item.connector, &VirtualMonitor::connector) != previousMonitors.end();
            });
            if (monitors.size() == 1) s.monitor = monitors.front();
        } catch (const std::exception&) {
            if (touch == TouchMode::native) throw;
        }
    }
    setTouchMode(touch);
}

VirtualDisplay::~VirtualDisplay() = default;

const std::string& VirtualDisplay::connector() const { return state_->monitor.connector; }

void VirtualDisplay::setTouchMode(TouchMode mode) {
    auto& s = *state_;
    if (mode == TouchMode::native) {
        if (s.monitor.connector.empty())
            throw std::runtime_error("Could not identify the addiDisplay monitor for touchscreen mapping");
        if (!s.touchscreen) s.touchscreen = std::make_unique<NativeTouchscreen>(s.monitor.id, s.mode);
    } else {
        if (mode == TouchMode::pointer && s.remoteSession.empty())
            throw std::runtime_error("No GNOME pointer session. Reconnect to enable pointer input.");
        s.touchscreen.reset();
    }
}

void VirtualDisplay::touch(unsigned slot, unsigned phase, unsigned short x, unsigned short y) {
    auto& s = *state_;
    if (s.touchscreen) {
        s.touchscreen->contact(slot, phase, x, y);
        return;
    }
    if (s.remoteSession.empty()) return;
    auto notify = [&](const char* method, GVariant* args) {
        g_variant_unref(s.call(remoteService, s.remoteSession.c_str(), remoteInterface, method, args,
                               G_VARIANT_TYPE_UNIT, 200));
    };
    if (phase != 3)
        notify("NotifyPointerMotionAbsolute", g_variant_new("(sdd)", s.stream.c_str(),
               x * (s.width - 1.0) / 65535.0, y * (s.height - 1.0) / 65535.0));
    if (phase != 2)
        notify("NotifyPointerButton", g_variant_new("(ib)", BTN_LEFT, phase == 1));
}

void VirtualDisplay::finishTouchFrame() {
    if (state_->touchscreen) state_->touchscreen->flush();
}

DesktopFrame VirtualDisplay::frame() {
    auto& s = *state_;
    const bool fresh = s.pull(0);
    return {static_cast<const std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&s.mapped, 0)),
            GST_VIDEO_FRAME_WIDTH(&s.mapped), GST_VIDEO_FRAME_HEIGHT(&s.mapped),
            GST_VIDEO_FRAME_PLANE_STRIDE(&s.mapped, 0), fresh};
}
}
