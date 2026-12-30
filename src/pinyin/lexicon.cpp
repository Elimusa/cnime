#include "lexicon.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <sys/stat.h>
#include <sqlite3.h>

namespace cnime {
namespace {

std::string lexiconPath() {
    if (const char* custom = std::getenv("CNIME_LEXICON")) {
        return custom;
    }
    const char* home = std::getenv("HOME");
    std::string directory = home ? std::string(home) + "/.local/share/cnime" : ".";
    return directory + "/lexicon.db";
}

std::vector<std::string> splitUtf8(const std::string& text) {
    std::vector<std::string> result;
    for (std::size_t i = 0; i < text.size();) {
        unsigned char lead = static_cast<unsigned char>(text[i]);
        std::size_t len = 1;
        if ((lead & 0xE0) == 0xC0) len = 2;
        else if ((lead & 0xF0) == 0xE0) len = 3;
        else if ((lead & 0xF8) == 0xF0) len = 4;
        result.push_back(text.substr(i, len));
        i += len;
    }
    return result;
}

// 将标准拼音归一化到音近容错键：平翘舌、前后鼻音、声母 n/l 与 f/h 混淆。
// 只合并常见方言/口误混淆，精确匹配仍由 byPinyin 独立负责。
std::string fuzzyKey(const std::string& pinyin) {
    auto isVowel = [](char c) {
        return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'v';
    };
    std::string out;
    out.reserve(pinyin.size());
    for (std::size_t i = 0; i < pinyin.size();) {
        if (i + 1 < pinyin.size()
            && (pinyin.compare(i, 2, "zh") == 0
                || pinyin.compare(i, 2, "ch") == 0
                || pinyin.compare(i, 2, "sh") == 0)) {
            out += pinyin[i];
            i += 2;
            continue;
        }
        if (pinyin.compare(i, 3, "ing") == 0) { out += "in"; i += 3; continue; }
        if (pinyin.compare(i, 3, "eng") == 0) { out += "en"; i += 3; continue; }
        if (pinyin.compare(i, 3, "ang") == 0) { out += "an"; i += 3; continue; }
        const char c = pinyin[i];
        // 只替换声母位置的 n/f，避免误伤 an/en/in 的韵尾
        const bool atOnset = out.empty() || !isVowel(out.back());
        if (atOnset && c == 'n') out += 'l';
        else if (atOnset && c == 'f') out += 'h';
        else out += c;
        ++i;
    }
    return out;
}

std::string syllablesToFuzzyKey(const std::string& syllables) {
    std::string joined;
    joined.reserve(syllables.size());
    for (const char c : syllables) {
        if (c != ' ') joined += c;
    }
    return fuzzyKey(joined);
}

}  // namespace

Lexicon& Lexicon::instance() {
    static Lexicon instance;
    return instance;
}

Lexicon::Lexicon() {
    path_ = lexiconPath();
    if (sqlite3_open(path_.c_str(), &db_) != SQLITE_OK) {
        std::cerr << "无法打开词库: " << path_ << "\n";
        db_ = nullptr;
        return;
    }
    load();
    if (db_) writer_ = std::thread(&Lexicon::flushLoop, this);
}

Lexicon::~Lexicon() {
    if (writer_.joinable()) {
        {
            std::lock_guard<std::mutex> lock(writeMutex_);
            writerStop_ = true;
        }
        writeCv_.notify_all();
        writer_.join();
    }
    if (db_) sqlite3_close(db_);
}

namespace {
std::int64_t fileStampOf(const std::string& path) {
    struct stat info {};
    if (stat(path.c_str(), &info) != 0) return 0;
    const auto nanos = static_cast<std::int64_t>(info.st_mtim.tv_sec) * 1000000000LL
                       + info.st_mtim.tv_nsec;
    return nanos ^ (static_cast<std::int64_t>(info.st_size) << 1);
}
}  // namespace

std::int64_t Lexicon::fileStamp() const {
    // WAL 模式下写入先进 -wal 文件，主库 mtime 不变，必须一起检测
    return fileStampOf(path_)
           ^ (fileStampOf(path_ + "-wal") * 31)
           ^ (fileStampOf(path_ + "-shm") * 131);
}

void Lexicon::load() {
    std::lock_guard<std::mutex> lock(dbMutex_);
    if (!db_) return;
    dbStamp_ = fileStamp();

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "SELECT text, pinyin, syllables, abbr, base_freq, user_freq, source, lang "
        "FROM word", -1, &stmt, nullptr);

