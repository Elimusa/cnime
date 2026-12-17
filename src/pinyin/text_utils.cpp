#include "text_utils.h"

#include <cctype>
#include <sstream>

namespace cnime::text {

std::vector<std::string> splitUtf8(const std::string& text) {
    std::vector<std::string> result;
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        result.push_back(text.substr(i, length));
        i += length;
    }
    return result;
}

std::vector<std::string> splitFields(const std::string& text, char separator) {
    std::vector<std::string> result;
    std::istringstream stream(text);
    std::string item;
    while (std::getline(stream, item, separator)) {
        if (!item.empty()) {
            result.push_back(item);
        }
    }
    return result;
}

std::string collapseRepeatedLetters(const std::string& text) {
    std::string result;
    for (const char character : text) {
        if (result.empty() || result.back() != character) {
            result += character;
        }
    }
    return result;
}

std::string toLowerAscii(const std::string& text) {
    std::string result;
    for (const char character : text) {
        result += static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return result;
}

}  // namespace cnime::text
