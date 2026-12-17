// 从系统词表生成 cnime 的 SQLite 词库。
// 数据源: ibus-table (pinyin_table.txt.bz2 + phrase.txt.bz2) 与 libpinyin english.db

#include <sqlite3.h>

#include <algorithm>
#include <bzlib.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

const char* kPinyinTable = "/usr/share/ibus-table/data/pinyin_table.txt.bz2";
const char* kPhraseTable = "/usr/share/ibus-table/data/phrase.txt.bz2";
const char* kEnglishDb = "/usr/share/ibus-libpinyin/db/english.db";
const char* kSchema = "sql/schema.sql";

struct Reading {
    std::string syllable;
    long long freq;
};

// bz2 line reader using a buffer.
class BzLineReader {
public:
    explicit BzLineReader(const char* path) : file_(BZ2_bzopen(path, "rb")) {}
    ~BzLineReader() { if (file_) BZ2_bzclose(file_); }

    bool next(std::string& line) {
        if (!file_) return false;
        while (true) {
            if (!buffer_.empty()) {
                auto pos = buffer_.find('\n');
                if (pos != std::string::npos) {
                    line = pending_ + buffer_.substr(0, pos);
                    pending_.clear();
                    buffer_.erase(0, pos + 1);
                    return true;
                }
                pending_ += buffer_;
                buffer_.clear();
            }
            char chunk[8192];
            int read = BZ2_bzRead(&error_, file_, chunk, sizeof(chunk));
            if (read <= 0) {
                if (!pending_.empty()) {
                    line = pending_;
                    pending_.clear();
                    return true;
                }
                return false;
            }
            buffer_.assign(chunk, read);
        }
    }

private:
    BZFILE* file_ = nullptr;
    int error_ = BZ_OK;
    std::string buffer_;
    std::string pending_;
};

std::vector<std::string> splitFields(const std::string& text, char sep) {
    std::vector<std::string> result;
    std::istringstream stream(text);
    std::string item;
    while (std::getline(stream, item, sep)) {
        if (!item.empty()) result.push_back(item);
    }
    return result;
}

std::string stripTone(const std::string& reading) {
    std::string result;
    for (char c : reading) {
        if (c >= '0' && c <= '9') break;
        result += c;
    }
    return result;
}

// UTF-8 codepoint → vector of bytes
std::vector<std::string> utf8Chars(const std::string& text) {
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

std::string lowerAscii(std::string text) {
    for (char& c : text) if (c >= 'A' && c <= 'Z') c += 32;
    return text;
}

std::string abbreviate(const std::vector<std::string>& syllables) {
    std::string result;
    for (const auto& s : syllables) if (!s.empty()) result += s[0];
    return result;
}

void execSql(sqlite3* db, const char* sql) {
    char* err = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        std::cerr << "SQL 错误: " << (err ? err : "?") << "\n";
        if (err) sqlite3_free(err);
        std::exit(1);
    }
}

