#pragma once

#include <glib.h>

#include <cstddef>
#include <string>
#include <vector>

namespace cnime {

// 可自定义的功能动作。字母输入与数字选词属于输入法核心机制，不在此列。
enum class KeyAction : std::size_t {
    Commit = 0,          // 提交当前候选
    RawCommit,           // 原文上屏
    NextCandidate,       // 下移候选光标
    PrevCandidate,       // 上移候选光标
    NextPage,            // 下一页
    PrevPage,            // 上一页
    Clear,               // 清空/取消输入
    Compose,             // 进入造词模式
    Backspace,           // 删除一个拼音字母
    ToggleEnglish,       // 中英文模式切换（支持修饰键组合）
};

struct KeyActionInfo {
    KeyAction action;
    const char* label;
    const char* settingsKey;
    const char* defaultKeys;  // IBus keysym 名，空格分隔
};

inline constexpr KeyActionInfo kKeyActions[] = {
    {KeyAction::Commit, "提交候选", "key-commit", "space KP_Space"},
    {KeyAction::RawCommit, "原文上屏", "key-raw-commit", "Return KP_Enter"},
    {KeyAction::NextCandidate, "下移候选", "key-next-candidate", "Down"},
    {KeyAction::PrevCandidate, "上移候选", "key-prev-candidate", "Up"},
    {KeyAction::NextPage, "下一页", "key-next-page", "Page_Down bracketright equal"},
    {KeyAction::PrevPage, "上一页", "key-prev-page", "Page_Up bracketleft minus"},
    {KeyAction::Clear, "清空输入", "key-clear", "Escape"},
    {KeyAction::Compose, "造词", "key-compose", "Tab"},
    {KeyAction::Backspace, "删除拼音", "key-backspace", "BackSpace"},
    {KeyAction::ToggleEnglish, "中英切换", "key-toggle-english", "Control+space"},
};
inline constexpr std::size_t kKeyActionCount =
    sizeof(kKeyActions) / sizeof(kKeyActions[0]);

// IBus keysym 名 <-> keyval。未知名字返回空串 / 0。
std::string keyName(guint keyval);
guint keyFromName(const std::string& name);

// 按键名列表的解析与格式化，以空白分隔。
std::vector<guint> parseKeyNames(const std::string& text);
std::string formatKeyNames(const std::vector<guint>& keys);

// 带修饰键的组合键，如 "Control+space"、"Shift+space"。
struct KeyCombo {
    guint keyval = 0;
    guint modifiers = 0;  // IBus 修饰键掩码
};
KeyCombo parseKeyCombo(const std::string& text);
std::string formatKeyCombo(const KeyCombo& combo);

// 一次按键处理期间的配置快照，从 GSettings 读取当前绑定。
class KeyBindings {
public:
    KeyBindings();

    bool matches(KeyAction action, guint keyval) const;
    bool matchesCombo(KeyAction action, guint keyval, guint state) const;
    std::string format(KeyAction action) const;

    // 写入 GSettings；空列表恢复默认。
    void set(KeyAction action, const std::vector<guint>& keys);
    void setCombo(KeyAction action, const std::string& text);
    void reset(KeyAction action);

private:
    std::vector<guint> keys_[kKeyActionCount];
    std::vector<KeyCombo> combos_;  // 支持组合键的动作（当前仅 ToggleEnglish）
};

}  // namespace cnime
