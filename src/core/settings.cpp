#include "settings.h"

#include <gio/gio.h>

namespace cnime {
namespace {

constexpr const char* kSchema = "org.freedesktop.IBus.cnime";

}  // namespace

Settings Settings::load() {
    Settings result;
    GSettingsSchemaSource* source = g_settings_schema_source_get_default();
    if (!source) {
        return result;
    }
    if (!g_settings_schema_source_lookup(source, kSchema, TRUE)) {
        return result;
    }
    GSettings* settings = g_settings_new(kSchema);
    result.candidateCount = g_settings_get_int(settings, "candidate-count");
    result.abbreviation = g_settings_get_boolean(settings, "enable-abbreviation");
    result.typoTolerance = g_settings_get_boolean(settings, "enable-typo-tolerance");
    result.horizontalLayout = g_settings_get_boolean(settings, "horizontal-layout");
    gchar* phrases = g_settings_get_string(settings, "custom-phrases");
    if (phrases) {
        result.customPhrases = phrases;
        g_free(phrases);
    }
    g_object_unref(settings);
    return result;
}

struct SettingsMonitor::Impl {
    GSettings* settings = nullptr;
    gulong handler = 0;
    void (*callback)() = nullptr;
};

SettingsMonitor::SettingsMonitor(void (*onChanged)()) : impl_(new Impl()) {
    impl_->callback = onChanged;
    GSettingsSchemaSource* source = g_settings_schema_source_get_default();
    if (!source || !g_settings_schema_source_lookup(source, kSchema, TRUE)) {
        return;
    }
    impl_->settings = g_settings_new(kSchema);
    impl_->handler = g_signal_connect(
        impl_->settings, "changed", G_CALLBACK(+[](GSettings*, gchar*, gpointer data) {
            auto* self = static_cast<Impl*>(data);
            if (self->callback) {
                self->callback();
            }
        }),
        impl_);
}

SettingsMonitor::~SettingsMonitor() {
    if (impl_->settings) {
        g_signal_handler_disconnect(impl_->settings, impl_->handler);
        g_object_unref(impl_->settings);
    }
    delete impl_;
}

}  // namespace cnime