int run(int argc, char** argv) {
    std::string output = argc > 1 ? argv[1] : "build/lexicon.db";
    std::string root = argc > 2 ? argv[2] : ".";

    std::remove(output.c_str());
    sqlite3* db = nullptr;
    if (sqlite3_open(output.c_str(), &db) != SQLITE_OK) {
        std::cerr << "无法创建数据库: " << output << "\n";
        return 1;
    }

    std::string schemaPath = root + "/" + kSchema;
    std::ifstream schemaFile(schemaPath);
    std::stringstream schemaBuffer;
    schemaBuffer << schemaFile.rdbuf();
    execSql(db, schemaBuffer.str().c_str());
    execSql(db, "PRAGMA synchronous=OFF; PRAGMA journal_mode=OFF; BEGIN TRANSACTION;");

    // 字 → 所有读音 (strip tone)，按常用度排序
    std::unordered_map<std::string, std::vector<std::string>> charPinyin;
    {
        BzLineReader reader(kPinyinTable);
        std::string line;
        while (reader.next(line)) {
            auto fields = splitFields(line, '\t');
            if (fields.size() != 3) continue;
            auto readings = splitFields(fields[1], ' ');
            std::vector<std::string> syllables;
            for (const auto& reading : readings) {
                std::string s = stripTone(reading);
                if (!s.empty() && std::find(syllables.begin(), syllables.end(), s) == syllables.end()) {
                    syllables.push_back(s);
                }
            }
            if (!syllables.empty()) charPinyin[fields[0]] = syllables;
        }
        std::cout << "单字读音: " << charPinyin.size() << "\n";
    }

    sqlite3_stmt* insert = nullptr;
    sqlite3_prepare_v2(db,
        "INSERT OR IGNORE INTO word(pinyin,syllables,abbr,text,base_freq,source,lang) "
        "VALUES(?,?,?,?,?,0,0)", -1, &insert, nullptr);

    auto insertWord = [&](const std::string& pinyin, const std::vector<std::string>& syllables,
                          const std::string& text, long long freq) {
        std::string abbr = abbreviate(syllables);
        sqlite3_bind_text(insert, 1, pinyin.c_str(), -1, SQLITE_TRANSIENT);
        std::string joined;
        for (std::size_t i = 0; i < syllables.size(); ++i) {
            if (i) joined += ' ';
            joined += syllables[i];
        }
        sqlite3_bind_text(insert, 2, joined.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert, 3, abbr.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert, 4, text.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insert, 5, static_cast<sqlite3_int64>(freq));
        sqlite3_step(insert);
        sqlite3_reset(insert);
    };

    // 单字
    {
        BzLineReader reader(kPinyinTable);
        std::string line;
        while (reader.next(line)) {
            auto fields = splitFields(line, '\t');
            if (fields.size() != 3) continue;
            long long freq = std::atoll(fields[2].c_str());
            if (freq < 10000000) continue;  // 常用字阈值
            auto readings = splitFields(fields[1], ' ');
            if (readings.empty()) continue;
            std::string syllable = stripTone(readings[0]);
            if (syllable.empty()) continue;
            insertWord(syllable, {syllable}, fields[0], freq);
        }
    }
    std::cout << "单字已导入\n";

    // 词组 + 自动注音
    long long phraseCount = 0;
    {
        BzLineReader reader(kPhraseTable);
        std::string line;
        while (reader.next(line)) {
            auto pos = line.rfind(' ');
            if (pos == std::string::npos) continue;
            std::string text = line.substr(0, pos);
            long long freq = std::atoll(line.c_str() + pos + 1);
            auto chars = utf8Chars(text);
            if (chars.size() < 2 || chars.size() > 8) continue;

            // 取每个字的全部读音，生成组合（限制 512 种，避免爆炸）
            std::vector<std::vector<std::string>> perChar;
            bool ok = true;
            std::size_t combos = 1;
            for (const auto& ch : chars) {
                auto found = charPinyin.find(ch);
                if (found == charPinyin.end()) { ok = false; break; }
                const auto& options = found->second;
                if (combos > 512 / options.size()) { combos = 513; break; }
                combos *= options.size();
                perChar.push_back(options);
            }
            if (!ok || combos > 512) continue;

            std::vector<std::string> syllables(chars.size());
            std::function<void(std::size_t)> emit = [&](std::size_t idx) {
                if (idx == chars.size()) {
                    std::string pinyin;
                    for (const auto& s : syllables) pinyin += s;
                    insertWord(pinyin, syllables, text, freq);
                    return;
                }
                for (const auto& option : perChar[idx]) {
                    syllables[idx] = option;
                    emit(idx + 1);
                }
            };
            emit(0);
            ++phraseCount;
        }
    }
    std::cout << "词组已导入: " << phraseCount << "\n";

    // 英文单词（来自 libpinyin english.db）
    sqlite3* eng = nullptr;
    long long englishCount = 0;
    if (sqlite3_open(kEnglishDb, &eng) == SQLITE_OK) {
        sqlite3_stmt* stmt = nullptr;
        sqlite3_prepare_v2(eng, "select word, freq from english", -1, &stmt, nullptr);
        sqlite3_stmt* ins = nullptr;
        sqlite3_prepare_v2(db,
            "INSERT OR IGNORE INTO word(pinyin,syllables,abbr,text,base_freq,source,lang) "
            "VALUES(?,?,?,?,?,0,1)", -1, &ins, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string word = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            double freq = sqlite3_column_double(stmt, 1);
            word = lowerAscii(word);
            if (word.empty()) continue;
            sqlite3_bind_text(ins, 1, word.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 2, word.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 3, word.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 4, word.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(ins, 5, static_cast<sqlite3_int64>(freq * 10000000));
            sqlite3_step(ins);
            sqlite3_reset(ins);
            ++englishCount;
        }
        sqlite3_finalize(ins);
        sqlite3_finalize(stmt);
        sqlite3_close(eng);
    }
    std::cout << "英文已导入: " << englishCount << "\n";

    sqlite3_finalize(insert);
    execSql(db, "COMMIT;");
    execSql(db, "CREATE INDEX IF NOT EXISTS idx_word_pinyin ON word(pinyin);");
    execSql(db, "CREATE INDEX IF NOT EXISTS idx_word_abbr ON word(abbr);");
    execSql(db, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;");
    sqlite3_close(db);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    return run(argc, argv);
}
