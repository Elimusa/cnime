#pragma once

#include <string>

namespace cnime {

struct Settings {
    int candidateCount = 9;
    bool abbreviation = true;
    bool typoTolerance = true;
    bool horizontalLayout = false;
    std::string customPhrases;

    static Settings load();
};

class SettingsMonitor {
public:
    explicit SettingsMonitor(void (*onChanged)());
    ~SettingsMonitor();

    SettingsMonitor(const SettingsMonitor&) = delete;
    SettingsMonitor& operator=(const SettingsMonitor&) = delete;

private:
    struct Impl;
    Impl* impl_;
};

}  // namespace cnime
