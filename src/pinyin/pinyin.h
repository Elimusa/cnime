#pragma once

#include <string>
#include <vector>

namespace cnime {

// 拼音模块的公共门面，按当前 GSettings 配置构建候选引擎。
class Pinyin {
public:
    static std::vector<std::string> candidates(const std::string& input,
                                               const std::string& context = {});
    static int pageSize();
    static bool horizontalLayout();

    // 后台预热词库：引擎启动时调用，避免首次打字时阻塞加载
    static void warmup();

    // 选词后学习：更新词频 + 记录与上一次输入的联想关系
    static void learn(const std::string& pinyin, const std::string& word);
    // 联想候选：给定上一个提交词，返回可能的后续词
    static std::vector<std::string> predict(const std::string& previous);

    Pinyin() = delete;
};

}  // namespace cnime
