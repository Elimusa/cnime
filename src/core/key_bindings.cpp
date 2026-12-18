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

KeyCombo parseKeyCombo(const std::string& text) {
    KeyCombo combo;
    // 支持 "Control+space" 或 "Control space" 两种写法，按 + 或空白拆成片段
    std::string normalized;
    for (const char c : text) {
        normalized += (c == '+' || c == ' ' || c == '\t') ? ' ' : c;
    }
    std::istringstream stream(normalized);
    std::string token;
    while (stream >> token) {
        if (token == "Control" || token == "Ctrl") {
            combo.modifiers |= IBUS_CONTROL_MASK;
        } else if (token == "Alt") {
            combo.modifiers |= IBUS_MOD1_MASK;
        } else if (token == "Shift") {
            combo.modifiers |= IBUS_SHIFT_MASK;
        } else if (token == "Super") {
            combo.modifiers |= IBUS_SUPER_MASK;
        } else {
            const guint keyval = ibus_keyval_from_name(token.c_str());
            if (keyval != 0 && keyval != IBUS_KEY_VoidSymbol) combo.keyval = keyval;
        }
    }
    return combo;
}

std::string formatKeyCombo(const KeyCombo& combo) {
    std::string result;
    if (combo.modifiers & IBUS_CONTROL_MASK) result += "Control+";
    if (combo.modifiers & IBUS_MOD1_MASK) result += "Alt+";
    if (combo.modifiers & IBUS_SHIFT_MASK) result += "Shift+";
    if (combo.modifiers & IBUS_SUPER_MASK) result += "Super+";
    const gchar* name = ibus_keyval_name(combo.keyval);
    result += name ? name : "?";
    return result;
}

KeyBindings::KeyBindings() {
    GSettings* settings = openSettings();
    for (const auto& info : kKeyActions) {
        gchar* value = settings ? g_settings_get_string(settings, info.settingsKey) : nullptr;
        const std::string text = value ? value : info.defaultKeys;
        if (value) g_free(value);
        const std::string chosen = text.empty() ? info.defaultKeys : text;

        if (info.action == KeyAction::ToggleEnglish) {
            KeyCombo combo = parseKeyCombo(chosen);
            if (combo.keyval == 0) combo = parseKeyCombo(info.defaultKeys);
            combos_.push_back(combo);
        } else {
            auto keys = parseKeyNames(chosen);
            if (keys.empty()) keys = parseKeyNames(info.defaultKeys);
            keys_[indexOf(info.action)] = std::move(keys);
        }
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

bool KeyBindings::matchesCombo(KeyAction action, guint keyval, guint state) const {
    if (action != KeyAction::ToggleEnglish || combos_.empty()) return false;
    const KeyCombo& combo = combos_.front();
    if (combo.keyval != keyval) return false;
    // 修饰键必须精确匹配（避免多按的修饰键误触发）
    constexpr guint kRelevant = IBUS_CONTROL_MASK | IBUS_MOD1_MASK
                                | IBUS_SHIFT_MASK | IBUS_SUPER_MASK;
    return (state & kRelevant) == combo.modifiers;
}

std::string KeyBindings::format(KeyAction action) const {
    if (action == KeyAction::ToggleEnglish) {
        return combos_.empty() ? std::string() : formatKeyCombo(combos_.front());
    }
    return formatKeyNames(keys_[indexOf(action)]);
}

void KeyBindings::set(KeyAction action, const std::vector<guint>& keys) {
    GSettings* settings = openSettings();
    if (!settings) return;
    const std::string text = keys.empty() ? infoOf(action).defaultKeys : formatKeyNames(keys);
    g_settings_set_string(settings, infoOf(action).settingsKey, text.c_str());
    g_object_unref(settings);
}

void KeyBindings::setCombo(KeyAction action, const std::string& text) {
    GSettings* settings = openSettings();
    if (!settings) return;
    const std::string value = text.empty() ? infoOf(action).defaultKeys : text;
    g_settings_set_string(settings, infoOf(action).settingsKey, value.c_str());
    g_object_unref(settings);
}

void KeyBindings::reset(KeyAction action) {
    GSettings* settings = openSettings();
    if (!settings) return;
    g_settings_reset(settings, infoOf(action).settingsKey);
    g_object_unref(settings);
}

}  // namespace cnime
