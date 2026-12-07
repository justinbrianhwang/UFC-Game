#pragma once
#include "AIController.h"
#include "AdvancedCombat.h"
#include "Fighter.h"
#include <random>

// Advanced-ruleset layer of the built-in (native) AI. The Legacy AIController still chooses the
// standing strikes, guard, dodges and footwork; this layer adds stance switches, feints, clinch work,
// takedowns and their defence, ground position play, ground strikes and submissions.
//
// Information access: like the Legacy native AI it reads the fighters directly (privileged: it sees
// exact timers, e.g. how far an opponent's visible attempt has progressed). It never reads the
// opponent's submitted command for the current step. It has its own seeded random stream.
class AdvancedAI {
public:
    AdvancedAI(FightStyle style, Difficulty difficulty, unsigned seed);

    // Adds advanced decisions to `cmd` (already produced by the Legacy controller for the same state).
    void decide(int side, const Fighter& self, const Fighter& opponent, const AdvancedState& state,
                float distance, float dt, FighterCommand& cmd);

    float grapplingPreference() const { return grappler_; }

private:
    GrappleAction choose(int side, const Fighter& self, const Fighter& opponent, const AdvancedState& state,
                         float distance, std::uint32_t legal);
    float uniform() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_); }

    FightStyle style_;
    DifficultyParams params_;
    std::mt19937 rng_;
    float grappler_ = 0.2f;          // 0..1 how much this style wants to grapple
    GrappleAction hold_ = GrappleAction::None;
    float holdTimer_ = 0.0f;
    float shotTimer_ = 0.0f;         // time until the next standing grappling decision
    float stanceTimer_ = 0.0f;
    float reactTimer_ = -1.0f;       // reaction delay to an opponent's visible attempt
    GrappleAction reactTo_ = GrappleAction::None;
    bool reacting_ = false;
};
