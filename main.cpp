// UFC: Octagon Championship — entry point.
// All game code lives in classes under include/ and src/; main only creates the Game object.
#include "Game.h"

#include <cstring>

int main(int argc, char** argv) {
    GameOptions opt;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--capture")) {
            opt.capture = opt.demo = true;
            opt.speed = 3.0f;
            if (i + 1 < argc && argv[i + 1][0] != '-') opt.captureDir = argv[++i];
        } else if (!std::strcmp(argv[i], "--no-photos")) {
            opt.noPhotos = true;
        } else if (!std::strcmp(argv[i], "--demo")) {
            opt.demo = true;
        }
    }
    Game game(opt);   // RAII: window, audio and resources are opened here and released on exit
    game.run();
    return 0;
}
