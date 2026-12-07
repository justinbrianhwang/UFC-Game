#include "Fighter.h"
#include "AdvancedCombat.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
float nonnegative(float x) { return std::isfinite(x) ? std::max(0.0f, x) : 0.0f; }
}

Fighter::Fighter(FighterProfile profile) : profile_(std::move(profile)) {}
Fighter::~Fighter() = default;

void Fighter::setState(FighterState s) {
    if (state_ != s) { state_ = s; stateTime_ = 0; }
}
void Fighter::resetForMatch(float x, int facing) {
    health_ = stamina_ = 100;
    headDamage_ = bodyDamage_ = legDamage_ = 0;
    specialCooldown_ = 0;
    knockdownCount_ = 0;
    exhausted_ = false;
    stance_ = profile_.stance;
    feintsThrown_ = 0;
    resetPositionForRound(x, facing);
}
void Fighter::resetPositionForRound(float x, int facing) {
    x_ = std::clamp(x, kArenaLeft, kArenaRight);
    setFacing(facing);
    interruptAttack();
    state_ = FighterState::Idle;
    stateTime_ = stunTimer_ = dodgeElapsed_ = invulnTimer_ = regenDelay_ = hitFlash_ = 0;
    dodgeKind_ = DodgeKind::None;
    guardHeld_ = whiffed_ = startedPending_ = false;
    startedQueue_.clear();
    currentSpecial_ = SpecialMove{};
    currentAttack_ = AttackData{};
    stanceTimer_ = feintCooldown_ = feintChainTimer_ = 0;
    feint_ = feintRevealed_ = false;
    feintChain_ = 0;
}
void Fighter::recoverBetweenRounds() {
    health_ = std::min(100.0f, health_ + 10);
    recoverStamina(40);
}
void Fighter::setFacing(int facing) { facing_ = facing < 0 ? -1 : 1; }
bool Fighter::canAct() const {
    return state_ == FighterState::Idle || state_ == FighterState::Walking || state_ == FighterState::Guarding;
}
bool Fighter::isCounterable() const { return phase_ == AttackPhase::Startup || phase_ == AttackPhase::Active; }

void Fighter::update(float dt) {
    dt = nonnegative(dt);
    if (dt == 0) return;
    // An already active strike may trade on the contact substep. Clear it before
    // advancing time again, so hit stun cannot leave an attack running afterward.
    if (state_ == FighterState::HitStun && phase_ != AttackPhase::None) interruptAttack();
    stateTime_ += dt;
    specialCooldown_ = std::max(0.0f, specialCooldown_ - dt);
    invulnTimer_ = std::max(0.0f, invulnTimer_ - dt);
    hitFlash_ = std::max(0.0f, hitFlash_ - dt);
    const float regenTime = std::max(0.0f, dt - regenDelay_);
    regenDelay_ = std::max(0.0f, regenDelay_ - dt);
    if (state_ != FighterState::Knockout && state_ != FighterState::Victory) {
        const float stat = .75f + static_cast<float>(profile_.stats.stamina) * .0025f;
        recoverStamina(regenTime * 13 * stat * (1 - .005f * bodyDamage_) *
                       (isGuarding() ? .5f : 1) * (1 + staminaRegenBonus_));
    }
    if (advanced_) {
        if (stanceTimer_ > 0) {
            stanceTimer_ -= dt;
            if (stanceTimer_ <= 0) {
                stanceTimer_ = 0;
                stance_ = stance_ == Stance::Orthodox ? Stance::Southpaw : Stance::Orthodox;
            }
        }
        feintCooldown_ = std::max(0.0f, feintCooldown_ - dt);
        feintChainTimer_ = std::max(0.0f, feintChainTimer_ - dt);
        if (feintChainTimer_ == 0) feintChain_ = 0;
    }
    if (state_ == FighterState::Attacking) advanceAttack(dt);
    else if (state_ == FighterState::Dodging) {
        dodgeElapsed_ += dt;
        if (dodgeElapsed_ >= .35f) {
            dodgeKind_ = DodgeKind::None;
            setState(guardHeld_ ? FighterState::Guarding : FighterState::Idle);
        }
    } else if (state_ == FighterState::HitStun || state_ == FighterState::Knockdown) {
        stunTimer_ -= dt;
        if (stunTimer_ <= 0) {
            if (state_ == FighterState::Knockdown) invulnTimer_ = std::max(0.0f, 1.0f + stunTimer_);
            setState(guardHeld_ ? FighterState::Guarding : FighterState::Idle);
        }
    }
}

