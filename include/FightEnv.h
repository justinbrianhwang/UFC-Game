#pragma once
#include "AdvancedCombat.h"
#include "FightStatistics.h"
#include "Match.h"
#include "RoundManager.h"
#include "Types.h"
#include <array>
#include <memory>
#include <vector>
#include <cstdint>
#include <string>

struct FightTrace;

// Research / headless simulation API. Everything here runs without raylib, is deterministic for a
// given seed and works at any time step, so it can drive experiments, tournaments, balance runs and
// (later) reinforcement-learning agents. The game itself uses the same Match underneath.

// What an agent can see about one fighter. Plain values only (easy to log or feed to a model).
struct FighterObservation {
    float x = 0.0f;
    int facing = 1;
    float health = 100.0f, stamina = 100.0f;
    float headDamage = 0.0f, bodyDamage = 0.0f, legDamage = 0.0f;
    FighterState state = FighterState::Idle;
    AttackPhase phase = AttackPhase::None;
    AttackType attack = AttackType::Jab;     // valid while phase != None
    float phaseProgress = 0.0f;              // 0..1 inside the current attack phase
    float specialCooldown = 0.0f;
    int knockdowns = 0;                      // suffered in the fight
};

struct Observation {
    std::array<FighterObservation, 2> fighters;
    float distance = 0.0f;                   // |x0 - x1|
    int round = 1;
    int maxRounds = 3;
    float roundTimeLeft = 0.0f;
    RoundManager::Phase roundPhase = RoundManager::Phase::Intro;
    bool over = false;
    int winner = -1;                         // side 0/1, -1 draw or not over
    FinishMethod method = FinishMethod::None;
    float fightSeconds = 0.0f;
    // Advanced ruleset (schema 2). Filled only for advanced matches; NOT part of hashObservation (v1),
    // which keeps Legacy traces and hashes unchanged; hashObservationV2 covers it.
    AdvancedObservation adv;
};

struct StepResult {
    Observation observation;
    std::vector<MatchEvent> events;          // everything that happened during the step
    bool done = false;                       // fight over
};

// Gym-style environment: both sides are driven by explicit commands (Match in versus mode).
class FightEnv {
public:
    // fighterA / fighterB are roster indices; config.versus is forced on, config.training off.
    FightEnv(int fighterA, int fighterB, MatchConfig config = {});
    ~FightEnv();
    FightEnv(FightEnv&&) noexcept;
    FightEnv& operator=(FightEnv&&) noexcept;

    static std::uint32_t nativeSeedFor(std::uint64_t seed);
    // Starts a fresh match; requires an explicit nonzero native seed. Recording uses fixed dt.
    void startRecording(std::string label = {}, std::string metadataJson = {});
    void stopRecording();
    bool recording() const { return recording_; }
    const FightTrace& trace() const;

    Observation reset(unsigned seed);        // new fight with this seed
    StepResult step(const FighterCommand& a, const FighterCommand& b, float dt = 1.0f / 60.0f);
    Observation observe() const;
    const Match& match() const { return *match_; }
    Ruleset ruleset() const { return config_.ruleset; }

    static Observation observe(const Match& match);

private:
    int fighterA_, fighterB_;
    MatchConfig config_;
    std::unique_ptr<Match> match_;
    std::unique_ptr<FightTrace> trace_;
    bool recording_ = false;
};

// Result of a complete headless AI-vs-AI fight.
struct BoutResult {
    int winnerSide = -1;                     // 0, 1 or -1 (draw / capped)
    FinishMethod method = FinishMethod::None;
    int round = 1;
    float seconds = 0.0f;                    // fight time actually fought
    std::array<FightStatistics, 2> stats;
    bool capped = false;                     // hit maxSimSeconds without a result
};

// Runs fighterA vs fighterB with one AIController per side (each with its own difficulty, optional
// adaptive layer) at 60 Hz until the fight ends. Deterministic per seed.
BoutResult simulateBout(int fighterA, int fighterB, Difficulty difficultyA, Difficulty difficultyB,
                        unsigned seed, bool adaptive = false, int rounds = 3, float maxSimSeconds = 900.0f);
