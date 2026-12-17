#pragma once

#include <string>
#include <unordered_set>
#include <vector>

struct sqlite3;

namespace cnime {

struct LexiconEntry {
    std::string text;
    long long frequency = 0;
    int source = 0;
    int lang = 0;
};

class Lexicon {
public:
    static Lexicon& instance();

    std::vector<LexiconEntry> byPinyin(const std::string& pinyin) const;
    std::vector<LexiconEntry> byAbbr(const std::string& abbr) const;
    std::vector<LexiconEntry> prefix(const std::string& pinyin) const;
    std::vector<std::string> byText(const std::string& word) const;

    bool isSyllable(const std::string& syllable) const;
    bool isPrefix(const std::string& prefix) const;
    bool isEnglishWord(const std::string& word) const;
    long long englishFrequency(const std::string& word) const;
    std::vector<std::string> chars(const std::string& syllable) const;

    // 学习：选词后累加用户词频
    void learn(const std::string& text, const std::string& pinyin);

    // 联想
    void associate(const std::string& prev, const std::string& next);
    std::vector<std::pair<std::string, long long>> associations(const std::string& prev) const;

    // 词库管理
    bool addWord(const std::string& pinyin, const std::string& text);
    bool removeWord(const std::string& pinyin, const std::string& text);
    bool setFrequency(const std::string& pinyin, const std::string& text, long long freq);

    struct Stats {
        long long total = 0;
        long long chinese = 0;
        long long english = 0;
        long long user = 0;
        long long learned = 0;
        long long associations = 0;
    };
    Stats stats() const;

    // 搜索词条（按拼音或词，返回 100 条）
    std::vector<LexiconEntry> search(const std::string& query) const;

    std::string path() const;

    Lexicon(const Lexicon&) = delete;
    Lexicon& operator=(const Lexicon&) = delete;

private:
    Lexicon();
    ~Lexicon();
    void loadSyllables();

    sqlite3* db_ = nullptr;
    std::unordered_set<std::string> syllables_;
    std::unordered_set<std::string> prefixes_;
};

}  // namespace cnime