void Fighter::move(float dir, float dt, bool fastStep) {
    if (!canAct() || !std::isfinite(dir)) return;
    dir = std::clamp(dir, -1.0f, 1.0f);
    dt = nonnegative(dt);
    float multiplier = 1;
    if (fastStep && stamina_ > 0) {
        // Pro-rate the boost if a long frame uses the last of the stamina.
        multiplier += .7f * (dt > 0 ? std::min(1.0f, stamina_ / (12 * dt)) : 1);
        if (dir != 0) { spendStamina(12 * dt); regenDelay_ = std::max(regenDelay_, .2f); }
    }
    // World-space float precision differs across the arena (notably at x=1024).
    // A symmetric 1/4096-pixel grid prevents repeated mirrored steps drifting
    // apart. The maximum rounding is <0.00013 px; movement speeds are unchanged.
    const double centre = (kArenaLeft + kArenaRight) * .5;
    const double offset = static_cast<double>(x_) - centre +
        static_cast<double>(dir) * moveSpeed() * multiplier * dt;
    x_ = std::clamp(static_cast<float>(centre + std::round(offset * 4096) / 4096), kArenaLeft, kArenaRight);
    if (!isGuarding()) setState(dir == 0 ? FighterState::Idle : FighterState::Walking);
}
void Fighter::guard(bool on) {
    guardHeld_ = on;
    if (canAct()) setState(on ? FighterState::Guarding : FighterState::Idle);
}
bool Fighter::dodge(DodgeKind kind) {
    if (kind == DodgeKind::None || !canAct() || stamina_ < 6 || stanceTimer_ > 0) return false;
    spendStamina(6);
    regenDelay_ = .8f;
    dodgeElapsed_ = 0;
    dodgeKind_ = kind;
    setState(FighterState::Dodging);
    return true;
}
bool Fighter::attack(AttackType type) {
    if (type == AttackType::Special) return useSpecial();
    if (type < AttackType::Jab || type >= AttackType::Special) return false;
    if (state_ == FighterState::Attacking) {
        if (phase_ == AttackPhase::Recovery || (phase_ == AttackPhase::Active && phaseTimer_ <= .15f)) {
            bufferedAttack_ = type;
            hasBufferedAttack_ = true;
            bufferTimer_ = .3f;
            return true;
        }
        return false;
    }
    const auto& data = AttackData::get(type);
    if (stanceTimer_ > 0) return false;
    if (!canAct() || exhausted_ || stamina_ < data.staminaCost || (data.heavy && stamina_ < 20)) return false;
    spendStamina(data.staminaCost);
    specialActive_ = false;
    beginAttack(data);
    return true;
}
bool Fighter::useSpecial() {
    if (!canAct() || exhausted_ || specialCooldown_ > 0 || stanceTimer_ > 0) return false;
    SpecialMove move = specialAttack();
    if (move.steps.empty() || stamina_ < move.staminaCost || stamina_ < 20) return false;
    spendStamina(move.staminaCost);
    currentSpecial_ = std::move(move);
    specialCooldown_ = currentSpecial_.cooldown;
    invulnTimer_ = std::max(invulnTimer_, currentSpecial_.invulnerableTime);
    pendingSteps_.assign(currentSpecial_.steps.begin() + 1, currentSpecial_.steps.end());
    specialActive_ = true;
    AttackData first = currentSpecial_.steps.front();
    first.startupTime += currentSpecial_.invulnerableTime;
    beginAttack(first);
    startedQueue_.back().firstSpecialStep = true;
    return true;
}
void Fighter::beginAttack(const AttackData& data) {
    currentAttack_ = data;
    phase_ = AttackPhase::Startup;
    phaseTimer_ = data.startupTime;
    recoveryPenalty_ = 0;
    attackHasHit_ = false;
    regenDelay_ = .8f;
    setState(FighterState::Attacking);
    stateTime_ = 0;
    startedQueue_.push_back({data, specialActive_, false});
}
void Fighter::advanceAttack(float dt) {
    while (phase_ != AttackPhase::None && dt > 0) {
        const float elapsed = std::min(dt, std::max(0.0f, phaseTimer_));
        phaseTimer_ -= elapsed;
        dt -= elapsed;
        if (hasBufferedAttack_) {
            bufferTimer_ -= elapsed;
            if (bufferTimer_ < -0.00001f) hasBufferedAttack_ = false;
        }
        if (phaseTimer_ > .000001f) break;
        if (phase_ == AttackPhase::Startup && feint_) {
            // A feint never gets an active window; it is revealed when its startup ends.
            feintRevealed_ = true;
            phase_ = AttackPhase::Recovery;
            phaseTimer_ = adv::kFeintRecovery;
        } else if (phase_ == AttackPhase::Startup) {
            phase_ = AttackPhase::Active;
            phaseTimer_ = currentAttack_.activeTime;
        } else if (phase_ == AttackPhase::Active) {
            if (!attackHasHit_) whiffed_ = true;
            phase_ = AttackPhase::Recovery;
            phaseTimer_ = currentAttack_.recoveryTime + recoveryPenalty_;
        } else finishAttack();
    }
}
void Fighter::finishAttack() {
    if (specialActive_ && !pendingSteps_.empty()) {
        const AttackData next = pendingSteps_.front();
        pendingSteps_.pop_front();
        beginAttack(next);
        return;
    }
    phase_ = AttackPhase::None;
    phaseTimer_ = recoveryPenalty_ = 0;
    specialActive_ = false;
    feint_ = false;
    setState(guardHeld_ ? FighterState::Guarding : FighterState::Idle);
    const bool buffered = hasBufferedAttack_;
    hasBufferedAttack_ = false;
    if (buffered) attack(bufferedAttack_);
}
void Fighter::interruptAttack() {
    phase_ = AttackPhase::None;
    phaseTimer_ = recoveryPenalty_ = bufferTimer_ = 0;
    pendingSteps_.clear();
    specialActive_ = hasBufferedAttack_ = attackHasHit_ = feint_ = false;
    if (state_ == FighterState::Attacking) setState(guardHeld_ ? FighterState::Guarding : FighterState::Idle);
}

