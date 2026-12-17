#pragma once

#include "core/settings.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace cnime {

class CandidateEngine {
public:
    explicit CandidateEngine(Settings settings);

    std::vector<std::string> query(const std::string& input,
                                   const std::string& context = {}) const;
    int pageSize() const;
    bool horizontalLayout() const;

    CandidateEngine(const CandidateEngine&) = delete;
    CandidateEngine& operator=(const CandidateEngine&) = delete;

private:
    Settings settings_;
    std::unordered_map<std::string, std::vector<std::string>> custom_full_;
    std::unordered_map<std::string, std::vector<std::string>> custom_abbr_;

    void loadCustomPhrases();
};

}  // namespace cnime
