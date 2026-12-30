#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cnime {

class SyllableSplitter {
public:
    using Splits = std::vector<std::vector<std::string>>;

    // breaks 为强制音节边界（在 raw 中的字符偏移），如 gong'an -> raw="gongan", breaks={4}
    static Splits split(const std::string& raw,
                        const std::vector<std::size_t>& breaks = {});

    SyllableSplitter() = delete;
};

}  // namespace cnime
