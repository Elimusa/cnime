#include "candidate_engine.h"

#include "lexicon.h"
#include "syllable_splitter.h"
#include "text_utils.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace cnime {
namespace {

using Scored = std::vector<std::pair<std::string, int>>;

void addOnce(Scored& scored, const std::string& text, int score) {
    if (text.empty()) return;
    for (auto& entry : scored) {
        if (entry.first == text) {
            entry.second = std::max(entry.second, score);
            return;
        }
    }
    scored.emplace_back(text, score);
}

// 词频 → 候选分数。用 log 压缩，且限制跨度，确保不同来源的基础分差
// (精确词组/切分/组合) 不会被词频差压过。
// 单字词频 1e9 (log=9)、词组 1e5 (log=5)，乘 800 后差 3200，远小于基础分差。
int freqScore(long long freq) {
    if (freq <= 0) return 0;
    double value = std::log10(static_cast<double>(freq) + 1.0);
    return static_cast<int>(value * 800.0);
}

void scoreEntries(Scored& scored, const std::vector<LexiconEntry>& entries,
                  int base, int limit) {
    int count = 0;
    for (const auto& entry : entries) {
        if (count++ >= limit) break;
        addOnce(scored, entry.text, base + freqScore(entry.frequency));
    }
}

bool topScoreValid(const std::pair<long long, std::string>& value) {
    return value.first > 0 && !value.second.empty();
}

// 常见的两字母英文单词（排除缩写碎片如 wh/th/st/re）
bool isCommonTwoLetterWord(const std::string& w) {
    static const std::vector<std::string> common = {
        "am","an","as","at","be","by","do","go","he","hi","if","in","is","it",
        "me","my","no","of","on","or","so","to","up","us","we"
    };
    return std::find(common.begin(), common.end(), w) != common.end();
}

// 把连续英文切成单词序列（如 thanksverymuch -> thanks very much）。
// DP 求最优切分：优先长词、高频词，至少两个词才输出。
void scoreEnglishPhrase(Scored& scored, const std::string& raw) {
    if (raw.size() < 6) return;
    const Lexicon& lexicon = Lexicon::instance();
    const std::size_t n = raw.size();
    const std::size_t kMaxWord = 15;

    std::vector<std::pair<long long, std::string>> best(n + 1, {0, ""});
    std::vector<int> wordCount(n + 1, 0);
    for (int i = static_cast<int>(n) - 1; i >= 0; --i) {
        long long top = -1;
        std::string topText;
        int topCount = 0;
        const std::size_t limit = std::min(kMaxWord, n - i);
        for (std::size_t len = limit; len >= 1; --len) {
            const std::string word = raw.substr(i, len);
            const long long freq = lexicon.englishFrequency(word);
            if (freq <= 0) continue;
            // 单字母词只允许高频的 i/a；两字母词限定常用词，排除 wh/th/st 等缩写碎片
            if (len == 1 && word != "i" && word != "a") continue;
            if (len == 2 && !isCommonTwoLetterWord(word)) continue;
            if (wordCount[i + len] == 0 && i + len != n) continue;  // 后续必须能切开
            // 每个词扣固定开销：切的词越多扣分越多，避免把长词切成碎片
            const long long score = freqScore(freq) - 2000;
            const long long total = score + best[i + len].first;
            if (total > top) {
                top = total;
                topText = word + (i + len == n ? "" : " " + best[i + len].second);
                topCount = 1 + wordCount[i + len];
            }
        }
        best[i] = {top, topText};
        wordCount[i] = topCount;
    }

    if (wordCount[0] >= 2 && !best[0].second.empty()) {
        addOnce(scored, best[0].second, 230000 + freqScore(best[0].first));
    }
}

// 判断一个词是否能由当前拼音打出（精确或前缀匹配其某个读音）
bool wordMatchesPinyin(const Lexicon& lexicon, const std::string& word,
                       const std::string& raw) {
    // 找这个词的所有读音
    auto candidates = lexicon.byText(word);
    for (const auto& pinyin : candidates) {
        if (pinyin == raw || (pinyin.size() > raw.size()
                              && pinyin.compare(0, raw.size(), raw) == 0)) {
            return true;
        }
    }
    return false;
}

// 把音节序列用词典递推拼成整句候选（最长词优先）。
void scoreComposition(Scored& scored, const std::vector<std::string>& parts,
                      const std::string& raw, int base) {
    (void)raw;
    const std::size_t n = parts.size();
    if (n < 2) return;

    // best[i]: 从音节 i 开始的最优拼接 { 分数, 文本 }
    std::vector<std::pair<long long, std::string>> best(n + 1, {0, ""});
    for (int i = static_cast<int>(n) - 1; i >= 0; --i) {
        long long topScore = -1;
        std::string topText;
        // 尝试用 4 到 1 个音节组成词
        for (std::size_t len = std::min<std::size_t>(4, n - i); len >= 1; --len) {
            std::string key;
            for (std::size_t k = 0; k < len; ++k) key += parts[i + k];
            auto entries = Lexicon::instance().byPinyin(key);
            if (entries.empty()) continue;
            const auto& word = entries.front();  // 词频最高
            // 最长匹配优先：音节数主导，词频只做小幅微调。
            // 词库里单字字频(1e9)远高于词组(1e4)，若直接比词频会让
            // "我+不+是"压过"我+不是"。所以给每个词按音节数发基础分，
            // 词频仅 /100 微调(0~80)，既保证最长匹配，又能在同长度词里择优。
            const long long wordScore = 1000 + static_cast<long long>(len - 1) * 6000
                                        + freqScore(word.frequency) / 100;
            const long long total = wordScore + best[i + len].first;
            if (total > topScore) {
                topScore = total;
                topText = word.text + best[i + len].second;
            }
        }
        best[i] = {topScore, topText};
    }

    if (topScoreValid(best[0])) {
        addOnce(scored, best[0].second, base + static_cast<int>(best[0].first));
    }
}

}  // namespace