    entries_.clear();
    byPinyin_.clear();
    fuzzyIndex_.clear();
    byAbbr_.clear();
    byText_.clear();
    englishFreq_.clear();
    sortedPinyins_.clear();
    syllables_.clear();
    prefixes_.clear();
    removed_.clear();

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Entry entry;
        entry.text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        entry.pinyin = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        entry.syllables = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
        entry.abbr = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 3));
        entry.base = sqlite3_column_int64(stmt, 4);
        entry.user = sqlite3_column_int64(stmt, 5);
        entry.source = sqlite3_column_int(stmt, 6);
        entry.lang = sqlite3_column_int(stmt, 7);

        const std::size_t index = entries_.size();
        entries_.push_back(std::move(entry));
        const auto& saved = entries_.back();
        byPinyin_[saved.pinyin].push_back(index);
        if (saved.lang == 0 && !saved.syllables.empty()) {
            fuzzyIndex_[syllablesToFuzzyKey(saved.syllables)].push_back(index);
        }
        byAbbr_[saved.abbr].push_back(index);
        byText_[saved.text].push_back(index);
        if (saved.lang == 1) {
            englishFreq_[saved.pinyin] = saved.frequency();
        }
        if (saved.lang == 0 && !saved.syllables.empty()) {
            std::istringstream stream(saved.syllables);
            std::string part;
            while (std::getline(stream, part, ' ')) {
                if (part.empty()) continue;
                syllables_.insert(part);
                for (std::size_t i = 1; i <= part.size(); ++i) {
                    prefixes_.insert(part.substr(0, i));
                }
            }
        }
    }
    sqlite3_finalize(stmt);

    sortedPinyins_.reserve(byPinyin_.size());
    for (const auto& pair : byPinyin_) {
        sortedPinyins_.push_back(pair.first);
    }
    std::sort(sortedPinyins_.begin(), sortedPinyins_.end());

    // 单个容错键可能聚集上万词条。按音节数分层保留高频项，
    // 避免单字词频远高于词组时把多音节词全部挤掉。
    constexpr std::size_t kMaxFuzzyPerKey = 300;
    constexpr std::size_t kMaxFuzzyPerLength = 120;
    for (auto& pair : fuzzyIndex_) {
        auto& indices = pair.second;
        if (indices.size() <= kMaxFuzzyPerKey) continue;
        std::sort(indices.begin(), indices.end(), [this](std::size_t l, std::size_t r) {
            const Entry& a = entries_[l];
            const Entry& b = entries_[r];
            const auto len = [](const Entry& e) {
                return static_cast<std::size_t>(
                    std::count(e.syllables.begin(), e.syllables.end(), ' ')) + 1;
            };
            const std::size_t la = len(a);
            const std::size_t lb = len(b);
            if (la != lb) return la > lb;
            return a.frequency() > b.frequency();
        });
        std::vector<std::size_t> kept;
        kept.reserve(kMaxFuzzyPerKey);
        std::size_t lastLen = 0;
        std::size_t perLen = 0;
        for (std::size_t index : indices) {
            const Entry& e = entries_[index];
            const std::size_t syllables = static_cast<std::size_t>(
                std::count(e.syllables.begin(), e.syllables.end(), ' ')) + 1;
            if (syllables != lastLen) {
                lastLen = syllables;
                perLen = 0;
            }
            if (perLen++ >= kMaxFuzzyPerLength) continue;
            kept.push_back(index);
            if (kept.size() >= kMaxFuzzyPerKey) break;
        }
        indices.swap(kept);
    }
}

void Lexicon::checkExternalChange() const {
    // 本进程写入后会同步 dbStamp_，所以这里只会发现外部进程（设置面板）的改动
    if (db_ && fileStamp() != dbStamp_) {
        const_cast<Lexicon*>(this)->load();
    }
}

void Lexicon::markDbChanged() {
    // 只更新指纹，标记本进程写入已被内存同步；不做 checkpoint（那是磁盘同步，很慢）
    if (db_) dbStamp_ = fileStamp();
}

