#pragma once
#include "AIController.h"
#include "CombatSystem.h"
#include "ComboSystem.h"
#include "FightStatistics.h"
#include "Fighter.h"
#include "RoundManager.h"
#include <array>
#include <memory>
#include <random>
#include <string>
#include <vector>

// Something the presentation layer should react to (sound, popup text, screen shake).
struct MatchEvent {
    enum class Type {
        AttackStarted, Hit, Blocked, Missed, Dodged, PerfectDodge, CounterHit,
        Combo, Special, Knockdown, KO, TKO, Submission, RoundStart, Fight, RoundEnd,
        Bell, Decision
    };
    Type type;
    int fighter = 0;          // index of the fighter who caused it (attacker / scorer)
    std::string text;         // ready-to-display text, e.g. "3 HIT COMBO", "COUNTER HIT"
    float x = 0.0f, y = 0.0f; // world position for popups
    float magnitude = 0.0f;   // damage dealt (for shake strength)
    AttackType attack = AttackType::Jab;
    bool heavy = false;
};

struct MatchResult {
    bool over = false;
    int winner = -1;          // 0 player, 1 cpu, -1 draw
    FinishMethod method = FinishMethod::None;
    int endRound = 1;
    float endTime = 0.0f;     // seconds elapsed in the final round
    std::array<int, 2> score{0, 0};
};

// Match owns the two fighters (composition, std::unique_ptr) and every combat subsystem.
// Index 0 is always the human player, index 1 the computer.
class Match {
public:
    Match(std::unique_ptr<Fighter> player, std::unique_ptr<Fighter> cpu,
          Difficulty difficulty, bool trainingMode = false, unsigned seed = 0);

    void update(float dt, const FighterCommand& playerCommand);
    void restart();                                  // rematch with the same fighters

    std::vector<MatchEvent> drainEvents();

    Fighter& fighter(int i) { return *fighters_[i]; }
    const Fighter& fighter(int i) const { return *fighters_[i]; }
    const FightStatistics& stats(int i) const { return stats_[i]; }
    const ComboSystem& combo(int i) const { return combos_[i]; }
    const RoundManager& rounds() const { return rounds_; }
    const MatchResult& result() const { return result_; }
    bool isOver() const { return result_.over; }
    bool isTraining() const { return training_; }
    Difficulty difficulty() const { return difficulty_; }
    // Seconds since the fight ended (lets the battle screen linger on the KO before results).
    float timeSinceEnd() const { return endTimer_; }

private:
    void applyCommand(int i, const FighterCommand& cmd, float dt);
    void processStartedAttacks(int i);
    void handleHit(int attacker, const HitReport& report);
    void endFight(int winner, FinishMethod method);
    void decideOnPoints();
    void startRoundPositions();
    void push(MatchEvent e) { events_.push_back(std::move(e)); }
    float rand01();

    std::array<std::unique_ptr<Fighter>, 2> fighters_;
    std::array<FightStatistics, 2> stats_;
    std::array<ComboSystem, 2> combos_;
    CombatSystem combat_;
    RoundManager rounds_;
    AIController ai_;
    Difficulty difficulty_;
    bool training_;
    MatchResult result_;
    float endTimer_ = 0.0f;
    std::array<int, 2> roundKnockdowns_{0, 0};   // knockdowns suffered this round (TKO rule)
    std::vector<MatchEvent> events_;
    std::mt19937 rng_;
};
