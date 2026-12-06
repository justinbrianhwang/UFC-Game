#pragma once
#include "FightEnv.h"

// Privileged reference policy: reads Fighter internals beyond the public observation.
class NativeController {
public:
    NativeController(FightStyle style, Difficulty difficulty, bool adaptive, unsigned seed);
    NativeController(int rosterIndex, Difficulty difficulty, bool adaptive, unsigned seed);
    FighterCommand act(const FightEnv& env, int side, float dt = 1.0f / 60.0f);
    void reset(unsigned seed);
private:
    FightStyle style_;
    Difficulty difficulty_;
    bool adaptive_;
    std::unique_ptr<AIController> controller_;
};
