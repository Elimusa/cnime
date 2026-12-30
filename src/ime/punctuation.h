#pragma once

#include <ibus.h>

#include <string>
#include <vector>

namespace cnime {

// 中文标点候选组：按键 -> 一组候选标点。按标点键时弹出候选窗供选择。
class Punctuation {
public:
    // 返回该键对应的标点候选组；空表示不是标点键。
    // 候选按常用程度排序，第一个为默认项。
    static std::vector<std::string> candidates(guint keyval);

    // 该键是否是"翻页键"被借用的标点（有拼音缓冲时优先作翻页）
    static bool isPageKey(guint keyval);
    // 该键是否是拼音分隔符（有缓冲时优先作分隔）
    static bool isSeparator(guint keyval);
};

}  // namespace cnime
