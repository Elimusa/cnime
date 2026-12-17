#pragma once

namespace cnime {

class Application {
public:
    int run(int argc, char** argv);

private:
    bool handleCli(int argc, char** argv, int& exitCode);
    int runIbus();
};

}  // namespace cnime