void Fighter::takeDamage(float hpDamage, Target target, float hitStun, float staminaDamage) {
    const float damage = nonnegative(hpDamage);
    health_ = std::clamp(health_ - damage, 0.0f, 100.0f);
    float* part = target == Target::Head ? &headDamage_ : (target == Target::Body ? &bodyDamage_ : &legDamage_);
    *part = std::min(100.0f, *part + damage);
    spendStamina(nonnegative(staminaDamage) + (target == Target::Body ? damage * .2f : 0));
    if (damage > 0) hitFlash_ = .15f;
    if (health_ <= 0) { knockOut(); return; }
    if ((damage > 0 || hitStun > 0) && !(hitStun > 0 && isAttackActive() && !attackHasHit_)) interruptAttack();
    if (hitStun > 0 && !isDown() && state_ != FighterState::Victory) {
        dodgeKind_ = DodgeKind::None;
        stunTimer_ = nonnegative(hitStun);
        setState(FighterState::HitStun);
    }
}
void Fighter::applyBlockStun(float seconds) {
    if (isKnockedOut()) return;
    interruptAttack();
    stunTimer_ = nonnegative(seconds);
    setState(FighterState::HitStun);
}
void Fighter::knockDown(float seconds) {
    if (isKnockedOut()) return;
    if (!isDown()) ++knockdownCount_;
    interruptAttack();
    dodgeKind_ = DodgeKind::None;
    stunTimer_ = nonnegative(seconds);
    setState(FighterState::Knockdown);
}
void Fighter::knockOut() {
    interruptAttack();
    dodgeKind_ = DodgeKind::None;
    setState(FighterState::Knockout);
}
void Fighter::setVictory() { interruptAttack(); setState(FighterState::Victory); }
void Fighter::spendStamina(float amount) {
    stamina_ = std::clamp(stamina_ - nonnegative(amount), 0.0f, 100.0f);
    if (stamina_ <= 0) exhausted_ = true;
}
void Fighter::recoverStamina(float amount) {
    stamina_ = std::clamp(stamina_ + nonnegative(amount), 0.0f, 100.0f);
    if (stamina_ >= 20) exhausted_ = false;
}
void Fighter::pushBack(float pixels) { x_ = std::clamp(x_ - facing_ * nonnegative(pixels), kArenaLeft, kArenaRight); }
float Fighter::attackPhaseProgress() const {
    float duration = 0;
    if (phase_ == AttackPhase::Startup) duration = currentAttack_.startupTime;
    if (phase_ == AttackPhase::Active) duration = currentAttack_.activeTime;
    if (phase_ == AttackPhase::Recovery) duration = currentAttack_.recoveryTime + recoveryPenalty_;
    return duration > 0 ? std::clamp(1 - phaseTimer_ / duration, 0.0f, 1.0f) : 0;
}
Box Fighter::hurtbox() const {
    const float height = kFighterHeight * (isDodging() && dodgeKind_ == DodgeKind::Duck ? .65f : 1);
    return {x_ - 40, kFloorY - height, 80, height};
}
Box Fighter::hitbox() const {
    if (!isAttackActive()) return {};
    float top = 0, bottom = .2f;
    if (currentAttack_.target == Target::Body) { top = .3f; bottom = .6f; }
    if (currentAttack_.target == Target::Leg) { top = .65f; bottom = 1; }
    return {facing_ > 0 ? x_ : x_ - currentAttack_.range,
        kFloorY - kFighterHeight + top * kFighterHeight,
        currentAttack_.range, (bottom - top) * kFighterHeight};
}
bool Fighter::popStartedAttack(AttackData& out, bool& wasSpecial) {
    if (startedQueue_.empty()) return false;
    out = startedQueue_.front().attack;
    wasSpecial = startedQueue_.front().special;
    startedQueue_.pop_front();
    return true;
}
bool Fighter::popWhiffed() { const bool result = whiffed_; whiffed_ = false; return result; }
float Fighter::specialCooldownTotal() const { return specialAttack().cooldown; }
float Fighter::staminaDamageFactor() const {
    return stamina_ >= 80 ? 1 : stamina_ >= 50 ? .92f : stamina_ >= 20 ? .8f : .65f;
}
float Fighter::powerFactor() const { return .70f + .003f * std::clamp(profile_.stats.power, 0, 100); }
float Fighter::defenseFactor() const { return 1.15f - .003f * std::clamp(profile_.stats.defense, 0, 100); }
float Fighter::moveSpeed() const {
    return (220 + profile_.stats.speed * 2.0f) * (1 - .0045f * legDamage_)
        * (stamina_ < 20 ? .7f : stamina_ < 50 ? .85f : 1) * (isGuarding() ? .5f : 1);
}