CandidateEngine::CandidateEngine(Settings settings) : settings_(std::move(settings)) {
    loadCustomPhrases();
}

int CandidateEngine::pageSize() const {
    return settings_.candidateCount;
}

bool CandidateEngine::horizontalLayout() const {
    return settings_.horizontalLayout;
}

void CandidateEngine::loadCustomPhrases() {
    std::istringstream stream(settings_.customPhrases);
    std::string line;
    while (std::getline(stream, line)) {
        const auto separator = line.find(';');
        if (separator == std::string::npos) continue;
        const std::string pinyin = line.substr(0, separator);
        const std::string words = line.substr(separator + 1);
        const auto parts = text::splitFields(pinyin, ' ');
        if (parts.empty()) continue;
        std::string full;
        std::string abbr;
        for (const auto& part : parts) {
            full += part;
            abbr += part[0];
        }
        for (const auto& word : text::splitFields(words, ' ')) {
            custom_full_[full].push_back(word);
            if (parts.size() >= 2) custom_abbr_[abbr].push_back(word);
        }
    }
}

std::vector<std::string> CandidateEngine::query(const std::string& input,
                                                const std::string& context) const {
    const std::string lowered = text::toLowerAscii(input);
    // 主动分隔符 ' 表示强制音节边界，如 xi'an -> raw="xian", breaks={2}
    std::string raw;
    std::vector<std::size_t> breaks;
    raw.reserve(lowered.size());
    for (const char c : lowered) {
        if (c == '\'') {
            if (!raw.empty() && (breaks.empty() || breaks.back() != raw.size())) {
                breaks.push_back(raw.size());
            }
        } else {
            raw += c;
        }
    }
    if (raw.empty()) return {};
    for (char c : raw) {
        if (c < 'a' || c > 'z') return {};
    }

    Lexicon& lexicon = Lexicon::instance();
    Scored scored;

    // 全拼精确匹配：有主动断点时，音节边界符合断点的词条优先。
    const auto exact = lexicon.byPinyin(raw);
    if (breaks.empty()) {
        scoreEntries(scored, exact, 300000, 100);
    } else {
        const auto matching = lexicon.byPinyinMatchingBreaks(raw, breaks);
        std::vector<LexiconEntry> others;
        for (const auto& entry : exact) {
            if (!lexicon.matchesBreaks(entry.text, raw, breaks)) others.push_back(entry);
        }
        scoreEntries(scored, matching, 300000, 100);
        scoreEntries(scored, others, 140000, 40);
    }

    // 音节切分后匹配词组 + 整句组合；断点作为强制音节边界传入。
    // split 按最长音节优先排序，越靠前的切分越可信，组合基础分依次递减。
    auto splits = SyllableSplitter::split(raw, breaks);
    int splitRank = 0;
    for (const auto& parts : splits) {
        if (parts.size() < 2) continue;
        std::string joined;
        for (const auto& part : parts) joined += part;
        scoreEntries(scored, lexicon.byPinyin(joined), 290000, 50);
        // 前 8 个切分参与整句组合，越靠前基础分越高
        if (splitRank < 8) {
            scoreComposition(scored, parts, raw, 280000 - splitRank * 1000);
        }
        ++splitRank;
    }

    // 长拼音（多音节）时，额外加入首音节的单字候选，供逐字挑选。
    // 分数低于词组候选，需翻页；选字后由 InputState 去掉该音节继续输入。
    if (!splits.empty()) {
        const auto& firstParts = splits.front();
        if (firstParts.size() >= 2) {
            const auto chars = lexicon.chars(firstParts.front());
            int index = 0;
            for (const auto& character : chars) {
                addOnce(scored, character, 150000 - index++);
                if (index >= 40) break;
            }
        }
    }

    // 前缀匹配（正在输入长词），同样优先符合主动断点的词条
    const auto prefixes = lexicon.prefix(raw);
    if (breaks.empty()) {
        scoreEntries(scored, prefixes, (raw.size() >= 2 ? 250000 : 0), 40);
    } else {
        std::vector<LexiconEntry> matching;
        std::vector<LexiconEntry> others;
        for (const auto& entry : prefixes) {
            if (lexicon.matchesBreaks(entry.text, raw, breaks)) matching.push_back(entry);
            else others.push_back(entry);
        }
        scoreEntries(scored, matching, 250000, 40);
        scoreEntries(scored, others, 130000, 20);
    }

    // 简拼
    if (settings_.abbreviation && raw.size() >= 2) {
        scoreEntries(scored, lexicon.byAbbr(raw), 200000, 40);
    }

    // 英文精确单词（与输入原文一致，按精确匹配计分而非当作拼音原文兜底）
    const long long exactEnglishFreq = lexicon.englishFrequency(raw);
    if (exactEnglishFreq > 0) {
        addOnce(scored, raw, 300000 + freqScore(exactEnglishFreq));
    }
    // 英文单词（输入纯字母时一起出）
    scoreEntries(scored, lexicon.byPinyin(raw), 180000, 20);
    // 连续英文词组（thanksverymuch -> thanks very much）
    scoreEnglishPhrase(scored, raw);

    // 联想：上一个提交词之后的常用词优先。
    // 只提升「当前拼音能打出」的联想词，避免无关联想词污染候选。
    if (!context.empty()) {
        for (const auto& [word, weight] : lexicon.associations(context)) {
            if (!wordMatchesPinyin(lexicon, word, raw)) continue;
            for (auto& entry : scored) {
                if (entry.first == word) {
                    // 只小幅提分，不越过单字候选
                    entry.second += 5000 + static_cast<int>(std::min<long long>(weight, 1000));
                    break;
                }
            }
        }
    }

    // 用户自定义词组（最高优先）
    for (const auto& [full, words] : custom_full_) {
        if (full == raw) {
            for (const auto& word : words) {
                addOnce(scored, word,
                        breaks.empty() || lexicon.matchesBreaks(word, raw, breaks) ? 320000 : 140000);
            }
        } else if (full.size() > raw.size() && full.compare(0, raw.size(), raw) == 0) {
            for (const auto& word : words) {
                addOnce(scored, word,
                        breaks.empty() || lexicon.matchesBreaks(word, raw, breaks) ? 270000 : 130000);
            }
        }
    }
    if (settings_.abbreviation && raw.size() >= 2) {
        for (const auto& [abbr, words] : custom_abbr_) {
            if (abbr == raw) {
                for (const auto& word : words) addOnce(scored, word, 220000);
            }
        }
    }

    // 音近容错（平翘舌、前后鼻音、n/l、f/h）单独成层：
    // 不越过前几条精确候选，也不会被精确长尾挤出候选列表。
    // byFuzzyPinyin 已按长词优先、词频微调排好序，这里保留其顺序。
    std::vector<std::string> fuzzy;
    if (raw.size() >= 2) {
        for (const auto& entry : lexicon.byFuzzyPinyin(raw)) {
            if (!breaks.empty() && !lexicon.matchesBreaks(entry.text, raw, breaks)) continue;
            fuzzy.push_back(entry.text);
        }
    }

    addOnce(scored, raw, 0);  // 原文兜底，排最后

    auto byScore = [](const auto& l, const auto& r) {
        if (l.second != r.second) return l.second > r.second;
        return l.first < r.first;
    };
    std::sort(scored.begin(), scored.end(), byScore);

    std::vector<std::string> result;
    // 返回足够多的候选以支持翻页；每页显示多少由 pageSize 决定。
    constexpr std::size_t kMaxResults = 300;
    constexpr std::size_t kExactHead = 6;
    constexpr std::size_t kFuzzyLimit = 8;
    std::size_t fuzzyAdded = 0;
    for (const auto& entry : scored) {
        if (result.size() >= kMaxResults) break;
        result.push_back(entry.first);
        if (result.size() == kExactHead) {
            for (const auto& item : fuzzy) {
                if (fuzzyAdded >= kFuzzyLimit) break;
                if (std::find(result.begin(), result.end(), item) != result.end()) continue;
                result.push_back(item);
                ++fuzzyAdded;
            }
        }
    }
    if (result.empty()) result.push_back(raw);
    else if (std::find(result.begin(), result.end(), raw) == result.end()
             && result.size() < kMaxResults) {
        result.push_back(raw);
    }
    return result;
}

}  // namespace cnime
