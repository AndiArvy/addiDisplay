// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#include "../linux/monitor-layout.hpp"
#include "../linux/virtual-display.hpp"
#include <gio/gio.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

using namespace addi::linux_host;

namespace {
using Point = std::pair<int, int>;
Point offset(const std::string& name) {
    const auto service = "org.gnome.Mutter.DisplayConfig";
    auto* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    auto* state = g_dbus_connection_call_sync(bus, service, "/org/gnome/Mutter/DisplayConfig", service, "GetCurrentState",
        nullptr, nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, 1500, nullptr, nullptr);
    if (!state) throw std::runtime_error("Failed to read headless display state");
    auto* screens = g_variant_get_child_value(state, 2);
    if (g_variant_n_children(screens) != 2) throw std::runtime_error("Expected two headless displays");
    Point result{};
    for (int i = 0; i < 2; ++i) {
        auto* screen = g_variant_get_child_value(screens, i);
        auto* members = g_variant_get_child_value(screen, 5);
        auto* output = g_variant_get_child_value(members, 0);
        const char* connector;
        g_variant_get_child(output, 0, "&s", &connector);
        int sign = name == connector ? 1 : -1;
        int x, y;
        g_variant_get_child(screen, 0, "i", &x);
        g_variant_get_child(screen, 1, "i", &y);
        result.first += sign * x;
        result.second += sign * y;
        g_variant_unref(output);
        g_variant_unref(members);
        g_variant_unref(screen);
    }
    g_variant_unref(screens);
    g_variant_unref(state);
    g_object_unref(bus);
    return result;
}
}

int main() {
    const char* session = std::getenv("WAYLAND_DISPLAY");
    if (!session || std::string_view(session) != "addi-test") throw std::runtime_error("Requires the test compositor");
    VirtualDisplay display({640, 480, 1, 60, 640, 480}, TouchMode::off);
    const auto& name = display.connector();
    if (name.empty()) throw std::runtime_error("Virtual connector not identified");
    const auto original = offset(name);
    const Point expected[] = {{1024, 0}, {-640, 0}, {0, -480}, {0, 768}};
    for (int i = 0; i < 4; ++i) {
        LayoutPreview change(name, static_cast<Position>(i));
        if (offset(name) != expected[i]) throw std::runtime_error("Wrong virtual monitor placement");
        change.revert();
        if (offset(name) != original) throw std::runtime_error("Original layout was not restored");
    }
    std::cout << "Virtual display placement and rollback passed in all four directions\n";
}