std::string Lexicon::path() const {
    return lexiconPath();
}

void Lexicon::sortByFrequency(std::vector<const Entry*>& entries) {
    // 与 SQLite 的 ORDER BY freq DESC 保持一致：同分时保持原有行序
    std::stable_sort(entries.begin(), entries.end(), [](const Entry* l, const Entry* r) {
        return l->frequency() > r->frequency();
    });
}

std::size_t Lexicon::findIndex(const std::string& pinyin, const std::string& text) const {
    auto it = byText_.find(text);
    if (it == byText_.end()) return entries_.size();
    for (std::size_t index : it->second) {
        if (!removed_.count(index) && entries_[index].pinyin == pinyin) {
            return index;
        }
    }
    return entries_.size();
}

std::vector<LexiconEntry> Lexicon::byPinyin(const std::string& pinyin) const {
    checkExternalChange();
    std::vector<LexiconEntry> result;
    auto it = byPinyin_.find(pinyin);
    if (it == byPinyin_.end()) return result;

    std::vector<const Entry*> matches;
    matches.reserve(it->second.size());
    for (std::size_t index : it->second) {
        if (!removed_.count(index)) matches.push_back(&entries_[index]);
    }
    sortByFrequency(matches);
    const std::size_t limit = std::min<std::size_t>(matches.size(), 200);
    for (std::size_t i = 0; i < limit; ++i) result.push_back(toPublic(*matches[i]));
    return result;
}

std::vector<LexiconEntry> Lexicon::byPinyinMatchingBreaks(
    const std::string& pinyin, const std::vector<std::size_t>& breaks) const {
    checkExternalChange();
    std::vector<LexiconEntry> result;
    if (breaks.empty()) return byPinyin(pinyin);
    auto it = byPinyin_.find(pinyin);
    if (it == byPinyin_.end()) return result;

    std::vector<const Entry*> matches;
    for (const std::size_t index : it->second) {
        if (removed_.count(index)) continue;
        const Entry& entry = entries_[index];
        if (entry.lang != 0) continue;
        if (!matchesBreaks(entry.text, pinyin, breaks)) continue;
        matches.push_back(&entry);
    }
    sortByFrequency(matches);
    const std::size_t limit = std::min<std::size_t>(matches.size(), 100);
    for (std::size_t i = 0; i < limit; ++i) result.push_back(toPublic(*matches[i]));
    return result;
}

std::vector<LexiconEntry> Lexicon::byFuzzyPinyin(const std::string& pinyin) const {
    checkExternalChange();
    std::vector<LexiconEntry> result;
    auto it = fuzzyIndex_.find(fuzzyKey(pinyin));
    if (it == fuzzyIndex_.end()) return result;

    std::vector<const Entry*> matches;
    matches.reserve(it->second.size());
    for (std::size_t index : it->second) {
        if (removed_.count(index) || entries_[index].pinyin == pinyin) continue;
        matches.push_back(&entries_[index]);
    }
    // 优先给出与输入音节数一致的容错词（单字输入出单字、词组输入出词组），
    // 同长度内再按词频排序。
    const std::size_t targetSyllables = std::max<std::size_t>(1, (pinyin.size() + 5) / 6);
    std::stable_sort(matches.begin(), matches.end(),
                     [targetSyllables](const Entry* l, const Entry* r) {
        const auto syllablesOf = [](const Entry* e) {
            return static_cast<std::size_t>(
                std::count(e->syllables.begin(), e->syllables.end(), ' ')) + 1;
        };
        const auto diffOf = [targetSyllables, syllablesOf](const Entry* e) {
            return std::abs(static_cast<int>(syllablesOf(e))
                            - static_cast<int>(targetSyllables));
        };
        const int ld = diffOf(l);
        const int rd = diffOf(r);
        if (ld != rd) return ld < rd;
        return l->frequency() > r->frequency();
    });
    const std::size_t limit = std::min<std::size_t>(matches.size(), 60);
    for (std::size_t i = 0; i < limit; ++i) result.push_back(toPublic(*matches[i]));
    return result;
}

