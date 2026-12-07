#pragma once
#include "Types.h"
#include <array>

// Advanced-ruleset counters (all zero under the Legacy ruleset). Attempts and successes are counted
// from authoritative state transitions in Match, once per transition (never per substep or per frame).
struct GrapplingStats {
    int feints = 0, stanceSwitches = 0;
    int clinchAttempts = 0, clinchEntries = 0, clinchBreaks = 0;
    float clinchControlSeconds = 0.0f;          // clinch time with this fighter in control (> 0.3)
    int takedownAttempts = 0, takedownsLanded = 0;
    int takedownDefenseAttempts = 0, takedownsDefended = 0;   // opponent's attempts this fighter stopped
    float groundTopSeconds = 0.0f, groundBottomSeconds = 0.0f;
    std::array<float, 6> topSeconds{}, bottomSeconds{};      // indexed by GroundPosition
    int advanceAttempts = 0, advances = 0;      // guard passes / position advancement (top)
    int sweepAttempts = 0, sweeps = 0;
    int reversals = 0;                          // got on top after escaping a submission
    int escapeAttempts = 0, escapes = 0;        // bottom position improved
    int standUpAttempts = 0, standUps = 0;
    int groundStrikesAttempted = 0, groundStrikesLanded = 0;
    float groundStrikeDamage = 0.0f;
    int submissionAttempts = 0, submissionFinishes = 0;
    int submissionEscapes = 0;                  // opponent's submissions this fighter escaped
    float maxSubmissionProgress = 0.0f;
    float cagePinnedSeconds = 0.0f;             // standing/clinch time with the back on the fence
    int rejectedActions = 0;                    // tactically unavailable grappling requests
};

// Per-fighter fight record (spec section 15). Round counters feed the judges' scorecard.
class FightStatistics {
public:
    GrapplingStats& grappling() { return grappling_; }
    const GrapplingStats& grappling() const { return grappling_; }
    const GrapplingStats& roundGrappling() const { return roundGrappling_; }
    GrapplingStats& roundGrapplingMut() { return roundGrappling_; }
    void reset();
    void resetRound();

    void recordAttempt();                       // any strike/grapple attempt (incl. specials)
    void recordLanded(Target target, float damage);
    void recordBlockedDamage(float damage);     // chip damage through guard
    void recordKnockdown();                     // knockdown scored BY this fighter
    void recordSpecial();
    void recordCombo(int chainLength);
    void recordCounterHit();                    // landed a COUNTER HIT
    void recordPerfectDodge();                  // made a PERFECT DODGE
    void recordDamageTaken(float damage);       // HP damage received (hits + chip)

    int totalStrikes() const { return total_; }
    int landedStrikes() const { return landed_; }
    double accuracy() const;                    // landed / total * 100, 0 when total == 0
    int headStrikes() const { return head_; }
    int bodyStrikes() const { return body_; }
    int legStrikes() const { return leg_; }
    float damageDealt() const { return damage_; }
    int knockdowns() const { return knockdowns_; }
    int longestCombo() const { return longestCombo_; }
    int specialMoves() const { return specials_; }
    int counterHits() const { return counters_; }
    int perfectDodges() const { return perfectDodges_; }
    float damageTaken() const { return damageTaken_; }

    int roundLanded() const { return roundLanded_; }
    float roundDamage() const { return roundDamage_; }
    int roundKnockdowns() const { return roundKnockdowns_; }
    int roundAttempts() const { return roundAttempts_; }

private:
    int total_ = 0, landed_ = 0, head_ = 0, body_ = 0, leg_ = 0;
    float damage_ = 0.0f;
    int knockdowns_ = 0, longestCombo_ = 0, specials_ = 0;
    int counters_ = 0, perfectDodges_ = 0;
    float damageTaken_ = 0.0f;
    int roundLanded_ = 0, roundKnockdowns_ = 0, roundAttempts_ = 0;
    float roundDamage_ = 0.0f;
    GrapplingStats grappling_, roundGrappling_;
};
