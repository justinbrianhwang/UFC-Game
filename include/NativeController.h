#pragma once
#include "AdvancedAI.h"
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
    // Advanced ruleset only: created on first use in an advanced match, seeded from the reset seed.
    std::unique_ptr<AdvancedAI> advanced_;
    unsigned seed_ = 1;
};
