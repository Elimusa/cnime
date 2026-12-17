#pragma once

#include <glib.h>

#include <string>
#include <vector>

namespace cnime {

class KeyBindings;

enum class KeyResult {
    Ignored,
    Updated,
    Cleared,
    Committed,
    PartialCommit,  // 逐字上屏：提交一个字，剩余拼音继续输入
};

struct HandleResult {
    KeyResult action = KeyResult::Ignored;
    std::string commitText;
};

class InputState {
public:
    HandleResult handle(guint keyval, guint state, const KeyBindings& keys);
    HandleResult commitAt(unsigned index);

    // 造词模式（Tab 触发）：逐音节选字，选完存为新词
    bool startComposition();
    bool composing() const;
    std::string displayBuffer() const;  // 造词时显示"已选字|剩余拼音"

    void pageNext(unsigned pageSize);
    void pagePrev();
    void clear();

    bool empty() const;
    const std::string& buffer() const;
    const std::vector<std::string>& candidates() const;
    unsigned page() const;
    unsigned pageStart(unsigned pageSize) const;

private:
    void appendLetter(guint keyval);
    void refresh();
    HandleResult commit(std::string text, bool selected);
    bool tryPartialCommit(const std::string& text);
    HandleResult selectComposeCandidate(unsigned index);
    void refreshComposition();

    std::string buffer_;
    std::vector<std::string> candidates_;
    unsigned page_ = 0;
    std::string lastCommit_;

    // 造词状态
    bool composing_ = false;
    std::vector<std::string> composeSyllables_;
    std::size_t composeIndex_ = 0;
    std::string composePinyin_;
    std::string composeWords_;
};

}  // namespace cnime
