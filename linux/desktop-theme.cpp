// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#include "desktop-theme.hpp"

#include <gio/gio.h>
#include <string_view>
#include <utility>

namespace addi::linux_host {
namespace {
constexpr auto gnomeInterface = "org.gnome.desktop.interface";
constexpr auto portal = "org.freedesktop.portal.Desktop";
constexpr auto portalPath = "/org/freedesktop/portal/desktop";
constexpr auto portalSettings = "org.freedesktop.portal.Settings";
constexpr auto appearance = "org.freedesktop.appearance";
constexpr auto colorScheme = "color-scheme";

std::optional<bool> portalPreference(GVariant* input) {
    std::unique_ptr<GVariant, decltype(&g_variant_unref)> value(g_variant_ref(input), g_variant_unref);
    while (g_variant_is_of_type(value.get(), G_VARIANT_TYPE_VARIANT))
        value.reset(g_variant_get_variant(value.get()));
    if (!g_variant_is_of_type(value.get(), G_VARIANT_TYPE_UINT32)) return std::nullopt;
    switch (g_variant_get_uint32(value.get())) {
    case 1: return true;
    case 2: return false;
    default: return std::nullopt;
    }
}
}

struct DesktopTheme::State {
    GSettings* gnome = nullptr;
    GDBusConnection* bus = nullptr;
    guint signal = 0;
    bool hasColorScheme = false, hasGtkTheme = false;
    std::optional<bool> portalDark;
    std::function<void()> changed;

    ~State() {
        if (signal) g_dbus_connection_signal_unsubscribe(bus, signal);
        if (bus) g_object_unref(bus);
        if (gnome) {
            g_signal_handlers_disconnect_by_data(gnome, this);
            g_object_unref(gnome);
        }
    }
};

DesktopTheme::DesktopTheme(bool gnome, std::function<void()> changed) : state_(std::make_unique<State>()) {
    auto& s = *state_;
    s.changed = std::move(changed);
    if (gnome) {
        auto* source = g_settings_schema_source_get_default();
        auto* schema = source ? g_settings_schema_source_lookup(source, gnomeInterface, true) : nullptr;
        if (schema) {
            s.hasColorScheme = g_settings_schema_has_key(schema, colorScheme);
            s.hasGtkTheme = g_settings_schema_has_key(schema, "gtk-theme");
            if (s.hasColorScheme || s.hasGtkTheme) s.gnome = g_settings_new_full(schema, nullptr, nullptr);
            g_settings_schema_unref(schema);
        }
    }
    if (s.gnome) {
        g_signal_connect(s.gnome, "changed", G_CALLBACK(+[](GSettings*, const gchar* key, gpointer data) {
            const std::string_view name = key;
            if (name == colorScheme || name == "gtk-theme") static_cast<State*>(data)->changed();
        }), &s);
        return;
    }

    s.bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (!s.bus) return;
    s.signal = g_dbus_connection_signal_subscribe(s.bus, portal, portalSettings, "SettingChanged", portalPath,
        appearance, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* values, gpointer data) {
            if (!g_variant_is_of_type(values, G_VARIANT_TYPE("(ssv)"))) return;
            const gchar *group, *key;
            GVariant* value;
            g_variant_get(values, "(&s&sv)", &group, &key, &value);
            if (std::string_view(group) == appearance && std::string_view(key) == colorScheme) {
                auto& state = *static_cast<State*>(data);
                state.portalDark = portalPreference(value);
                state.changed();
            }
            g_variant_unref(value);
        }, &s, nullptr);
    auto* reply = g_dbus_connection_call_sync(s.bus, portal, portalPath, portalSettings, "Read",
        g_variant_new("(ss)", appearance, colorScheme), G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE,
        500, nullptr, nullptr);
    if (reply) {
        auto* value = g_variant_get_child_value(reply, 0);
        s.portalDark = portalPreference(value);
        g_variant_unref(value);
        g_variant_unref(reply);
    }
}

DesktopTheme::~DesktopTheme() = default;

std::optional<bool> DesktopTheme::prefersDark() const {
    const auto& s = *state_;
    if (s.hasColorScheme) {
        const std::unique_ptr<gchar, decltype(&g_free)> value(g_settings_get_string(s.gnome, colorScheme), g_free);
        if (std::string_view(value.get()) == "prefer-dark") return true;
        if (std::string_view(value.get()) == "prefer-light") return false;
    }
    if (s.hasGtkTheme) {
        const std::unique_ptr<gchar, decltype(&g_free)> name(g_settings_get_string(s.gnome, "gtk-theme"), g_free);
        const std::unique_ptr<gchar, decltype(&g_free)> lower(g_ascii_strdown(name.get(), -1), g_free);
        if (std::string_view(lower.get()).ends_with("-dark")) return true;
    }
    return s.portalDark;
}

}
