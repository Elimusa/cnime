// 从纯文本 YAML 词库编译生成 SQLite 数据库。
// 用法: compile_lexicon <output.db> <root_dir>
// root_dir 下需有 lexicon/zh/*.yml、lexicon/en/*.yml 与 sql/schema.sql。

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string trim(const std::string& text) {
    auto begin = text.begin();
    while (begin != text.end() && std::isspace(static_cast<unsigned char>(*begin))) ++begin;
    auto end = text.end();
    while (end != begin && std::isspace(static_cast<unsigned char>(*(end - 1)))) --end;
    return std::string(begin, end);
}

std::string withoutSpaces(const std::string& text) {
    std::string result;
    for (const char c : text) {
        if (!std::isspace(static_cast<unsigned char>(c))) result += c;
    }
    return result;
}

std::string initials(const std::string& syllables) {
    std::istringstream stream(syllables);
    std::string part;
    std::string result;
    while (stream >> part) {
        result += part.front();
    }
    return result;
}

struct Entry {
    std::string syllables;
    std::string word;
    long long frequency = 0;
};

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

std::string location(const fs::path& path, int line) {
    return path.string() + ":" + std::to_string(line);
}

void parseChinese(const fs::path& path, std::vector<Entry>& out) {
    std::ifstream file(path);
    if (!file) fail("无法打开 " + path.string());

    std::string line;
    std::string syllables;
    int lineNumber = 0;
    while (std::getline(file, line)) {
        ++lineNumber;
        const std::string text = trim(line);
        if (text.empty() || text.front() == '#') continue;

        const bool indented = !line.empty() && (line.front() == ' ' || line.front() == '\t');
        const auto colon = text.find(':');
        if (colon == std::string::npos) {
            fail(location(path, lineNumber) + " 缺少冒号: " + text);
        }
        const std::string key = trim(text.substr(0, colon));
        const std::string value = trim(text.substr(colon + 1));

        if (!indented) {
            if (key.empty() || !value.empty()) {
                fail(location(path, lineNumber) + " 音节行格式应为「音节:」: " + text);
            }
            syllables = key;
            continue;
        }

        if (syllables.empty()) {
            fail(location(path, lineNumber) + " 词条出现在音节行之前: " + text);
        }
        if (key.empty() || value.empty()) {
            fail(location(path, lineNumber) + " 词条格式应为「词: 频次」: " + text);
        }
        try {
            out.push_back({syllables, key, std::stoll(value)});
        } catch (const std::exception&) {
            fail(location(path, lineNumber) + " 词频不是整数: " + value);
        }
    }
}

void parseEnglish(const fs::path& path, std::vector<Entry>& out) {
    std::ifstream file(path);
    if (!file) fail("无法打开 " + path.string());

    std::string line;
    int lineNumber = 0;
    while (std::getline(file, line)) {
        ++lineNumber;
        const std::string text = trim(line);
        if (text.empty() || text.front() == '#') continue;

        const auto colon = text.find(':');
        if (colon == std::string::npos) {
            fail(location(path, lineNumber) + " 缺少冒号: " + text);
        }
        const std::string word = trim(text.substr(0, colon));
        const std::string value = trim(text.substr(colon + 1));
        if (word.empty() || value.empty()) {
            fail(location(path, lineNumber) + " 格式应为「单词: 词频」: " + text);
        }
        try {
            out.push_back({word, word, std::stoll(value)});
        } catch (const std::exception&) {
            fail(location(path, lineNumber) + " 词频不是整数: " + value);
        }
    }
}

void exec(sqlite3* db, const std::string& sql) {
    char* error = nullptr;
    if (sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &error) != SQLITE_OK) {
        const std::string message = error ? error : "未知错误";
        sqlite3_free(error);
        fail("SQL 执行失败: " + message);
    }
}

std::vector<fs::path> ymlFiles(const fs::path& directory) {
    std::vector<fs::path> files;
    if (!fs::is_directory(directory)) fail("找不到目录 " + directory.string());
    for (const auto& item : fs::directory_iterator(directory)) {
        if (item.path().extension() == ".yml") {
            files.push_back(item.path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "用法: compile_lexicon <output.db> <root_dir>\n";
        return 2;
    }

    try {
        const fs::path output = argv[1];
        const fs::path root = argv[2];
        const fs::path schemaPath = root / "sql" / "schema.sql";
        std::ifstream schemaFile(schemaPath);
        if (!schemaFile) fail("找不到 " + schemaPath.string());
        const std::string schema(
            (std::istreambuf_iterator<char>(schemaFile)), std::istreambuf_iterator<char>());

        fs::remove(output);
        sqlite3* db = nullptr;
        if (sqlite3_open(output.c_str(), &db) != SQLITE_OK) {
            fail("无法创建数据库 " + output.string());
        }

        exec(db, schema);
        exec(db, "BEGIN TRANSACTION;");

        sqlite3_stmt* statement = nullptr;
        const char* insertSql =
            "INSERT OR REPLACE INTO word "
            "(pinyin, syllables, abbr, text, base_freq, user_freq, source, lang) "
            "VALUES (?, ?, ?, ?, ?, 0, 0, ?)";
        if (sqlite3_prepare_v2(db, insertSql, -1, &statement, nullptr) != SQLITE_OK) {
            fail(std::string("无法准备插入语句: ") + sqlite3_errmsg(db));
        }

        auto insert = [&](const Entry& entry, int lang) {
            const std::string pinyin = lang == 0 ? withoutSpaces(entry.syllables) : entry.word;
            const std::string abbr = lang == 0 ? initials(entry.syllables) : entry.word;
            sqlite3_bind_text(statement, 1, pinyin.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(statement, 2, entry.syllables.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(statement, 3, abbr.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(statement, 4, entry.word.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(statement, 5, entry.frequency);
            sqlite3_bind_int(statement, 6, lang);
            if (sqlite3_step(statement) != SQLITE_DONE) {
                fail(std::string("插入失败: ") + sqlite3_errmsg(db));
            }
            sqlite3_reset(statement);
        };

        long long chineseCount = 0;
        for (const auto& file : ymlFiles(root / "lexicon" / "zh")) {
            std::vector<Entry> entries;
            parseChinese(file, entries);
            for (const auto& entry : entries) {
                insert(entry, 0);
            }
            chineseCount += static_cast<long long>(entries.size());
        }

        long long englishCount = 0;
        for (const auto& file : ymlFiles(root / "lexicon" / "en")) {
            std::vector<Entry> entries;
            parseEnglish(file, entries);
            for (const auto& entry : entries) {
                insert(entry, 1);
            }
            englishCount += static_cast<long long>(entries.size());
        }

        sqlite3_finalize(statement);
        exec(db, "COMMIT;");
        sqlite3_close(db);

        std::cout << "中文词条: " << chineseCount << "\n英文词条: " << englishCount << "\n";
    } catch (const std::exception& error) {
        std::cerr << "编译词库失败: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
