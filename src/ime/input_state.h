#pragma once

#include <glib.h>

#include <string>
#include <vector>

namespace cnime {

class KeyBindings;

enum class KeyResult {
    Ignored,        // 不处理，按键放行给应用
    Swallowed,      // 已拦截，UI 无需变化
    Updated,        // 状态更新，拦截按键并同步 UI
    Cleared,        // 状态清空，拦截按键并清空 UI
    Committed,      // 上屏 commitText，拦截按键并清空 UI
    PartialCommit,  // 上屏 commitText，拦截按键并同步 UI
    Dismissed,      // 取消当前输入并清空 UI，同时放行按键
};

struct HandleResult {
    KeyResult action = KeyResult::Ignored;
    std::string commitText;
};

// 输入状态机：所有模式（拼音、标点候选、造词）的按键语义都在这里解释，
// 并持有唯一的候选光标 cursor_；上层只负责 IBus UI 同步与文本上屏。
class InputState {
public:
    HandleResult handle(guint keyval, guint state, const KeyBindings& bindings);

    // 造词模式（Tab 触发）：逐音节选字，选完存为新词
    bool startComposition();
    bool composing() const;
    std::string displayBuffer() const;  // 造词时显示"已选字|剩余拼音"

    void clear();

    bool englishMode() const;
    void setEnglishMode(bool enabled);  // 切换时清空当前输入
    const std::vector<std::string>& candidates() const;
    unsigned cursor() const;  // 当前高亮候选的全局索引

private:
    bool empty() const;
    unsigned pageStart(unsigned pageSize) const;

    HandleResult handlePunctuationMode(guint keyval, const KeyBindings& bindings);
    HandleResult handleComposingMode(guint keyval);
    HandleResult handlePinyinMode(guint keyval, const KeyBindings& bindings);
    HandleResult handleIdleMode(guint keyval);
    HandleResult handlePunctuationKey(guint keyval, bool commitBefore);
    HandleResult commitCandidate(unsigned index);
    HandleResult commitAt(unsigned index);
    HandleResult moveCursor(int delta);
    HandleResult movePage(int delta, unsigned pageSize);

    void appendLetter(guint keyval);
    std::string inputWithSeparators() const;  // 拼音缓冲插入主动断点 '
    void startPunctuation(const std::vector<std::string>& candidates, const std::string& key);
    void refresh();
    HandleResult commit(std::string text, bool selected);
    bool tryPartialCommit(const std::string& text);
    HandleResult selectComposeCandidate(unsigned index);
    void refreshComposition();

    std::string buffer_;
    std::vector<std::size_t> breaks_;  // 主动断点在 buffer_ 中的字符偏移
    std::vector<std::string> candidates_;
    unsigned cursor_ = 0;
    std::string lastCommit_;
    bool englishMode_ = false;

    // 标点候选状态
    bool punctuationMode_ = false;
    std::string punctuationKey_;

    // 造词状态
    bool composing_ = false;
    std::vector<std::string> composeSyllables_;
    std::size_t composeIndex_ = 0;
    std::string composePinyin_;
    std::string composeWords_;
};

}  // namespace cnime
