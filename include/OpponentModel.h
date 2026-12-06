#pragma once
#include "Fighter.h"
#include "Types.h"
#include <string>
#include <vector>

// Habit statistics of one fighter, observed frame by frame with exponential decay (recent behaviour
// counts more). Used by the adaptive AI (to read the human), by the corner advisor and by research
// tools. All values are plain numbers so they can be logged.
struct FighterHabits {
    float attacksPerMinute = 0.0f;
    float punchShare = 0.0f;        // shares of started attacks, 0..1 (sum of the four <= 1)
    float kickShare = 0.0f;
    float grappleShare = 0.0f;      // takedown + clinch
    float specialShare = 0.0f;
    float highKickShare = 0.0f;     // share of all attacks that are high kicks
    float repeatShare = 0.0f;       // share of attacks identical to the previous one (mashing)
    float guardTimeShare = 0.0f;    // share of fighting time spent guarding
    float dodgesPerMinute = 0.0f;
    float averageDistance = 0.0f;   // px between centres while fighting
    float retreatShare = 0.0f;      // share of moving time spent moving away from the opponent
    float observedSeconds = 0.0f;   // total observed fighting time (confidence)
};

// What the adaptive AI is currently doing about a habit (shown on the HUD as "CPU READS ...").
enum class Adaptation {
    CounterMashing,      // opponent repeats strikes  -> more counters, slip-counters
    PunishGuard,         // opponent turtles          -> more takedowns / clinch, body shots
    RangeVsKicks,        // opponent loves high kicks -> keep out of kick range, check / slip
    PressureRetreat,     // opponent backs off a lot  -> pressure, cut off, fast steps
    BaitDodges,          // opponent dodges a lot     -> feints, delayed second strike
    StuffTakedowns,      // opponent shoots a lot     -> keep distance, guard on shots, punish whiffs
};

struct AdaptationRead {
    Adaptation kind;
    float strength = 0.0f;          // 0..1 (already scaled by difficulty)
    std::string text;               // short HUD text, e.g. "YOU SPAM PUNCHES - MORE COUNTERS"
};

class OpponentModel {
public:
    static constexpr float kHalfLife = 20.0f;   // seconds; older behaviour fades with this half-life

    void reset();
    // Call every simulation step while the round is being fought. `watched` is the fighter being
    // modelled, `other` its opponent. Attack starts are detected from state transitions.
    void observe(const Fighter& watched, const Fighter& other, float dt);
    const FighterHabits& habits() const { return habits_; }

    // Adaptations that the habits justify, strongest first, strength in 0..1 before difficulty
    // scaling. Empty until enough has been observed (~6 s of fighting and >= 4 attacks).
    std::vector<AdaptationRead> reads() const;

private:
    FighterHabits habits_;
    // implementation detail (decayed accumulators, previous state) is up to the .cpp
    float attackWeight_ = 0.0f, punchW_ = 0.0f, kickW_ = 0.0f, grappleW_ = 0.0f, specialW_ = 0.0f;
    float highKickW_ = 0.0f, repeatW_ = 0.0f, timeW_ = 0.0f, guardW_ = 0.0f, dodgeW_ = 0.0f;
    float distanceW_ = 0.0f, moveW_ = 0.0f, retreatW_ = 0.0f;
    AttackPhase lastPhase_ = AttackPhase::None;
    FighterState lastState_ = FighterState::Idle;
    AttackType lastAttack_ = AttackType::Count;
    float lastX_ = 0.0f;
    bool hasLast_ = false;
    int attackCount_ = 0;
    float lastDodgeElapsed_ = 0.0f;
};
