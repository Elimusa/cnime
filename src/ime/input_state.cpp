#include "input_state.h"

#include "core/key_bindings.h"
#include "key_codes.h"
#include "pinyin/lexicon.h"
#include "pinyin/pinyin.h"
#include "pinyin/syllable_splitter.h"

#include <cctype>
#include <ibus.h>

namespace cnime {

HandleResult InputState::handle(guint keyval, guint state, const KeyBindings& bindings) {
    if (keys::isRelease(state) || keys::isIgnoredModifier(state)) {
        return {};
    }

    // 英文模式：所有按键放行给应用，不进入拼音逻辑
    if (englishMode_) {
        return {};
    }

    // 标点候选模式：数字选候选上屏，空格提交首个，Esc 取消
    if (punctuationMode_) {
        if (keys::isDigit(keyval)) {
            const unsigned index = pageStart(static_cast<unsigned>(Pinyin::pageSize()))
                                   + (keyval - IBUS_KEY_1);
            if (index < candidates_.size()) {
                const std::string chosen = candidates_[index];
                clear();
                return {KeyResult::Committed, chosen};
            }
            return {};
        }
        if (bindings.matches(KeyAction::Commit, keyval)) {
            if (!candidates_.empty()) {
                const std::string chosen = candidates_.front();
                clear();
                return {KeyResult::Committed, chosen};
            }
            return {};
        }
        if (bindings.matches(KeyAction::Clear, keyval)
            || bindings.matches(KeyAction::Backspace, keyval)) {
            clear();
            return {KeyResult::Cleared, {}};
        }
        // 字母键：先把标点候选首项上屏，再用该字母开始新的拼音输入
        if (keys::isLetter(keyval)) {
            const std::string punct = candidates_.empty() ? std::string() : candidates_.front();
            clear();
            appendLetter(keyval);
            refresh();
            return {KeyResult::PartialCommit, punct};  // 提交标点，同时显示新拼音
        }
        // 其它标点：结束标点模式，按键放行
        clear();
        return {};
    }

    // 造词模式：数字逐字选字，清空键取消，提交键吞掉避免误上屏
    if (composing_) {
        if (keys::isDigit(keyval)) {
            return selectComposeCandidate(pageStart(static_cast<unsigned>(Pinyin::pageSize()))
                                          + (keyval - IBUS_KEY_1));
        }
        if (bindings.matches(KeyAction::Commit, keyval)) {
            return {};
        }
        if (bindings.matches(KeyAction::Clear, keyval)) {
            composing_ = false;
            clear();
            return {KeyResult::Cleared, {}};
        }
        return {};
    }

    if (buffer_.empty()) {
        if (keys::isLetter(keyval)) {
            appendLetter(keyval);
            refresh();
            return {KeyResult::Updated, {}};
        }
        return {};
    }

    if (bindings.matches(KeyAction::Clear, keyval)) {
        clear();
        return {KeyResult::Cleared, {}};
    }
    if (bindings.matches(KeyAction::Backspace, keyval)) {
        buffer_.pop_back();
        refresh();
        return {KeyResult::Updated, {}};
    }
    if (bindings.matches(KeyAction::RawCommit, keyval)) {
        return commit(buffer_, false);
    }
    if (keys::isDigit(keyval)) {
        return commitAt(pageStart(static_cast<unsigned>(Pinyin::pageSize()))
                        + (keyval - IBUS_KEY_1));
    }
    if (keys::isLetter(keyval)) {
        appendLetter(keyval);
        refresh();
        return {KeyResult::Updated, {}};
    }
    return {};
}

bool InputState::startPunctuation(const std::vector<std::string>& candidates,
                                  const std::string& key) {
    if (candidates.empty()) return false;
    clear();
    candidates_ = candidates;
    page_ = 0;
    punctuationKey_ = key;
    punctuationMode_ = true;
    return true;
}

bool InputState::punctuationMode() const {
    return punctuationMode_;
}

bool InputState::startComposition() {
    if (buffer_.empty() || composing_) return false;
    auto splits = SyllableSplitter::split(buffer_);
    if (splits.empty()) return false;

    // 选最长匹配（音节数最多且覆盖完整）的切分
    std::vector<std::string> best = splits.front();
    for (const auto& s : splits) {
        if (s.size() > best.size()) best = s;
    }
    if (best.size() < 2) return false;  // 单字无需造词

    composeSyllables_ = best;
    composeIndex_ = 0;
    composePinyin_ = buffer_;
    composeWords_.clear();
    composing_ = true;
    refreshComposition();
    return true;
}

bool InputState::composing() const {
    return composing_;
}

std::string InputState::displayBuffer() const {
    if (punctuationMode_) return punctuationKey_;
    if (!composing_) return buffer_;
    std::string result = composeWords_;
    result += "|";
    for (std::size_t i = composeIndex_; i < composeSyllables_.size(); ++i) {
        result += composeSyllables_[i];
    }
    return result;
}

void InputState::refreshComposition() {
    page_ = 0;
    if (composeIndex_ >= composeSyllables_.size()) {
        candidates_.clear();
        return;
    }
    candidates_ = Pinyin::candidates(composeSyllables_[composeIndex_]);
}

HandleResult InputState::selectComposeCandidate(unsigned index) {
    if (index >= candidates_.size()) return {};
    composeWords_ += candidates_[index];
    ++composeIndex_;
    if (composeIndex_ < composeSyllables_.size()) {
        refreshComposition();
        return {KeyResult::Updated, {}};
    }

    // 全部音节选完：存为新词并提交
    std::string word = composeWords_;
    std::string pinyin = composePinyin_;
    Lexicon::instance().addWord(pinyin, word);
    Lexicon::instance().learn(word, pinyin);
    composing_ = false;
    composeSyllables_.clear();
    composeWords_.clear();
    clear();
    return {KeyResult::Committed, std::move(word)};
}

HandleResult InputState::commitAt(unsigned index) {
    if (index >= candidates_.size()) {
        if (!buffer_.empty()) return commit(buffer_, false);
        return {};
    }

    // 必须先拷贝：tryPartialCommit 内部会 refresh() 重建 candidates_，
    // 直接持有 candidates_[index] 的引用会悬空并导致崩溃。
    const std::string chosen = candidates_[index];
    // 逐字上屏：若选的是首音节单字，只提交该字并吃掉首音节，剩余拼音继续
    if (tryPartialCommit(chosen)) {
        return {KeyResult::PartialCommit, chosen};
    }
    return commit(chosen, true);
}

bool InputState::tryPartialCommit(const std::string& text) {
    if (composing_ || text.empty()) return false;
    // 只处理单个汉字（UTF-8 3 字节）
    if (text.size() != 3) return false;

    auto splits = SyllableSplitter::split(buffer_);
    if (splits.empty()) return false;
    const auto& parts = splits.front();
    if (parts.size() < 2) return false;  // 单音节不做逐字

    // 确认这个字是首音节的候选单字
    const auto chars = Lexicon::instance().chars(parts.front());
    bool isFirstSyllableChar = false;
    for (const auto& ch : chars) {
        if (ch == text) { isFirstSyllableChar = true; break; }
    }
    if (!isFirstSyllableChar) return false;

    // 吃掉首音节，剩余拼音继续；学习该字的词频
    Pinyin::learn(parts.front(), text);
    buffer_.erase(0, parts.front().size());
    refresh();
    return true;
}

HandleResult InputState::commit(std::string text, bool selected) {
    if (selected && !text.empty()) {
        Pinyin::learn(buffer_, text);
        if (!lastCommit_.empty()) {
            Lexicon::instance().associate(lastCommit_, text);
        }
        lastCommit_ = text;
    }
    clear();
    return {KeyResult::Committed, std::move(text)};
}

void InputState::pageNext(unsigned pageSize) {
    if (!candidates_.empty() && pageStart(pageSize) + pageSize < candidates_.size()) {
        ++page_;
    }
}

void InputState::pagePrev() {
    if (page_ > 0) {
        --page_;
    }
}

void InputState::appendLetter(guint keyval) {
    buffer_ += static_cast<char>(std::tolower(static_cast<unsigned char>(keyval)));
}

void InputState::refresh() {
    candidates_ = Pinyin::candidates(buffer_, lastCommit_);
    page_ = 0;
}

void InputState::clear() {
    buffer_.clear();
    candidates_.clear();
    page_ = 0;
    punctuationMode_ = false;
    punctuationKey_.clear();
}

bool InputState::empty() const {
    return buffer_.empty() && !composing_ && !punctuationMode_;
}

bool InputState::englishMode() const {
    return englishMode_;
}

void InputState::setEnglishMode(bool enabled) {
    if (englishMode_ == enabled) return;
    englishMode_ = enabled;
    clear();
}

const std::string& InputState::buffer() const {
    return buffer_;
}

const std::vector<std::string>& InputState::candidates() const {
    return candidates_;
}

unsigned InputState::page() const {
    return page_;
}

unsigned InputState::pageStart(unsigned pageSize) const {
    return page_ * pageSize;
}

}  // namespace cnime
