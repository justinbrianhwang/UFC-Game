#pragma once
#include "Fighter.h"
#include "OpponentModel.h"
#include "Types.h"
#include <memory>
#include <random>

// Difficulty is expressed through behaviour, not damage (spec section 13).
struct DifficultyParams {
    float reactionTime;     // seconds before the AI notices an incoming attack
    float defendChance;     // probability of guarding/dodging a seen attack
    float aggression;       // attack decisions per second at ideal range
    float smartChoice;      // 0..1 chance to pick the situationally best option vs random
    float counterChance;    // chance to punish a whiff / counter after a dodge
    static DifficultyParams forLevel(Difficulty d);
};

// Everything a strategy may look at to decide (read-only view of the fight).
struct AIContext {
    const Fighter& self;
    const Fighter& opponent;
    float distance;          // |x_self - x_opponent|
    float dt;
    const DifficultyParams& params;
    std::mt19937& rng;
};

// Strategy Pattern: each fighting style has its own decision policy.
class AIStrategy {
public:
    virtual ~AIStrategy() = default;
    virtual const char* name() const = 0;
    // Preferred distance to fight at (px between centres).
    virtual float preferredRange() const = 0;
    // Pick an attack for the current situation.
    virtual AttackType chooseAttack(const AIContext& ctx) = 0;
    // How likely (0..1) the style is to use its special when available.
    virtual float specialWillingness() const { return 0.25f; }
    // Extra aggression multiplier for this style.
    virtual float tempo() const { return 1.0f; }
};

// Builds the right strategy for a FightStyle (also a small factory).
std::unique_ptr<AIStrategy> makeStrategy(FightStyle style);

// Drives one Fighter by producing FighterCommands, exactly like the player's InputManager does.
class AIController {
public:
    AIController(FightStyle style, Difficulty difficulty, unsigned seed = 1234u);

    FighterCommand update(const Fighter& self, const Fighter& opponent, float dt);
    void setStationary(bool s) { stationary_ = s; }      // training dummy
    // Adaptive layer: the controller models its opponent's habits (OpponentModel) and shifts its
    // decisions to exploit them (see Adaptation). Behaviour only - never damage. The effect scales
    // with difficulty (Easy barely adapts, Champion adapts strongly and quickly).
    void setAdaptive(bool on) { adaptive_ = on; }
    bool adaptive() const { return adaptive_; }
    const OpponentModel& opponentModel() const { return model_; }
    // Adaptations currently applied (strength already scaled by difficulty; empty if not adaptive).
    std::vector<AdaptationRead> activeReads() const;
    const char* strategyName() const { return strategy_->name(); }
    Difficulty difficulty() const { return difficulty_; }

private:
    std::unique_ptr<AIStrategy> strategy_;
    Difficulty difficulty_;
    DifficultyParams params_;
    std::mt19937 rng_;
    bool stationary_ = false;
    bool adaptive_ = false;
    OpponentModel model_;
    float decisionTimer_ = 0.0f;   // time until next attack decision
    float reactTimer_ = -1.0f;     // counting toward reacting to opponent's attack
    bool reactedThisAttack_ = false;
    float guardHold_ = 0.0f;       // keep guarding for a bit after deciding to block
    float retreatTimer_ = 0.0f;
    float feintTimer_ = 0.0f;
    float moveIntent_ = 0.0f;
    float intentTimer_ = 0.0f;
};