// ---------------------------------------------------------------- advanced rules
namespace {
bool leadSide(AttackType t) { return t == AttackType::Jab || t == AttackType::Hook || t == AttackType::LowKick; }
bool rearSide(AttackType t) {
    return t == AttackType::Cross || t == AttackType::Uppercut || t == AttackType::BodyPunch ||
           t == AttackType::MiddleKick || t == AttackType::HighKick;
}
}
bool Fighter::switchStance() {
    if (!advanced_ || !canAct() || stanceTimer_ > 0 || stamina_ < adv::kStanceSwitchStamina) return false;
    spendStamina(adv::kStanceSwitchStamina);
    stanceTimer_ = adv::kStanceSwitchSeconds;
    return true;
}
float Fighter::stanceSwitchProgress() const {
    return stanceTimer_ > 0 ? std::clamp(1 - stanceTimer_ / adv::kStanceSwitchSeconds, 0.0f, 1.0f) : 0.0f;
}
bool Fighter::feint(AttackType type) {
    if (!advanced_ || type < AttackType::Jab || type > AttackType::HighKick) return false;
    if (!canAct() || exhausted_ || stanceTimer_ > 0 || feintCooldown_ > 0) return false;
    const float cost = adv::kFeintStamina + adv::kFeintChainStamina * static_cast<float>(feintChain_);
    if (stamina_ < cost) return false;
    spendStamina(cost);
    const auto& data = AttackData::get(type);
    currentAttack_ = data;
    phase_ = AttackPhase::Startup;
    phaseTimer_ = std::min(data.startupTime, adv::kFeintStartup);
    recoveryPenalty_ = 0;
    attackHasHit_ = false;
    specialActive_ = false;
    feint_ = true;
    regenDelay_ = std::max(regenDelay_, .4f);
    setState(FighterState::Attacking);
    stateTime_ = 0;
    feintCooldown_ = adv::kFeintCooldown;
    ++feintChain_;
    feintChainTimer_ = adv::kFeintChainWindow;
    ++feintsThrown_;
    return true;
}
bool Fighter::popFeintRevealed() { const bool r = feintRevealed_; feintRevealed_ = false; return r; }
bool Fighter::consumeSpecial(SpecialKind& kind) {
    if (!canAct() || exhausted_ || specialCooldown_ > 0 || stanceTimer_ > 0) return false;
    SpecialMove move = specialAttack();
    if (move.steps.empty() || stamina_ < move.staminaCost || stamina_ < 20) return false;
    spendStamina(move.staminaCost);
    specialCooldown_ = move.cooldown;
    kind = move.kind;
    return true;
}
float Fighter::stanceDamageFactor(AttackType type, const Fighter& defender) const {
    if (!advanced_) return 1.0f;
    const bool same = stance_ == defender.stance_;
    if (same && leadSide(type)) return adv::kClosedStanceLeadBonus;
    if (!same && rearSide(type)) return adv::kOpenStanceRearBonus;
    return 1.0f;
}
void Fighter::applyGrappleRecovery(float seconds) {
    if (isKnockedOut()) return;
    interruptAttack();
    stunTimer_ = std::max(stunTimer_, nonnegative(seconds));
    setState(FighterState::HitStun);
}
