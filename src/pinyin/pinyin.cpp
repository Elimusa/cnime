#include "pinyin.h"

#include "candidate_engine.h"
#include "core/settings.h"
#include "lexicon.h"

#include <memory>

namespace cnime {
namespace {

std::unique_ptr<CandidateEngine> activeEngine;

void rebuildEngine() {
    activeEngine = std::make_unique<CandidateEngine>(Settings::load());
}

void ensureEngine() {
    static SettingsMonitor monitor(rebuildEngine);
    if (!activeEngine) {
        rebuildEngine();
    }
}

}  // namespace

std::vector<std::string> Pinyin::candidates(const std::string& input,
                                            const std::string& context) {
    ensureEngine();
    return activeEngine->query(input, context);
}

int Pinyin::pageSize() {
    ensureEngine();
    return activeEngine->pageSize();
}

bool Pinyin::horizontalLayout() {
    ensureEngine();
    return activeEngine->horizontalLayout();
}

void Pinyin::learn(const std::string& pinyin, const std::string& word) {
    ensureEngine();
    Lexicon::instance().learn(word, pinyin);
}

std::vector<std::string> Pinyin::predict(const std::string& previous) {
    if (previous.empty()) return {};
    std::vector<std::string> result;
    for (const auto& [word, weight] : Lexicon::instance().associations(previous)) {
        result.push_back(word);
    }
    return result;
}

}  // namespace cnime
