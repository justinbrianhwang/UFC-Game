#include "OpponentModel.h"
#include <algorithm>
#include <cmath>

void OpponentModel::reset() { *this = OpponentModel{}; }

void OpponentModel::observe(const Fighter& watched, const Fighter& other, float dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    const float decay = std::exp2(-dt / kHalfLife);
    // Exact integration of time exposure makes constant habits independent of sample rate.
    const float exposure = -std::expm1(-dt * std::log(2.0f) / kHalfLife) * kHalfLife / std::log(2.0f);
    if (exposure <= 0) return; // Subnormal dt can underflow the integrated exposure.
    for (float* value : {&attackWeight_, &punchW_, &kickW_, &grappleW_, &specialW_,
                        &highKickW_, &repeatW_, &timeW_, &guardW_, &dodgeW_,
                        &distanceW_, &moveW_, &retreatW_}) *value *= decay;
    timeW_ += exposure;
    habits_.observedSeconds += dt;
    if (watched.isGuarding()) guardW_ += exposure;
    distanceW_ += std::abs(watched.getX() - other.getX()) * exposure;
    const auto phase = watched.attackPhase();
    const auto state = watched.getState();
    // Recovery -> Startup includes buffered attacks. Special chains remain one attack,
    // including their intermediate Recovery -> Startup transitions.
    const bool special = watched.isPerformingSpecial();
    if (phase == AttackPhase::Startup && lastPhase_ != AttackPhase::Startup &&
        (!special || lastAttack_ != AttackType::Special || lastPhase_ == AttackPhase::None)) {
        const auto attack = special ? AttackType::Special : watched.currentAttack().type;
        ++attackCount_; attackWeight_ += 1;
        if (attack == lastAttack_) repeatW_ += 1;
        if (special) specialW_ += 1;
        else if (attack <= AttackType::BodyPunch) punchW_ += 1;
        else if (attack <= AttackType::HighKick) kickW_ += 1;
        else grappleW_ += 1;
        if (!special && attack == AttackType::HighKick) highKickW_ += 1;
        lastAttack_ = attack;
    }
    if (state == FighterState::Dodging && (lastState_ != FighterState::Dodging ||
        watched.timeSinceDodgeStart() < lastDodgeElapsed_)) dodgeW_ += 1;
    lastDodgeElapsed_ = watched.timeSinceDodgeStart();
    // Only voluntary walking/guard movement counts: do not classify hit knockback as retreat.
    if (hasLast_ && (state == FighterState::Walking || state == FighterState::Guarding)) {
        const float movement = watched.getX() - lastX_;
        if (std::abs(movement) > .001f) {
            moveW_ += exposure;
            if (movement * (other.getX() - watched.getX()) < 0) retreatW_ += exposure;
        }
    }
    lastX_ = watched.getX(); hasLast_ = true; lastState_ = state; lastPhase_ = phase;
    const float attackDenom = std::max(attackWeight_, .000001f);
    habits_.attacksPerMinute = 60 * attackWeight_ / timeW_;
    habits_.punchShare = punchW_ / attackDenom;
    habits_.kickShare = kickW_ / attackDenom;
    habits_.grappleShare = grappleW_ / attackDenom;
    habits_.specialShare = specialW_ / attackDenom;
    habits_.highKickShare = highKickW_ / attackDenom;
    habits_.repeatShare = repeatW_ / attackDenom;
    habits_.guardTimeShare = guardW_ / timeW_;
    habits_.dodgesPerMinute = 60 * dodgeW_ / timeW_;
    habits_.averageDistance = distanceW_ / timeW_;
    habits_.retreatShare = retreatW_ / std::max(moveW_, .000001f);
}

std::vector<AdaptationRead> OpponentModel::reads() const {
    std::vector<AdaptationRead> result;
    if (habits_.observedSeconds < 6) return result;
    const auto add = [&](Adaptation kind, float value, float threshold, float full, const char* text) {
        if (value > threshold)
            result.push_back({kind, std::clamp((value - threshold) / (full - threshold), 0.0f, 1.0f), text});
    };
    // Linear ramps: repeat .45->.85 (>=15 attacks/min), guard .35->.80,
    // high kicks .25->.65, retreat .55->.95, dodges 12->30/min, grapples .30->.70.
    // Attack reads need four starts; passive guard/retreat/dodge reads need only
    // six seconds, so a pure turtle can be read without ever throwing a strike.
    if (attackCount_ >= 4 && habits_.attacksPerMinute >= 15)
        add(Adaptation::CounterMashing, habits_.repeatShare, .45f, .85f, "YOU MASH PUNCHES - MORE COUNTERS");
    add(Adaptation::PunishGuard, habits_.guardTimeShare, .35f, .80f, "YOU TURTLE UP - MORE TAKEDOWNS");
    if (attackCount_ >= 4)
        add(Adaptation::RangeVsKicks, habits_.highKickShare, .25f, .65f, "YOU LOVE HIGH KICKS - KEEPING RANGE");
    // Require actual recent movement, not one retreat step followed by standing still.
    if (moveW_ > 1)
        add(Adaptation::PressureRetreat, habits_.retreatShare, .55f, .95f, "YOU BACK OFF - MORE PRESSURE");
    add(Adaptation::BaitDodges, habits_.dodgesPerMinute, 12, 30, "YOU DODGE A LOT - FEINTS");
    if (attackCount_ >= 4)
        add(Adaptation::StuffTakedowns, habits_.grappleShare, .30f, .70f, "YOU SHOOT A LOT - STUFFING TAKEDOWNS");
    // Shares alone do not fade when no new attacks arrive. Fade confidence too.
    for (auto& read : result)
        if (read.kind == Adaptation::CounterMashing || read.kind == Adaptation::RangeVsKicks ||
            read.kind == Adaptation::StuffTakedowns) read.strength *= std::min(1.0f, attackWeight_ / 4);
    std::stable_sort(result.begin(), result.end(), [](const AdaptationRead& a, const AdaptationRead& b) {
        return a.strength > b.strength;
    });
    return result;
}
