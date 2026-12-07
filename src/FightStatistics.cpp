#include "FightStatistics.h"
#include <algorithm>

void FightStatistics::reset() { *this = FightStatistics{}; }
void FightStatistics::resetRound() { roundLanded_ = roundKnockdowns_ = roundAttempts_ = 0; roundDamage_ = 0; roundGrappling_ = {}; }
void FightStatistics::recordAttempt() { ++total_; ++roundAttempts_; }
void FightStatistics::recordLanded(Target target, float damage) {
    ++landed_; ++roundLanded_;
    if (target == Target::Head) ++head_;
    else if (target == Target::Body) ++body_;
    else ++leg_;
    recordBlockedDamage(damage);
}
void FightStatistics::recordBlockedDamage(float damage) {
    damage = std::max(0.0f, damage); damage_ += damage; roundDamage_ += damage;
}
void FightStatistics::recordKnockdown() { ++knockdowns_; ++roundKnockdowns_; }
void FightStatistics::recordSpecial() { ++specials_; }
void FightStatistics::recordCounterHit() { ++counters_; }
void FightStatistics::recordPerfectDodge() { ++perfectDodges_; }
void FightStatistics::recordDamageTaken(float damage) { damageTaken_ += std::max(0.0f, damage); }
void FightStatistics::recordCombo(int length) { longestCombo_ = std::max(longestCombo_, length); }
double FightStatistics::accuracy() const { return total_ == 0 ? 0.0 : 100.0 * landed_ / total_; }
