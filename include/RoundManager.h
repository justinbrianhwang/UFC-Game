#pragma once
#include "FightStatistics.h"
#include <array>
#include <vector>

// Owns the clock and the round flow (spec section 14):
// Intro ("ROUND n / FIGHT!") -> Fighting (60 s) -> Break (5 s) -> next round ... -> Finished.
class RoundManager {
public:
    enum class Phase { Intro, Fighting, Break, Finished };

    static constexpr int kMaxRounds = 3;
    static constexpr float kRoundSeconds = 60.0f;
    static constexpr float kBreakSeconds = 5.0f;
    static constexpr float kIntroSeconds = 2.0f;

    // untimed = training mode; maxRounds = 3 normally, 5 for championship title fights.
    explicit RoundManager(bool untimed = false, int maxRounds = kMaxRounds);

    // Returned by update() on the frame a transition happens.
    enum class Event { None, FightStarted, RoundTimeUp, BreakOver };

    void reset();
    // Advances timers.
    //  Intro  -> Fighting  returns FightStarted
    //  Fighting time out   returns RoundTimeUp (phase becomes Break, or Finished after last round)
    //  Break  -> (stays)   returns BreakOver once; Match then resets positions and calls startNextRound()
    Event update(float dt);
    void startNextRound();      // Break -> Intro of round+1
    void finish();              // stop the clock (KO etc.)

    // Score the round that just ended with a 10-point-must system. stats[0]=player, [1]=cpu.
    void scoreRound(const FightStatistics& a, const FightStatistics& b);
    // Advanced ruleset: adds effective grappling (docs/ADVANCED_COMBAT.md "Judging"); control time
    // is capped so position alone cannot outscore damage. The Legacy overload above is unchanged.
    void scoreRound(const FightStatistics& a, const FightStatistics& b, bool advanced);
    static float grapplingScore(const GrapplingStats& g);
    std::array<int, 2> totalScore() const;
    const std::vector<std::array<int, 2>>& scorecards() const { return cards_; }

    Phase phase() const { return phase_; }
    int round() const { return round_; }
    float timeLeft() const { return timeLeft_; }
    float phaseTime() const { return phaseTime_; }  // seconds in the current phase
    float breakTimeLeft() const;
    bool isLastRound() const { return round_ >= maxRounds_; }
    int maxRounds() const { return maxRounds_; }
    bool isUntimed() const { return untimed_; }
    // "5:00"-style broadcast clock (60 real seconds shown as 5 minutes).
    int displaySeconds() const;

private:
    Phase phase_ = Phase::Intro;
    int round_ = 1;
    float timeLeft_ = kRoundSeconds;
    float phaseTime_ = 0.0f;
    bool untimed_ = false;
    int maxRounds_ = kMaxRounds;
    std::vector<std::array<int, 2>> cards_;
};