std::vector<LexiconEntry> Lexicon::byAbbr(const std::string& abbr) const {
    checkExternalChange();
    std::vector<LexiconEntry> result;
    auto it = byAbbr_.find(abbr);
    if (it == byAbbr_.end()) return result;

    std::vector<const Entry*> matches;
    matches.reserve(it->second.size());
    for (std::size_t index : it->second) {
        if (!removed_.count(index)) matches.push_back(&entries_[index]);
    }
    sortByFrequency(matches);
    const std::size_t limit = std::min<std::size_t>(matches.size(), 100);
    for (std::size_t i = 0; i < limit; ++i) result.push_back(toPublic(*matches[i]));
    return result;
}

void Lexicon::collectByPrefix(const std::string& pinyin,
                              std::vector<std::size_t>& indices) const {
    auto it = std::lower_bound(sortedPinyins_.begin(), sortedPinyins_.end(), pinyin);
    for (; it != sortedPinyins_.end() && it->compare(0, pinyin.size(), pinyin) == 0; ++it) {
        auto found = byPinyin_.find(*it);
        if (found == byPinyin_.end()) continue;
        for (std::size_t index : found->second) {
            if (!removed_.count(index)) indices.push_back(index);
        }
    }
}

std::vector<LexiconEntry> Lexicon::prefix(const std::string& pinyin) const {
    checkExternalChange();
    std::vector<LexiconEntry> result;
    if (pinyin.empty()) return result;

    std::vector<std::size_t> indices;
    collectByPrefix(pinyin, indices);
    // 恢复 SQLite rowid（内存行号）顺序，使同分词条的相对次序与 SQL 一致
    std::sort(indices.begin(), indices.end());

    std::vector<const Entry*> matches;
    matches.reserve(indices.size());
    for (std::size_t index : indices) matches.push_back(&entries_[index]);
    sortByFrequency(matches);
    const std::size_t limit = std::min<std::size_t>(matches.size(), 100);
    for (std::size_t i = 0; i < limit; ++i) result.push_back(toPublic(*matches[i]));
    return result;
}

std::vector<std::string> Lexicon::byText(const std::string& word) const {
    checkExternalChange();
    std::vector<std::string> result;
    auto it = byText_.find(word);
    if (it == byText_.end()) return result;
    for (std::size_t index : it->second) {
        if (!removed_.count(index)) result.push_back(entries_[index].pinyin);
    }
    return result;
}

bool Lexicon::matchesBreaks(const std::string& word, const std::string& pinyin,
                            const std::vector<std::size_t>& breaks) const {
    if (breaks.empty()) return true;
    checkExternalChange();
    auto it = byText_.find(word);
    if (it == byText_.end()) return false;
    for (const std::size_t index : it->second) {
        if (removed_.count(index) || entries_[index].lang != 0) continue;
        std::string joined;
        std::size_t pos = 0;
        std::size_t matched = 0;
        std::istringstream stream(entries_[index].syllables);
        std::string part;
        while (std::getline(stream, part, ' ')) {
            if (part.empty()) continue;
            joined += part;
            pos += part.size();
            if (matched < breaks.size() && pos == breaks[matched]) ++matched;
        }
        if (joined == pinyin && matched == breaks.size()) return true;
    }
    return false;
}

bool Lexicon::isSyllable(const std::string& syllable) const {
    checkExternalChange();
    return syllables_.count(syllable) != 0;
}

bool Lexicon::isPrefix(const std::string& prefix) const {
    checkExternalChange();
    return prefixes_.count(prefix) != 0;
}

bool Lexicon::isEnglishWord(const std::string& word) const {
    return englishFrequency(word) > 0;
}

long long Lexicon::englishFrequency(const std::string& word) const {
    checkExternalChange();
    auto it = englishFreq_.find(word);
    return it == englishFreq_.end() ? 0 : it->second;
}

std::vector<std::string> Lexicon::chars(const std::string& syllable) const {
    auto entries = byPinyin(syllable);
    std::vector<std::string> result;
    for (const auto& entry : entries) {
        if (entry.text.size() <= 3 && entry.lang == 0) {
            auto parts = splitUtf8(entry.text);
            if (parts.size() == 1) result.push_back(entry.text);
        }
    }
    return result;
}

void Lexicon::enqueue(PendingWrite write) {
    {
        std::lock_guard<std::mutex> lock(writeMutex_);
        pending_.push_back(std::move(write));
    }
    writeCv_.notify_one();
}

