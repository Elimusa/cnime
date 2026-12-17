#include "syllable_splitter.h"

#include "lexicon.h"

#include <algorithm>
#include <functional>

namespace cnime {
namespace {

constexpr std::size_t kMaxSyllableLength = 6;
constexpr std::size_t kMaxSplits = 512;

}  // namespace

SyllableSplitter::Splits SyllableSplitter::split(const std::string& raw) {
    const Lexicon& lexicon = Lexicon::instance();
    Splits results;
    std::vector<std::string> current;

    std::function<void(std::size_t)> walk = [&](std::size_t position) {
        if (results.size() >= kMaxSplits) {
            return;
        }
        if (position == raw.size()) {
            if (!current.empty()) {
                results.push_back(current);
            }
            return;
        }
        const std::size_t limit = std::min(kMaxSyllableLength, raw.size() - position);
        for (std::size_t length = limit; length >= 1; --length) {
            const std::string piece = raw.substr(position, length);
            const bool complete = lexicon.isSyllable(piece);
            const bool trailing = position + length == raw.size() && lexicon.isPrefix(piece);
            if (!complete && !trailing) {
                continue;
            }
            current.push_back(piece);
            walk(position + length);
            current.pop_back();
        }
    };

    walk(0);
    return results;
}

}  // namespace cnime
