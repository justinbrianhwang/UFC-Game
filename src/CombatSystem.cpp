#include "CombatSystem.h"
#include "ComboSystem.h"
#include "Fighter.h"
#include <algorithm>
#include <cmath>

HitReport CombatSystem::resolve(Fighter& attacker, Fighter& defender, ComboSystem& combo, float rng01) const {
    HitReport report;
    if (!attacker.isAttackActive() || attacker.attackHasHit() || defender.isDown() || defender.isInvulnerable()) return report;
    const auto& atk = attacker.currentAttack();
    const float distance = (defender.getX() - attacker.getX()) * attacker.getFacing();
    if (distance < 0 || distance > atk.range + 40) return report;
    // Check dodge before the reduced duck hurtbox, so a duck can report PERFECT DODGE.
    const bool evaded = defender.isDodging() && (atk.target == Target::Head || atk.grapple);
    if (!evaded && !attacker.hitbox().overlaps(defender.hurtbox()) && distance < atk.range + 40) return report;
    HitOutcome outcome = HitOutcome::Hit;
    if (evaded) outcome = defender.timeSinceDodgeStart() <= .15001f ? HitOutcome::PerfectDodge : HitOutcome::Dodged;
    else if (defender.isGuarding() && !atk.grapple) outcome = HitOutcome::Blocked;
    else if (defender.isCounterable()) outcome = HitOutcome::CounterHit;
    const ComboBonus bonus = combo.consumePendingBonus();
    report.happened = true;
    report.attack = atk;
    report.wasSpecial = attacker.isPerformingSpecial();
    report.comboName = bonus.name;
    report.x = defender.getX() - attacker.getFacing() * 30.0f;
    report.y = kFloorY - kFighterHeight * (atk.target == Target::Head ? .9f : atk.target == Target::Body ? .55f : .175f);
    report.result = damage_.compute(attacker, defender, atk, outcome, bonus, rng01);
    attacker.markAttackHit();
    if (evaded) {
        if (outcome == HitOutcome::PerfectDodge) attacker.recoveryPenalty_ += .25f;
        combo.breakChain();
        return report;
    }
    const auto& result = report.result;
    // A blocked hit applies chip damage and only the shorter block stun.
    defender.takeDamage(result.hpDamage, atk.target, result.hitStun, result.staminaDamage);
    if (outcome == HitOutcome::Blocked) defender.applyBlockStun(.08f);
    else {
        if (atk.target == Target::Leg) defender.legDamage_ = std::min(100.0f, defender.legDamage_ + bonus.legDamageBonus);
        if (result.knockdown) defender.knockDown(2.5f);
        else if (!result.ko && atk.grapple && (atk.type == AttackType::Takedown ||
                     (report.wasSpecial && attacker.specialKind() != SpecialKind::Strikes))) {
            const int previousCount = defender.knockdownCount_;
            const float duration = !report.wasSpecial ? 1.2f : attacker.specialKind() == SpecialKind::Submission ? 1.5f : 2.0f;
            defender.knockDown(duration);
            defender.knockdownCount_ = previousCount;
        }
    }
    return report;
}

void CombatSystem::separate(Fighter& a, Fighter& b) {
    // Facing preserves the previous ordering even when a large step crosses both centres.
    const bool aLeft = a.getFacing() != b.getFacing() ? a.getFacing() > 0 : a.getX() <= b.getX();
    Fighter& left = aLeft ? a : b;
    Fighter& right = aLeft ? b : a;
    float lx = std::clamp(left.getX(), kArenaLeft, kArenaRight);
    float rx = std::clamp(right.getX(), kArenaLeft, kArenaRight);
    const float gap = 2 * kBodyHalfWidth;
    if (rx - lx < gap) {
        const float mid = (lx + rx) * .5f;
        lx = std::clamp(mid - gap * .5f, kArenaLeft, kArenaRight - gap);
        rx = lx + gap;
    }
    left.setX(lx); right.setX(rx);
}
void CombatSystem::updateFacing(Fighter& a, Fighter& b) {
    const int dir = a.getX() <= b.getX() ? 1 : -1;
    if (a.getState() != FighterState::Attacking && !a.isDown()) a.setFacing(dir);
    if (b.getState() != FighterState::Attacking && !b.isDown()) b.setFacing(-dir);
}
