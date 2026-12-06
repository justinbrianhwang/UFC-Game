// UFC: Octagon Championship — entry point.
// All game code lives in classes under include/ and src/; main only creates the Game object.
#include "Game.h"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace {
int runGame(const std::vector<std::string>& args) {
    GameOptions opt;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto hasValue = [&] { return i + 1 < args.size() && !args[i + 1].empty() && args[i + 1][0] != '-'; };
        if (a == "--capture") {
            opt.capture = opt.demo = true;
            opt.speed = 3.0f;
            if (hasValue()) opt.captureDir = args[++i];
        } else if (a == "--no-photos") {
            opt.noPhotos = true;
        } else if (a == "--demo") {
            opt.demo = true;
        } else if (a == "--replay" && i + 1 < args.size()) {
            opt.replayPath = args[++i];               // UTF-8
        } else if (a == "--replay-exit") {
            opt.replayExit = true;                    // close the game when the replay has finished
        } else if (a == "--replay-speed" && i + 1 < args.size()) {
            opt.replaySpeed = static_cast<float>(std::atof(args[++i].c_str()));
        } else if (a == "--live") {
            opt.live = true;                          // host the local simulation server and watch it
        } else if (a == "--live-host" && i + 1 < args.size()) {
            opt.live = true; opt.liveHost = args[++i];
        } else if (a == "--live-port" && i + 1 < args.size()) {
            opt.live = true; opt.livePort = std::atoi(args[++i].c_str());
        } else if (a == "--live-trace-dir" && i + 1 < args.size()) {
            opt.live = true; opt.liveTraceDir = args[++i];   // UTF-8
        } else if (a == "--live-exit") {
            opt.liveExit = true;                      // quit when the last session has been closed
        }
    }
    Game game(opt);   // RAII: window, audio and resources are opened here and released on exit
    game.run();
    return game.exitCode();
}
}  // namespace

#ifdef _WIN32
// Wide entry point: a char** argv would be converted to the ANSI code page and break paths with
// non-Latin characters (e.g. a Korean user folder). Arguments are converted to UTF-8.
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(std::filesystem::path(argv[i]).u8string());
    return runGame(args);
}
#else
int main(int argc, char** argv) {
    return runGame(std::vector<std::string>(argv, argv + argc));
}
#endif
