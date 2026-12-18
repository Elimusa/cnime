#include "properties.h"

#include <string>

#ifndef CNIME_ICON_DIR
#define CNIME_ICON_DIR "/usr/share/icons"
#endif

namespace cnime::properties {
namespace {

const char* iconPath(bool english) {
    // IBus 属性不复制 icon 字符串，返回静态存储避免悬空
    static const std::string chinese = std::string(CNIME_ICON_DIR) + "/cnime-chinese.svg";
    static const std::string englishPath = std::string(CNIME_ICON_DIR) + "/cnime-english.svg";
    return (english ? englishPath : chinese).c_str();
}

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

IBusPropList* build(IBusProperty** modeOut) {
    IBusPropList* list = ibus_prop_list_new();

    // 仿 libpinyin：InputMode 为 NORMAL 属性，带 icon + symbol，
    // 引擎长期持有该对象，切换时更新它并 update_property。
    IBusProperty* mode = item("InputMode", "中文", iconPath(false),
                              "切换到英文模式", "搨中");
    // list 由引擎长期持有（init 时 ref_sink），mode 作为子对象随 list 存活，
    // 指针在整个引擎生命周期内有效。
    if (modeOut) *modeOut = mode;
    ibus_prop_list_append(list, mode);

    ibus_prop_list_append(list,
        item("Preferences", "Preferences", nullptr, "打开 cnime 拼音设置", "⚙"));
    return list;
}

void setMode(IBusProperty* mode, bool english) {
    if (!mode) return;
    IBusText* label = ibus_text_new_from_string(english ? "英文" : "中文");
    ibus_property_set_label(mode, label);
    IBusText* symbol = ibus_text_new_from_string(english ? "搨英" : "搨中");
    ibus_property_set_symbol(mode, symbol);
    ibus_property_set_icon(mode, iconPath(english));
    IBusText* tooltip = ibus_text_new_from_string(english ? "切换到中文模式" : "切换到英文模式");
    ibus_property_set_tooltip(mode, tooltip);
}

}  // namespace cnime::properties
