#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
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

// 词库全量常驻内存；SQLite 仅作持久化与写入后端。
// 公共查询接口保持原有语义不变。
class Lexicon {
public:
    static Lexicon& instance();

    std::vector<LexiconEntry> byPinyin(const std::string& pinyin) const;
    // 精确拼音下按主动断点过滤全部词条（不受 byPinyin 的条数上限影响）
    std::vector<LexiconEntry> byPinyinMatchingBreaks(
        const std::string& pinyin, const std::vector<std::size_t>& breaks) const;
    // 音近容错查询（平翘舌、前后鼻音、n/l、f/h），不包含精确匹配项
    std::vector<LexiconEntry> byFuzzyPinyin(const std::string& pinyin) const;
    std::vector<LexiconEntry> byAbbr(const std::string& abbr) const;
    std::vector<LexiconEntry> prefix(const std::string& pinyin) const;
    std::vector<std::string> byText(const std::string& word) const;
    // 词条是否有某个读音的音节边界包含全部主动断点
    bool matchesBreaks(const std::string& word, const std::string& pinyin,
                       const std::vector<std::size_t>& breaks) const;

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

    // 外部写入数据库后刷新内存视图
    void refresh();
    void warmup();  // 预加载全表到内存（引擎启动时调用）
    std::string path() const;

    Lexicon(const Lexicon&) = delete;
    Lexicon& operator=(const Lexicon&) = delete;

private:
    Lexicon();
    ~Lexicon();

    struct Entry {
        std::string pinyin;
        std::string syllables;
        std::string abbr;
        std::string text;
        long long base = 0;
        long long user = 0;
        int source = 0;
        int lang = 0;

        long long frequency() const { return base + user; }
    };

    static LexiconEntry toPublic(const Entry& entry) {
        return {entry.text, entry.frequency(), entry.source, entry.lang};
    }
    static void sortByFrequency(std::vector<const Entry*>& entries);
    void collectByPrefix(const std::string& pinyin, std::vector<std::size_t>& indices) const;

    void load();
    void markDbChanged();
    void checkExternalChange() const;
    std::int64_t fileStamp() const;

    // 异步写回：选字只更新内存并入队，后台线程批量落盘
    struct PendingWrite {
        bool associate = false;  // false=learn, true=associate
        std::string pinyin;
        std::string text;
    };
    void enqueue(PendingWrite write);
    void flushLoop();
    void flushPending();

    std::size_t findIndex(const std::string& pinyin, const std::string& text) const;

    sqlite3* db_ = nullptr;
    mutable std::mutex dbMutex_;  // 保护所有对 db_ 的并发访问
    std::mutex writeMutex_;
    std::condition_variable writeCv_;
    std::vector<PendingWrite> pending_;
    bool writerStop_ = false;
    std::thread writer_;
    std::string path_;
    std::int64_t dbStamp_ = 0;

    std::vector<Entry> entries_;
    std::unordered_map<std::string, std::vector<std::size_t>> byPinyin_;
    std::unordered_map<std::string, std::vector<std::size_t>> fuzzyIndex_;
    std::unordered_map<std::string, std::vector<std::size_t>> byAbbr_;
    std::unordered_map<std::string, std::vector<std::size_t>> byText_;
    std::unordered_map<std::string, long long> englishFreq_;
    std::vector<std::string> sortedPinyins_;
    std::unordered_set<std::string> syllables_;
    std::unordered_set<std::string> prefixes_;
    std::unordered_set<std::size_t> removed_;
};

}  // namespace cnime