void Lexicon::learn(const std::string& text, const std::string& pinyin) {
    if (!db_ || text.empty()) return;
    // 立即更新内存，保证下一次候选查询马上反映学习结果
    const std::size_t index = findIndex(pinyin, text);
    if (index != entries_.size()) {
        entries_[index].user += 1;
        entries_[index].source = 2;
        if (entries_[index].lang == 1) {
            englishFreq_[pinyin] = entries_[index].frequency();
        }
    }
    // 持久化异步进行，避免每次选字都等磁盘 fsync
    enqueue({false, pinyin, text});
}

void Lexicon::associate(const std::string& prev, const std::string& next) {
    if (!db_ || prev.empty() || next.empty()) return;
    enqueue({true, prev, next});
}

void Lexicon::flushPending() {
    std::vector<PendingWrite> batch;
    {
        std::lock_guard<std::mutex> lock(writeMutex_);
        if (pending_.empty()) return;
        batch.swap(pending_);
    }

    // 一个事务批量写入：整批只 fsync 一次
    std::lock_guard<std::mutex> lock(dbMutex_);
    sqlite3_exec(db_, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* learnStmt = nullptr;
    sqlite3_prepare_v2(db_,
        "UPDATE word SET user_freq=user_freq+1, source=2 WHERE pinyin=? AND text=?",
        -1, &learnStmt, nullptr);
    sqlite3_stmt* assocStmt = nullptr;
    sqlite3_prepare_v2(db_,
        "INSERT INTO association(prev,next,weight) VALUES(?,?,1) "
        "ON CONFLICT(prev,next) DO UPDATE SET weight=weight+1",
        -1, &assocStmt, nullptr);

    for (const auto& write : batch) {
        if (write.associate) {
            sqlite3_bind_text(assocStmt, 1, write.pinyin.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(assocStmt, 2, write.text.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(assocStmt);
            sqlite3_reset(assocStmt);
        } else {
            sqlite3_bind_text(learnStmt, 1, write.pinyin.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(learnStmt, 2, write.text.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(learnStmt);
            sqlite3_reset(learnStmt);
        }
    }
    sqlite3_finalize(learnStmt);
    sqlite3_finalize(assocStmt);
    sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr);
    dbStamp_ = fileStamp();
}

void Lexicon::flushLoop() {
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(writeMutex_);
            writeCv_.wait_for(lock, std::chrono::milliseconds(300), [this] {
                return writerStop_ || !pending_.empty();
            });
            if (writerStop_ && pending_.empty()) break;
        }
        flushPending();
    }
}

std::vector<std::pair<std::string, long long>> Lexicon::associations(
    const std::string& prev) const {
    checkExternalChange();
    std::vector<std::pair<std::string, long long>> result;
    std::lock_guard<std::mutex> lock(dbMutex_);
    if (!db_) return result;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "SELECT next, weight FROM association WHERE prev=? ORDER BY weight DESC LIMIT 10",
        -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, prev.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        result.emplace_back(
            reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)),
            sqlite3_column_int64(stmt, 1));
    }
    sqlite3_finalize(stmt);
    return result;
}

