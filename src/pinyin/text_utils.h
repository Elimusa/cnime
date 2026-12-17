#pragma once

#include <string>
#include <vector>

namespace cnime::text {

std::vector<std::string> splitUtf8(const std::string& text);
std::vector<std::string> splitFields(const std::string& text, char separator);
std::string collapseRepeatedLetters(const std::string& text);
std::string toLowerAscii(const std::string& text);

}  // namespace cnime::text
