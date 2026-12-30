#include "syllable_splitter.h"

#include "lexicon.h"

#include <algorithm>
#include <functional>

namespace cnime {
namespace {

constexpr std::size_t kMaxSyllableLength = 6;
constexpr std::size_t kMaxSplits = 512;

SyllableSplitter::Splits splitSegment(const std::string& segment,
                                      const Lexicon& lexicon,
                                      bool allowTrailing) {
    SyllableSplitter::Splits results;
    std::vector<std::string> current;

    std::function<void(std::size_t)> walk = [&](std::size_t position) {
        if (results.size() >= kMaxSplits) {
            return;
        }
        if (position == segment.size()) {
            if (!current.empty()) {
                results.push_back(current);
            }
            return;
        }
        const std::size_t limit = std::min(kMaxSyllableLength, segment.size() - position);
        for (std::size_t length = limit; length >= 1; --length) {
            const std::string piece = segment.substr(position, length);
            const bool complete = lexicon.isSyllable(piece);
            const bool trailing = allowTrailing && position + length == segment.size()
                                  && lexicon.isPrefix(piece);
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

}  // namespace

SyllableSplitter::Splits SyllableSplitter::split(
    const std::string& raw, const std::vector<std::size_t>& breaks) {
    std::vector<std::size_t> cuts;
    for (const std::size_t pos : breaks) {
        if (pos > 0 && pos < raw.size() && (cuts.empty() || cuts.back() != pos)) {
            cuts.push_back(pos);
        }
    }
    std::sort(cuts.begin(), cuts.end());

    const Lexicon& lexicon = Lexicon::instance();
    Splits combined = {{}};
    std::size_t start = 0;
    for (std::size_t i = 0; i <= cuts.size(); ++i) {
        const std::size_t end = (i < cuts.size()) ? cuts[i] : raw.size();
        const auto parts = splitSegment(raw.substr(start, end - start), lexicon,
                                        i == cuts.size());
        if (parts.empty()) return {};

        Splits next;
        for (const auto& prefix : combined) {
            for (const auto& segment : parts) {
                if (next.size() >= kMaxSplits) break;
                auto merged = prefix;
                merged.insert(merged.end(), segment.begin(), segment.end());
                next.push_back(std::move(merged));
            }
            if (next.size() >= kMaxSplits) break;
        }
        combined = std::move(next);
        start = end;
    }
    return combined;
}

}  // namespace cnime