bool Lexicon::addWord(const std::string& pinyin, const std::string& text) {
    if (!db_ || pinyin.empty() || text.empty()) return false;
    checkExternalChange();
    std::vector<std::string> syllables;
    std::istringstream stream(pinyin);
    std::string item;
    std::string full;
    std::string abbr;
    while (std::getline(stream, item, ' ')) {
        syllables.push_back(item);
        full += item;
        abbr += item.empty() ? '\0' : item[0];
    }
    if (syllables.empty()) return false;

    std::string joined;
    for (std::size_t i = 0; i < syllables.size(); ++i) {
        if (i) joined += ' ';
        joined += syllables[i];
    }

    std::lock_guard<std::mutex> lock(dbMutex_);
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "INSERT INTO word(pinyin,syllables,abbr,text,base_freq,user_freq,source,lang) "
        "VALUES(?,?,?,?,0,0,1,0) ON CONFLICT(pinyin,text) DO UPDATE SET source=1",
        -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, full.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, joined.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, abbr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, text.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    if (!ok) return false;

    const std::size_t existing = findIndex(full, text);
    if (existing != entries_.size()) {
        removed_.erase(existing);
        entries_[existing].source = 1;
    } else {
        Entry entry;
        entry.text = text;
        entry.pinyin = full;
        entry.syllables = joined;
        entry.abbr = abbr;
        entry.source = 1;
        entry.lang = 0;
        const std::size_t index = entries_.size();
        entries_.push_back(std::move(entry));
        const auto& saved = entries_.back();
        byPinyin_[saved.pinyin].push_back(index);
        fuzzyIndex_[fuzzyKey(saved.pinyin)].push_back(index);
        byAbbr_[saved.abbr].push_back(index);
        byText_[saved.text].push_back(index);
        auto low = std::lower_bound(sortedPinyins_.begin(), sortedPinyins_.end(), full);
        if (low == sortedPinyins_.end() || *low != full) {
            sortedPinyins_.insert(low, full);
        }
        for (const auto& syllable : syllables) {
            syllables_.insert(syllable);
            for (std::size_t i = 1; i <= syllable.size(); ++i) {
                prefixes_.insert(syllable.substr(0, i));
            }
        }
    }
    markDbChanged();
    return true;
}

bool Lexicon::removeWord(const std::string& pinyin, const std::string& text) {
    if (!db_) return false;
    checkExternalChange();
    std::lock_guard<std::mutex> lock(dbMutex_);
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_, "DELETE FROM word WHERE pinyin=? AND text=?", -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, pinyin.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, text.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    if (!ok) return false;

    const std::size_t index = findIndex(pinyin, text);
    if (index != entries_.size()) removed_.insert(index);
    markDbChanged();
    return true;
}

bool Lexicon::setFrequency(const std::string& pinyin, const std::string& text,
                           long long freq) {
    if (!db_) return false;
    checkExternalChange();
    std::lock_guard<std::mutex> lock(dbMutex_);
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "UPDATE word SET base_freq=? WHERE pinyin=? AND text=?", -1, &stmt, nullptr);
    sqlite3_bind_int64(stmt, 1, freq);
    sqlite3_bind_text(stmt, 2, pinyin.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, text.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    if (!ok) return false;

    const std::size_t index = findIndex(pinyin, text);
    if (index != entries_.size()) {
        entries_[index].base = freq;
        if (entries_[index].lang == 1) {
            englishFreq_[pinyin] = entries_[index].frequency();
        }
    }
    markDbChanged();
    return true;
}

void Lexicon::refresh() {
    load();
}

void Lexicon::warmup() {
    // 实例构造即 load() 全表；显式触发一次确保索引就绪
    instance();
}

Lexicon::Stats Lexicon::stats() const {
    checkExternalChange();
    Stats result;
    std::lock_guard<std::mutex> lock(dbMutex_);
    if (!db_) return result;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "SELECT count(*), "
        "sum(CASE WHEN lang=0 THEN 1 ELSE 0 END), "
        "sum(CASE WHEN lang=1 THEN 1 ELSE 0 END), "
        "sum(CASE WHEN source=1 THEN 1 ELSE 0 END), "
        "sum(CASE WHEN source=2 THEN 1 ELSE 0 END) FROM word",
        -1, &stmt, nullptr);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result.total = sqlite3_column_int64(stmt, 0);
        result.chinese = sqlite3_column_int64(stmt, 1);
        result.english = sqlite3_column_int64(stmt, 2);
        result.user = sqlite3_column_int64(stmt, 3);
        result.learned = sqlite3_column_int64(stmt, 4);
    }
    sqlite3_finalize(stmt);

    stmt = nullptr;
    sqlite3_prepare_v2(db_, "SELECT count(*) FROM association", -1, &stmt, nullptr);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result.associations = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<LexiconEntry> Lexicon::search(const std::string& query) const {
    checkExternalChange();
    std::vector<LexiconEntry> result;
    if (query.empty()) return result;
    for (const auto& entry : entries_) {
        if (removed_.count(&entry - entries_.data())) continue;
        if (entry.text.find(query) != std::string::npos
            || entry.pinyin.find(query) != std::string::npos) {
            result.push_back(toPublic(entry));
            if (result.size() >= 100) break;
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& l, const auto& r) {
        return l.frequency > r.frequency;
    });
    return result;
}

}  // namespace cnime
