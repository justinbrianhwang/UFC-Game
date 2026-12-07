#pragma once
#include "AIController.h"
#include "AdvancedAI.h"
#include "AdvancedCombat.h"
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
        Bell, Decision,
        // advanced ruleset (appended; values of the types above are unchanged)
        StanceSwitch, FeintRevealed, ClinchAttempt, ClinchEntered, ClinchDefended, ClinchBroken,
        TakedownAttempt, TakedownLanded, TakedownDefended, Scramble, PositionAdvanced, Sweep,
        SweepDefended, Escape, StandUp, GroundStrike, GroundStrikeBlocked, SubmissionAttempt,
        SubmissionEscaped, SubmissionAbandoned, RefereeBreak, ActionRejected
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
    int winner = -1;          // 0 player / P1, 1 cpu / P2, -1 draw
    FinishMethod method = FinishMethod::None;
    int endRound = 1;
    float endTime = 0.0f;     // seconds elapsed in the final round
    float totalSeconds = 0.0f; // time actually fought over all rounds (Fighting phase only)
    std::array<int, 2> score{0, 0};
};

// How a match is set up.
struct MatchConfig {
    Difficulty difficulty = Difficulty::Normal;   // AI level (ignored in versus)
    bool training = false;                        // untimed, stationary opponent that never goes down
    bool versus = false;                          // local 2 players: side 1 is human too, no AI
    int rounds = 3;                               // 3, or 5 for a championship title fight
    unsigned seed = 0;                            // 0 = random
    // Mastery growth (Fighter::setStaminaRegenBonus) per side; applied again on restart().
    std::array<float, 2> staminaRegenBonus{0.0f, 0.0f};
    bool adaptiveAI = false;                      // the computer side(s) use the adaptive layer
    // Spectator / exhibition: BOTH sides are driven by their own AIController (side 0 uses
    // spectatorDifficulty, side 1 uses difficulty); commands passed to update() are ignored.
    bool spectate = false;
    Difficulty spectatorDifficulty = Difficulty::Hard;
    Ruleset ruleset = Ruleset::Legacy;            // Legacy keeps the v2.3.0 rules bit for bit
};

// Match owns the two fighters (composition, std::unique_ptr) and every combat subsystem.
// Index 0 is always the human player (P1); index 1 is the computer, or P2 in versus mode.
class Match {
public:
    Match(std::unique_ptr<Fighter> player, std::unique_ptr<Fighter> cpu,
          Difficulty difficulty, bool trainingMode = false, unsigned seed = 0);
    Match(std::unique_ptr<Fighter> p1, std::unique_ptr<Fighter> p2, const MatchConfig& config);

    // Single player: side 1 is driven by the AI. In versus mode side 1 receives an empty command.
    void update(float dt, const FighterCommand& playerCommand);
    // Both commands explicit. In versus mode p2Command drives side 1; otherwise it is ignored and
    // the AI drives side 1 (so the battle screen can always call this overload).
    void update(float dt, const FighterCommand& p1Command, const FighterCommand& p2Command);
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
    bool isVersus() const { return config_.versus; }
    bool isSpectate() const { return config_.spectate; }
    // The AI driving `side`, or nullptr when that side is human-controlled.
    const AIController* ai(int side) const;
    // Habits of the fighter on `side`, observed during this match (always tracked, both sides).
    const OpponentModel& habits(int side) const { return habits_[side]; }
    const MatchConfig& config() const { return config_; }
    Difficulty difficulty() const { return difficulty_; }
    // Seconds since the fight ended (lets the battle screen linger on the KO before results).
    float timeSinceEnd() const { return endTimer_; }
    // Seconds fought so far in this match (Fighting phase only; frozen once the fight is over).
    float fightSeconds() const { return fightSeconds_; }
    Ruleset ruleset() const { return config_.ruleset; }
    bool advancedRules() const { return config_.ruleset == Ruleset::Advanced; }
    const AdvancedState& advanced() const { return adv_; }
    // Cage geometry (any ruleset): distance from the nearest fence and whether the fence is behind the fighter.
    float cageDistance(int side) const;
    bool backToCage(int side) const;

private:
    void applyCommand(int i, const FighterCommand& cmd, float dt);
    void processStartedAttacks(int i);
    void handleHit(int attacker, const HitReport& report);
    void endFight(int winner, FinishMethod method);
    void decideOnPoints();
    void startRoundPositions();
    void push(MatchEvent e) { events_.push_back(std::move(e)); }
    float rand01();

    // ---- advanced ruleset (src/MatchAdvanced.cpp); never called under the Legacy ruleset
    void advancedIntents(std::array<FighterCommand, 2>& cmds, float dt, bool first);
    void advancedUpdate(float dt);
    void advancedToStanding(float gap, bool keepCentre);
    void advancedEnterClinch(int controller);
    void advancedEnterGround(int top, GroundPosition position);
    void advancedResolveAttempts();
    void advancedHeld(float dt);
    void advancedSubmission(float dt);
    void advancedPlacement(float dt);
    void advancedStats(float dt);
    float grappleScore(int side) const;
    void advEvent(MatchEvent::Type type, int side, const std::string& text, float magnitude = 0.0f);

    std::array<std::unique_ptr<Fighter>, 2> fighters_;
    std::array<FightStatistics, 2> stats_;
    std::array<ComboSystem, 2> combos_;
    CombatSystem combat_;
    RoundManager rounds_;
    AIController ai_;                    // side 1 (and spectate)
    std::unique_ptr<AIController> ai0_;  // side 0 in spectate mode
    std::array<OpponentModel, 2> habits_;
    MatchConfig config_;
    Difficulty difficulty_;
    bool training_;
    MatchResult result_;
    float endTimer_ = 0.0f;
    float fightSeconds_ = 0.0f;
    std::array<int, 2> roundKnockdowns_{0, 0};   // knockdowns suffered this round (TKO rule)
    std::vector<MatchEvent> events_;
    std::mt19937 rng_;
    // advanced ruleset
    AdvancedState adv_;
    std::mt19937 advRng_;
    std::array<float, 2> clinchDrive_{0.0f, 0.0f};
    std::array<GroundPosition, 2> attemptGround_{GroundPosition::None, GroundPosition::None};
    std::array<std::unique_ptr<AdvancedAI>, 2> advAi_;
};
