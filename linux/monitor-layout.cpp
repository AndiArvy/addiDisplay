// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

#include "monitor-layout.hpp"

#include <gio/gio.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <vector>

namespace addi::linux_host {
namespace {
constexpr auto service = "org.gnome.Mutter.DisplayConfig";
constexpr auto path = "/org/gnome/Mutter/DisplayConfig";
using Value = std::unique_ptr<GVariant, decltype(&g_variant_unref)>;

Value child(GVariant* parent, unsigned index) {
    return {g_variant_get_child_value(parent, index), g_variant_unref};
}

void check(GError* error) {
    if (!error) return;
    std::string detail = error->message;
    g_error_free(error);
    throw std::runtime_error(detail);
}

Value call(GDBusConnection* bus, const char* method, GVariant* input, const GVariantType* type) {
    GError* error = nullptr;
    auto* reply = g_dbus_connection_call_sync(bus, service, path, service, method, input, type,
                                              G_DBUS_CALL_FLAGS_NO_AUTO_START, 1800, nullptr, &error);
    check(error);
    return {reply, g_variant_unref};
}

struct Screen {
    std::string connector, mode;
    int x = 0, y = 0, width = 0, height = 0;
    double scale = 1;
    unsigned transform = 0;
    gboolean primary = false;
    bool operator==(const Screen&) const = default;
};

struct Layout {
    unsigned serial = 0;
    std::vector<Screen> screens;
};

Layout readLayout(GDBusConnection* bus) {
    const auto state = call(bus, "GetCurrentState", nullptr,
        G_VARIANT_TYPE("(ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv})"));
    Layout result;
    result.serial = g_variant_get_uint32(child(state.get(), 0).get());
    unsigned layoutMode = 1;
    g_variant_lookup(child(state.get(), 3).get(), "layout-mode", "u", &layoutMode);
    std::map<std::string, Screen> outputs;
    const auto physical = child(state.get(), 1);
    for (unsigned i = 0; i < g_variant_n_children(physical.get()); ++i) {
        const auto monitor = child(physical.get(), i);
        const auto spec = child(monitor.get(), 0);
        const auto modes = child(monitor.get(), 1);
        const auto properties = child(monitor.get(), 2);
        const char* connector;
        g_variant_get_child(spec.get(), 0, "&s", &connector);
        for (unsigned j = 0; j < g_variant_n_children(modes.get()); ++j) {
            const auto mode = child(modes.get(), j);
            gboolean active = false, underscan = false;
            g_variant_lookup(child(mode.get(), 6).get(), "is-current", "b", &active);
            if (!active) continue;
            g_variant_lookup(properties.get(), "is-underscanning", "b", &underscan);
            if (underscan) throw std::runtime_error("Use Arrange displays to preserve underscan settings.");
            const char* id;
            g_variant_get_child(mode.get(), 0, "&s", &id);
            auto& screen = outputs[connector];
            screen.connector = connector;
            screen.mode = id;
            g_variant_get_child(mode.get(), 1, "i", &screen.width);
            g_variant_get_child(mode.get(), 2, "i", &screen.height);
        }
    }
    const auto logical = child(state.get(), 2);
    for (unsigned i = 0; i < g_variant_n_children(logical.get()); ++i) {
        const auto monitor = child(logical.get(), i);
        const auto members = child(monitor.get(), 5);
        if (g_variant_n_children(members.get()) != 1)
            throw std::runtime_error("Select Join Displays in system settings before changing position.");
        const auto member = child(members.get(), 0);
        const char* connector;
        g_variant_get_child(member.get(), 0, "&s", &connector);
        if (!outputs.contains(connector)) throw std::runtime_error("The display layout changed. Try again.");
        auto screen = outputs.at(connector);
        g_variant_get_child(monitor.get(), 0, "i", &screen.x);
        g_variant_get_child(monitor.get(), 1, "i", &screen.y);
        g_variant_get_child(monitor.get(), 2, "d", &screen.scale);
        g_variant_get_child(monitor.get(), 3, "u", &screen.transform);
        g_variant_get_child(monitor.get(), 4, "b", &screen.primary);
        if (screen.transform & 1) std::swap(screen.width, screen.height);
        if (layoutMode == 1) {
            screen.width = std::lround(screen.width / screen.scale);
            screen.height = std::lround(screen.height / screen.scale);
        }
        result.screens.push_back(screen);
    }
    std::ranges::sort(result.screens, {}, &Screen::connector);
    return result;
}

void positionScreen(std::vector<Screen>& screens, const std::string& connector, Position position) {
    auto target = std::ranges::find(screens, connector, &Screen::connector);
    if (!connector.starts_with("Meta-") || target == screens.end() || target->primary || screens.size() < 2)
        throw std::runtime_error("Select another primary display in Arrange displays first.");
    // Touch the outer edge of the existing desktop without rearranging other monitors.
    const Screen* anchor = nullptr;
    for (const auto& screen : screens) {
        if (&screen == &*target) continue;
        if (!anchor || (position == Position::right && screen.x + screen.width > anchor->x + anchor->width) ||
            (position == Position::left && screen.x < anchor->x) ||
            (position == Position::above && screen.y < anchor->y) ||
            (position == Position::below && screen.y + screen.height > anchor->y + anchor->height))
            anchor = &screen;
    }
    target->x = anchor->x;
    target->y = anchor->y;
    switch (position) {
    case Position::right: target->x += anchor->width; break;
    case Position::left: target->x -= target->width; break;
    case Position::above: target->y -= target->height; break;
    case Position::below: target->y += anchor->height; break;
    }
    const int left = std::ranges::min(screens, {}, &Screen::x).x;
    const int top = std::ranges::min(screens, {}, &Screen::y).y;
    for (auto& screen : screens) { screen.x -= left; screen.y -= top; }
}

void applyLayout(GDBusConnection* bus, unsigned serial, const std::vector<Screen>& screens) {
    // Mutter's temporary method leaves the user's saved monitors.xml untouched.
    GVariantBuilder logical;
    g_variant_builder_init(&logical, G_VARIANT_TYPE("a(iiduba(ssa{sv}))"));
    for (const auto& s : screens) {
        GVariantBuilder members;
        g_variant_builder_init(&members, G_VARIANT_TYPE("a(ssa{sv})"));
        g_variant_builder_add(&members, "(ssa{sv})", s.connector.c_str(), s.mode.c_str(), nullptr);
        g_variant_builder_add(&logical, "(iiduba(ssa{sv}))", s.x, s.y, s.scale, s.transform, s.primary, &members);
    }
    call(bus, "ApplyMonitorsConfig", g_variant_new("(uua(iiduba(ssa{sv}))a{sv})", serial, 1u, &logical, nullptr),
         G_VARIANT_TYPE_UNIT);
}
}

struct LayoutPreview::State {
    std::unique_ptr<GDBusConnection, decltype(&g_object_unref)> bus{nullptr, g_object_unref};
    Layout original;
    std::vector<Screen> preview;
};

LayoutPreview::LayoutPreview(const std::string& connector, Position position) : state_(std::make_unique<State>()) {
    auto& s = *state_;
    GError* error = nullptr;
    s.bus.reset(g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error));
    check(error);
    s.original = readLayout(s.bus.get());
    s.preview = s.original.screens;
    positionScreen(s.preview, connector, position);
    if (s.preview != s.original.screens) applyLayout(s.bus.get(), s.original.serial, s.preview);
}

void LayoutPreview::keep() { state_.reset(); }

void LayoutPreview::revert() {
    if (!state_) return;
    auto s = std::move(state_);
    if (s->preview == s->original.screens) return;
    auto current = readLayout(s->bus.get());
    if (current.screens == s->preview) applyLayout(s->bus.get(), current.serial, s->original.screens);
}

LayoutPreview::~LayoutPreview() {
    try { revert(); } catch (const std::exception&) {}
}
}
