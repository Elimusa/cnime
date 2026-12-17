#pragma once

#include <string>
#include <vector>

namespace cnime {

class SyllableSplitter {
public:
    using Splits = std::vector<std::vector<std::string>>;

    static Splits split(const std::string& raw);

    SyllableSplitter() = delete;
};

}  // namespace cnime
