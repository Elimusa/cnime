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

void Pinyin::warmup() {
    // 引擎进程启动阶段同步加载词库（约 0.8 秒），
    // 此时用户刚切换输入法还没开始打字，延迟发生在切换过程而非首次按键。
    Lexicon::instance().warmup();  // 加载 31 万词条到内存
    ensureEngine();                // 构建候选引擎外壳
}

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
