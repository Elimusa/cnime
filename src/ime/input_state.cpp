#include "input_state.h"

#include "core/key_bindings.h"
#include "key_codes.h"
#include "punctuation.h"
#include "pinyin/lexicon.h"
#include "pinyin/pinyin.h"
#include "pinyin/syllable_splitter.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ibus.h>

namespace cnime {

HandleResult InputState::handle(guint keyval, guint state, const KeyBindings& bindings) {
    if (keys::isRelease(state) || keys::isIgnoredModifier(state) || englishMode_) {
        return {};
    }

    // 清空/取消键在所有模式下一致
    if (bindings.matches(KeyAction::Clear, keyval)) {
        clear();
        return {KeyResult::Cleared, {}};
    }

    // 候选导航与翻页：拼音、标点、造词共用同一套光标语义
    if (!empty()) {
        if (bindings.matches(KeyAction::NextPage, keyval)) {
            return movePage(1, static_cast<unsigned>(Pinyin::pageSize()));
        }
        if (bindings.matches(KeyAction::PrevPage, keyval)) {
            return movePage(-1, static_cast<unsigned>(Pinyin::pageSize()));
        }
        if (bindings.matches(KeyAction::NextCandidate, keyval)) {
            return moveCursor(1);
        }
        if (bindings.matches(KeyAction::PrevCandidate, keyval)) {
            return moveCursor(-1);
        }
    }

    if (punctuationMode_) {
        return handlePunctuationMode(keyval, bindings);
    }
    if (composing_) {
        return handleComposingMode(keyval);
    }
    if (!buffer_.empty()) {
        return handlePinyinMode(keyval, bindings);
    }
    return handleIdleMode(keyval);
}

HandleResult InputState::handlePunctuationMode(guint keyval, const KeyBindings& bindings) {
    // 标点模式没有拼音原文缓冲：Commit 与 RawCommit 语义一致，
    // 都提交当前高亮标点（默认项为第一个）。
    if (bindings.matches(KeyAction::Commit, keyval)
        || bindings.matches(KeyAction::RawCommit, keyval)) {
        return commitCandidate(cursor_);
    }
    if (keys::isDigit(keyval)) {
        const unsigned index = pageStart(static_cast<unsigned>(Pinyin::pageSize()))
                               + (keyval - IBUS_KEY_1);
        return commitCandidate(index);
    }
    if (bindings.matches(KeyAction::Backspace, keyval)) {
        clear();
        return {KeyResult::Cleared, {}};
    }
    // 字母键：先上屏当前高亮标点，再用该字母开始新的拼音输入
    if (keys::isLetter(keyval)) {
        const std::string punct = cursor_ < candidates_.size() ? candidates_[cursor_] : std::string();
        clear();
        appendLetter(keyval);
        refresh();
        return {KeyResult::PartialCommit, punct};
    }
    // 标点键：直接切换候选组，不提交当前候选
    const auto switched = handlePunctuationKey(keyval, false);
    if (switched.action != KeyResult::Ignored) {
        return switched;
    }
    // 其它按键：结束标点候选并放行给应用
    clear();
    return {KeyResult::Dismissed, {}};
}

HandleResult InputState::handleComposingMode(guint keyval) {
    if (keys::isDigit(keyval)) {
        return selectComposeCandidate(pageStart(static_cast<unsigned>(Pinyin::pageSize()))
                                      + (keyval - IBUS_KEY_1));
    }
    // 造词期间吞掉其它按键，避免误上屏或破坏造词状态
    return {KeyResult::Swallowed, {}};
}

HandleResult InputState::handlePinyinMode(guint keyval, const KeyBindings& bindings) {
    if (bindings.matches(KeyAction::Backspace, keyval)) {
        if (!breaks_.empty() && breaks_.back() == buffer_.size()) {
            breaks_.pop_back();
        } else {
            buffer_.pop_back();
            while (!breaks_.empty() && breaks_.back() > buffer_.size()) {
                breaks_.pop_back();
            }
        }
        refresh();
        return {KeyResult::Updated, {}};
    }
    if (bindings.matches(KeyAction::RawCommit, keyval)) {
        return commit(buffer_, false);
    }
    if (bindings.matches(KeyAction::Commit, keyval)) {
        return commitAt(cursor_);
    }
    if (bindings.matches(KeyAction::Compose, keyval)) {
        if (startComposition()) {
            return {KeyResult::Updated, {}};
        }
        return {};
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
    if (Punctuation::isSeparator(keyval)) {
        // 主动断词：在 buffer_ 当前位置记一个强制音节边界
        constexpr std::size_t kMaxBreaks = 8;
        if (breaks_.size() < kMaxBreaks
            && (breaks_.empty() || breaks_.back() != buffer_.size())) {
            breaks_.push_back(buffer_.size());
            refresh();
            return {KeyResult::Updated, {}};
        }
        return {KeyResult::Swallowed, {}};
    }
    // 有拼音缓冲时先提交当前候选，再弹标点候选
    return handlePunctuationKey(keyval, true);
}

HandleResult InputState::handleIdleMode(guint keyval) {
    if (keys::isLetter(keyval)) {
        appendLetter(keyval);
        refresh();
        return {KeyResult::Updated, {}};
    }
    return handlePunctuationKey(keyval, false);
}

HandleResult InputState::handlePunctuationKey(guint keyval, bool commitBefore) {
    const auto puncts = Punctuation::candidates(keyval);
    if (puncts.empty()) return {};

    std::string prefix;
    if (commitBefore) {
        prefix = commitAt(cursor_).commitText;
    }
    // auxiliary text 显示按键符号本身
    const gchar* keyName = ibus_keyval_name(keyval);
    const std::string key = (keyName && std::strlen(keyName) == 1)
                            ? keyName : std::string(1, static_cast<char>(keyval));
    startPunctuation(puncts, key);
    return {prefix.empty() ? KeyResult::Updated : KeyResult::PartialCommit, prefix};
}

bool InputState::startComposition() {
    if (buffer_.empty() || composing_) return false;
    auto splits = SyllableSplitter::split(buffer_, breaks_);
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
    if (!composing_) return inputWithSeparators();
    std::string result = composeWords_;
    result += "|";
    for (std::size_t i = composeIndex_; i < composeSyllables_.size(); ++i) {
        result += composeSyllables_[i];
    }
    return result;
}

void InputState::refreshComposition() {
    cursor_ = 0;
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
    clear();
    return {KeyResult::Committed, std::move(word)};
}

HandleResult InputState::commitCandidate(unsigned index) {
    if (index >= candidates_.size()) return {};
    const std::string chosen = candidates_[index];
    clear();
    return {KeyResult::Committed, chosen};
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

HandleResult InputState::moveCursor(int delta) {
    if (candidates_.empty()) return {};
    const int next = static_cast<int>(cursor_) + delta;
    if (next < 0 || next >= static_cast<int>(candidates_.size())) {
        return {KeyResult::Swallowed, {}};
    }
    cursor_ = static_cast<unsigned>(next);
    return {KeyResult::Updated, {}};
}

HandleResult InputState::movePage(int delta, unsigned pageSize) {
    if (candidates_.empty()) return {};
    const unsigned page = cursor_ / pageSize;
    const unsigned pages = (candidates_.size() + pageSize - 1) / pageSize;
    const int next = std::clamp(static_cast<int>(page) + delta, 0,
                                static_cast<int>(pages) - 1);
    const unsigned index = static_cast<unsigned>(next) * pageSize;
    if (index >= candidates_.size()) return {KeyResult::Swallowed, {}};
    cursor_ = index;
    return {KeyResult::Updated, {}};
}

bool InputState::tryPartialCommit(const std::string& text) {
    if (composing_ || text.empty()) return false;
    // 只处理单个汉字（UTF-8 3 字节）
    if (text.size() != 3) return false;

    auto splits = SyllableSplitter::split(buffer_, breaks_);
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
    const std::size_t consumed = parts.front().size();
    Pinyin::learn(parts.front(), text);
    buffer_.erase(0, consumed);
    breaks_.erase(std::remove_if(breaks_.begin(), breaks_.end(),
                                 [consumed](std::size_t pos) { return pos <= consumed; }),
                  breaks_.end());
    for (auto& pos : breaks_) pos -= consumed;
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

void InputState::startPunctuation(const std::vector<std::string>& candidates,
                                  const std::string& key) {
    clear();
    candidates_ = candidates;
    punctuationKey_ = key;
    punctuationMode_ = true;
}

void InputState::appendLetter(guint keyval) {
    buffer_ += static_cast<char>(std::tolower(static_cast<unsigned char>(keyval)));
}

std::string InputState::inputWithSeparators() const {
    std::string result;
    result.reserve(buffer_.size() + breaks_.size());
    std::size_t start = 0;
    for (const std::size_t pos : breaks_) {
        if (pos > buffer_.size()) break;
        result.append(buffer_, start, pos - start);
        result += '\'';
        start = pos;
    }
    result.append(buffer_, start, std::string::npos);
    return result;
}

void InputState::refresh() {
    candidates_ = Pinyin::candidates(inputWithSeparators(), lastCommit_);
    cursor_ = 0;
}

void InputState::clear() {
    buffer_.clear();
    breaks_.clear();
    candidates_.clear();
    cursor_ = 0;
    punctuationMode_ = false;
    punctuationKey_.clear();
    composing_ = false;
    composeSyllables_.clear();
    composeIndex_ = 0;
    composePinyin_.clear();
    composeWords_.clear();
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

const std::vector<std::string>& InputState::candidates() const {
    return candidates_;
}

unsigned InputState::cursor() const {
    return cursor_;
}

unsigned InputState::pageStart(unsigned pageSize) const {
    return (cursor_ / pageSize) * pageSize;
}

}  // namespace cnime
