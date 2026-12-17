#include "key_bindings.h"

#include <gio/gio.h>
#include <ibus.h>

#include <sstream>
#include <utility>

namespace cnime {
namespace {

constexpr const char* kSchema = "org.freedesktop.IBus.cnime";

std::size_t indexOf(KeyAction action) {
    return static_cast<std::size_t>(action);
}

const KeyActionInfo& infoOf(KeyAction action) {
    return kKeyActions[indexOf(action)];
}

GSettings* openSettings() {
    GSettingsSchemaSource* source = g_settings_schema_source_get_default();
    if (!source || !g_settings_schema_source_lookup(source, kSchema, TRUE)) {
        return nullptr;
    }
    return g_settings_new(kSchema);
}

}  // namespace

std::string keyName(guint keyval) {
    const gchar* name = ibus_keyval_name(keyval);
    return name ? std::string(name) : std::string();
}

guint keyFromName(const std::string& name) {
    if (name.empty()) return 0;
    return ibus_keyval_from_name(name.c_str());
}

std::vector<guint> parseKeyNames(const std::string& text) {
    std::vector<guint> result;
    std::istringstream stream(text);
    std::string token;
    while (stream >> token) {
        const guint keyval = ibus_keyval_from_name(token.c_str());
        if (keyval != 0) {
            result.push_back(keyval);
        }
    }
    return result;
}

std::string formatKeyNames(const std::vector<guint>& keys) {
    std::string result;
    for (const guint keyval : keys) {
        const gchar* name = ibus_keyval_name(keyval);
        if (!name) continue;
        if (!result.empty()) result += ' ';
        result += name;
    }
    return result;
}

KeyBindings::KeyBindings() {
    GSettings* settings = openSettings();
    for (const auto& info : kKeyActions) {
        std::vector<guint> keys;
        if (settings) {
            gchar* value = g_settings_get_string(settings, info.settingsKey);
            if (value) {
                keys = parseKeyNames(value);
                g_free(value);
            }
        }
        if (keys.empty()) {
            keys = parseKeyNames(info.defaultKeys);
        }
        keys_[indexOf(info.action)] = std::move(keys);
    }
    if (settings) {
        g_object_unref(settings);
    }
}

bool KeyBindings::matches(KeyAction action, guint keyval) const {
    for (const guint candidate : keys_[indexOf(action)]) {
        if (candidate == keyval) return true;
    }
    return false;
}

std::string KeyBindings::format(KeyAction action) const {
    return formatKeyNames(keys_[indexOf(action)]);
}

void KeyBindings::set(KeyAction action, const std::vector<guint>& keys) {
    GSettings* settings = openSettings();
    if (!settings) return;
    const std::string text = keys.empty() ? infoOf(action).defaultKeys : formatKeyNames(keys);
    g_settings_set_string(settings, infoOf(action).settingsKey, text.c_str());
    g_object_unref(settings);
}

void KeyBindings::reset(KeyAction action) {
    GSettings* settings = openSettings();
    if (!settings) return;
    g_settings_reset(settings, infoOf(action).settingsKey);
    g_object_unref(settings);
}

}  // namespace cnime
