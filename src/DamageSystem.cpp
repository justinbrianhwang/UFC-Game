#include "DamageSystem.h"
#include "AdvancedCombat.h"
#include "Fighter.h"
#include <algorithm>

DamageResult DamageSystem::compute(const Fighter& attacker, const Fighter& defender, const AttackData& atk,
                                  HitOutcome outcome, const ComboBonus& combo, float rng01) const {
    DamageResult result;
    // Grapples bypass a held guard even when a caller supplies Blocked.
    if (atk.grapple && outcome == HitOutcome::Blocked) outcome = HitOutcome::Hit;
    result.outcome = outcome;
    if (outcome != HitOutcome::Hit && outcome != HitOutcome::CounterHit && outcome != HitOutcome::Blocked) return result;
    const bool blocked = outcome == HitOutcome::Blocked;
    float mult = combo.damageMult;
    if (outcome == HitOutcome::CounterHit) mult *= kCounterFactor * attacker.specialCounterBonus();
    // Slip Counter is itself a counter opportunity, even if the opponent is now recovering.
    mult *= combo.counterMult;
    // Advanced rules only (both calls return early / are skipped under the Legacy ruleset).
    if (attacker.advancedRules()) mult *= attacker.stanceDamageFactor(atk.type, defender);
    if (defender.advancedRules() && defender.isSwitchingStance()) mult *= adv::kStanceSwitchDamageTaken;
    result.hpDamage = std::max(0.0f, atk.damage * attacker.powerFactor() * attacker.staminaDamageFactor()
        * mult * defender.defenseFactor() * (blocked ? kGuardFactor : 1));
    result.hitStun = blocked ? 0 : atk.hitStun + combo.extraHitStun;
    result.staminaDamage = blocked ? 0 : combo.staminaDamage;
    if (!blocked && atk.type == AttackType::Takedown) result.staminaDamage += 15;
    if (!blocked && attacker.isPerformingSpecial() && attacker.specialKind() != SpecialKind::Strikes) {
        result.staminaDamage = combo.staminaDamage + 25;
        if (attacker.specialKind() == SpecialKind::Submission && (defender.getHealth() <= 35 || defender.getStamina() <= 20)) {
            const float chance = std::clamp(.35f + (attacker.profile().stats.grappling - 80) / 100.0f, 0.0f, 1.0f);
            result.submission = rng01 < chance;
        }
    }
    result.ko = result.hpDamage >= defender.getHealth();
    if (!blocked && !result.ko && atk.target == Target::Head && (atk.heavy || attacker.isPerformingSpecial())) {
        const float head = std::min(100.0f, defender.getHeadDamage() + result.hpDamage);
        const float hp = defender.getHealth() - result.hpDamage;
        const float chance = std::clamp(atk.knockdownPower * (.35f + head / 100) * (hp < 35 ? 1.6f : 1), 0.0f, 1.0f);
        result.knockdown = rng01 < chance;
    }
    return result;
}
