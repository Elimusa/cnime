#include "properties.h"

namespace cnime::properties {
namespace {

IBusProperty* item(const gchar* key, const gchar* label, const gchar* icon,
                   const gchar* tooltip, const gchar* symbol) {
    IBusText* labelText = ibus_text_new_from_string(label);
    IBusText* tooltipText = ibus_text_new_from_string(tooltip);
    IBusProperty* property = ibus_property_new(
        key, PROP_TYPE_NORMAL, labelText, icon, tooltipText, TRUE, TRUE,
        PROP_STATE_UNCHECKED, nullptr);
    if (symbol) {
        IBusText* symbolText = ibus_text_new_from_string(symbol);
        ibus_property_set_symbol(property, symbolText);
    }
    return property;
}

}  // namespace

IBusPropList* build() {
    IBusPropList* list = ibus_prop_list_new();
    ibus_prop_list_append(list,
        item("Preferences", "Preferences", nullptr, "打开 cnime 拼音设置", "⚙"));
    return list;
}

}  // namespace cnime::properties
