#include "lexicon.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sqlite3.h>
#include <sstream>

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

}  // namespace

Lexicon& Lexicon::instance() {
    static Lexicon instance;
    return instance;
}

Lexicon::Lexicon() {
    const std::string path = lexiconPath();
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::cerr << "无法打开词库: " << path << "\n";
        db_ = nullptr;
        return;
    }
    loadSyllables();
}

void Lexicon::loadSyllables() {
    if (!db_) return;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_, "SELECT DISTINCT syllables FROM word WHERE lang=0", -1, &stmt, nullptr);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* value = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        if (!value) continue;
        std::istringstream stream(value);
        std::string part;
        while (std::getline(stream, part, ' ')) {
            if (part.empty()) continue;
            syllables_.insert(part);
            for (std::size_t i = 1; i <= part.size(); ++i) {
                prefixes_.insert(part.substr(0, i));
            }
        }
    }
    sqlite3_finalize(stmt);
}

Lexicon::~Lexicon() {
    if (db_) sqlite3_close(db_);
}

std::string Lexicon::path() const {
    return lexiconPath();
}

std::vector<LexiconEntry> Lexicon::byPinyin(const std::string& pinyin) const {
    std::vector<LexiconEntry> result;
    if (!db_) return result;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "SELECT text, base_freq+user_freq, source, lang FROM word "
        "WHERE pinyin=? ORDER BY (base_freq+user_freq) DESC LIMIT 200",
        -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, pinyin.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        LexiconEntry entry;
        entry.text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        entry.frequency = sqlite3_column_int64(stmt, 1);
        entry.source = sqlite3_column_int(stmt, 2);
        entry.lang = sqlite3_column_int(stmt, 3);
        result.push_back(std::move(entry));
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<LexiconEntry> Lexicon::byAbbr(const std::string& abbr) const {
    std::vector<LexiconEntry> result;
    if (!db_) return result;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "SELECT text, base_freq+user_freq, source, lang FROM word "
        "WHERE abbr=? ORDER BY (base_freq+user_freq) DESC LIMIT 100",
        -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, abbr.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        LexiconEntry entry;
        entry.text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        entry.frequency = sqlite3_column_int64(stmt, 1);
        entry.source = sqlite3_column_int(stmt, 2);
        entry.lang = sqlite3_column_int(stmt, 3);
        result.push_back(std::move(entry));
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<LexiconEntry> Lexicon::prefix(const std::string& pinyin) const {
    std::vector<LexiconEntry> result;
    if (!db_) return result;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "SELECT text, base_freq+user_freq, source, lang FROM word "
        "WHERE pinyin LIKE ? ORDER BY (base_freq+user_freq) DESC LIMIT 100",
        -1, &stmt, nullptr);
    std::string pattern = pinyin + '%';
    sqlite3_bind_text(stmt, 1, pattern.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        LexiconEntry entry;
        entry.text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        entry.frequency = sqlite3_column_int64(stmt, 1);
        entry.source = sqlite3_column_int(stmt, 2);
        entry.lang = sqlite3_column_int(stmt, 3);
        result.push_back(std::move(entry));
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<std::string> Lexicon::byText(const std::string& word) const {
    std::vector<std::string> result;
    if (!db_) return result;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_, "SELECT pinyin FROM word WHERE text=?", -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, word.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        result.push_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);
    return result;
}

bool Lexicon::isSyllable(const std::string& syllable) const {
    return syllables_.count(syllable) != 0;
}

bool Lexicon::isEnglishWord(const std::string& word) const {
    return englishFrequency(word) > 0;
}

long long Lexicon::englishFrequency(const std::string& word) const {
    if (!db_ || word.empty()) return 0;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "SELECT base_freq+user_freq FROM word WHERE pinyin=? AND text=? AND lang=1 LIMIT 1",
        -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, word.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, word.c_str(), -1, SQLITE_TRANSIENT);
    long long freq = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        freq = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return freq;
}

bool Lexicon::isPrefix(const std::string& prefix) const {
    return prefixes_.count(prefix) != 0;
}

std::vector<std::string> Lexicon::chars(const std::string& syllable) const {
    std::vector<std::string> result;
    for (const auto& entry : byPinyin(syllable)) {
        if (entry.text.size() <= 3 && entry.lang == 0) {
            auto parts = splitUtf8(entry.text);
            if (parts.size() == 1) result.push_back(entry.text);
        }
    }
    return result;
}

void Lexicon::learn(const std::string& text, const std::string& pinyin) {
    if (!db_ || text.empty()) return;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "UPDATE word SET user_freq=user_freq+1, source=2 WHERE pinyin=? AND text=?",
        -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, pinyin.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, text.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

void Lexicon::associate(const std::string& prev, const std::string& next) {
    if (!db_ || prev.empty() || next.empty()) return;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "INSERT INTO association(prev,next,weight) VALUES(?,?,1) "
        "ON CONFLICT(prev,next) DO UPDATE SET weight=weight+1",
        -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, prev.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, next.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

std::vector<std::pair<std::string, long long>> Lexicon::associations(
    const std::string& prev) const {
    std::vector<std::pair<std::string, long long>> result;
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

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "INSERT INTO word(pinyin,syllables,abbr,text,base_freq,user_freq,source,lang) "
        "VALUES(?,?,?,?,0,0,1,0) ON CONFLICT(pinyin,text) DO UPDATE SET source=1",
        -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, full.c_str(), -1, SQLITE_TRANSIENT);
    std::string joined;
    for (std::size_t i = 0; i < syllables.size(); ++i) {
        if (i) joined += ' ';
        joined += syllables[i];
    }
    sqlite3_bind_text(stmt, 2, joined.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, abbr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, text.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Lexicon::removeWord(const std::string& pinyin, const std::string& text) {
    if (!db_) return false;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_, "DELETE FROM word WHERE pinyin=? AND text=?", -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, pinyin.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, text.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Lexicon::setFrequency(const std::string& pinyin, const std::string& text, long long freq) {
    if (!db_) return false;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "UPDATE word SET base_freq=? WHERE pinyin=? AND text=?", -1, &stmt, nullptr);
    sqlite3_bind_int64(stmt, 1, freq);
    sqlite3_bind_text(stmt, 2, pinyin.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, text.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

Lexicon::Stats Lexicon::stats() const {
    Stats result;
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
    std::vector<LexiconEntry> result;
    if (!db_ || query.empty()) return result;
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db_,
        "SELECT pinyin, text, base_freq+user_freq, source, lang FROM word "
        "WHERE text LIKE ? OR pinyin LIKE ? "
        "ORDER BY (base_freq+user_freq) DESC LIMIT 100",
        -1, &stmt, nullptr);
    std::string pattern = '%' + query + '%';
    sqlite3_bind_text(stmt, 1, pattern.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, pattern.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        LexiconEntry entry;
        entry.text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        entry.frequency = sqlite3_column_int64(stmt, 2);
        entry.source = sqlite3_column_int(stmt, 3);
        entry.lang = sqlite3_column_int(stmt, 4);
        result.push_back(std::move(entry));
    }
    sqlite3_finalize(stmt);
    return result;
}

}  // namespace cnime
