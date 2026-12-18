#include "application.h"

#include "ime/engine.h"
#include "pinyin/pinyin.h"

#include <cstdio>
#include <string>

namespace cnime {
namespace {

constexpr const char* kComponentName = "org.freedesktop.IBus.cnime";

void printCandidates(const char* pinyin) {
    const auto words = Pinyin::candidates(pinyin);
    for (std::size_t i = 0; i < words.size(); ++i) {
        std::printf("%2zu. %s\n", i + 1, words[i].c_str());
    }
}

void onDisconnected(IBusBus*, gpointer data) {
    g_main_loop_quit(static_cast<GMainLoop*>(data));
}

IBusEngine* onCreateEngine(IBusFactory* factory, const gchar* name, gpointer data) {
    g_signal_stop_emission_by_name(factory, "create-engine");
    return IBUS_ENGINE(cnime_engine_new(static_cast<IBusBus*>(data), name));
}

}  // namespace

bool Application::handleCli(int argc, char** argv, int& exitCode) {
    if (argc == 3 && std::string(argv[1]) == "--candidates") {
        printCandidates(argv[2]);
        exitCode = 0;
        return true;
    }
    if (argc > 1) {
        std::fprintf(stderr, "用法: cnime-engine [--candidates 拼音]\n");
        exitCode = 1;
        return true;
    }
    return false;
}

int Application::runIbus() {
    ibus_init();

    // 后台预热词库：引擎进程一启动就加载，避免首次打字阻塞
    cnime::Pinyin::warmup();

    IBusBus* bus = ibus_bus_new();
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_signal_connect(bus, "disconnected", G_CALLBACK(onDisconnected), loop);

    IBusFactory* factory = ibus_factory_new(ibus_bus_get_connection(bus));
    g_signal_connect(factory, "create-engine", G_CALLBACK(onCreateEngine), bus);
    ibus_bus_request_name(bus, kComponentName, 0);

    g_main_loop_run(loop);

    g_object_unref(factory);
    g_main_loop_unref(loop);
    g_object_unref(bus);
    return 0;
}

int Application::run(int argc, char** argv) {
    int exitCode = 0;
    if (handleCli(argc, argv, exitCode)) {
        return exitCode;
    }
    return runIbus();
}

}  // namespace cnime
