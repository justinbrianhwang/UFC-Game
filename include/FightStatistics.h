#pragma once
#include "Types.h"

// Per-fighter fight record (spec section 15). Round counters feed the judges' scorecard.
class FightStatistics {
public:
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
};
