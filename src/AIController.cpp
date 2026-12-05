#include "AIController.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace {
float roll(std::mt19937& rng) { return std::uniform_real_distribution<float>(0, 1)(rng); }
AttackType pick(const AIContext& ctx, std::initializer_list<AttackType> choices) {
    const auto index = std::uniform_int_distribution<int>(0, static_cast<int>(choices.size()) - 1)(ctx.rng);
    return *(choices.begin() + index);
}
class PressureBoxer final : public AIStrategy {
public:
    const char* name() const override { return "Pressure Boxer"; }
    float preferredRange() const override { return 110; }
    float tempo() const override { return 1.3f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        static constexpr AttackType sequence[]{AttackType::Jab, AttackType::Cross, AttackType::Hook, AttackType::Uppercut};
        if (ctx.distance > 130) return AttackType::Jab;
        const AttackType result = sequence[next_]; next_ = (next_ + 1) % 4; return result;
    }
private: int next_ = 0;
};
class CounterStriker final : public AIStrategy {
public:
    const char* name() const override { return "Counter Striker"; }
    float preferredRange() const override { return 155; }
    float tempo() const override { return .85f; }
    float specialWillingness() const override { return .45f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        return ctx.distance < 110 ? AttackType::Uppercut : pick(ctx, {AttackType::Cross, AttackType::Cross, AttackType::HighKick});
    }
};
class PocketBoxer final : public AIStrategy {
public:
    const char* name() const override { return "Pocket Boxer"; }
    float preferredRange() const override { return 105; }
    AttackType chooseAttack(const AIContext& ctx) override {
        return pick(ctx, {AttackType::Hook, AttackType::Hook, AttackType::BodyPunch, AttackType::Uppercut, AttackType::Cross});
    }
};
class AllRounder final : public AIStrategy {
public:
    const char* name() const override { return "All-Rounder"; }
    float preferredRange() const override { return 145; }
    AttackType chooseAttack(const AIContext& ctx) override {
        if (ctx.opponent.isGuarding()) return AttackType::LowKick;
        return pick(ctx, {AttackType::LowKick, AttackType::Jab, AttackType::Cross, AttackType::MiddleKick});
    }
};
class VolumeStriker final : public AIStrategy {
public:
    const char* name() const override { return "Volume Striker"; }
    float preferredRange() const override { return 140; }
    float tempo() const override { return 1.65f; }
    AttackType chooseAttack(const AIContext&) override {
        cross_ = !cross_; return cross_ ? AttackType::Jab : AttackType::Cross;
    }
private: bool cross_ = false;
};
class PowerStriker final : public AIStrategy {
public:
    const char* name() const override { return "Power Striker"; }
    float preferredRange() const override { return 125; }
    float specialWillingness() const override { return .4f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        return ctx.distance > 130 ? AttackType::LowKick : pick(ctx, {AttackType::LowKick, AttackType::Hook, AttackType::HighKick});
    }
};
class Grappler final : public AIStrategy {
public:
    const char* name() const override { return "Grappler"; }
    float preferredRange() const override { return 95; }
    float specialWillingness() const override { return .65f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        return pick(ctx, {AttackType::Clinch, AttackType::Clinch, AttackType::BodyPunch, AttackType::Takedown});
    }
};
class Wrestler final : public AIStrategy {
public:
    const char* name() const override { return "Wrestler"; }
    float preferredRange() const override { return 105; }
    float specialWillingness() const override { return .55f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        return pick(ctx, {AttackType::Takedown, AttackType::Takedown, AttackType::Clinch, AttackType::BodyPunch});
    }
};
}

DifficultyParams DifficultyParams::forLevel(Difficulty d) {
    switch (d) {
    case Difficulty::Easy: return {.45f, .15f, .6f, .3f, .05f};
    case Difficulty::Hard: return {.18f, .6f, 1.4f, .85f, .45f};
    case Difficulty::Champion: return {.10f, .8f, 1.7f, .95f, .65f};
    default: return {.30f, .35f, 1, .6f, .2f};
    }
}
std::unique_ptr<AIStrategy> makeStrategy(FightStyle style) {
    switch (style) {
    case FightStyle::PressureBoxer: return std::make_unique<PressureBoxer>();
    case FightStyle::CounterStriker: return std::make_unique<CounterStriker>();
    case FightStyle::PocketBoxer: return std::make_unique<PocketBoxer>();
    case FightStyle::AllRounder: return std::make_unique<AllRounder>();
    case FightStyle::VolumeStriker: return std::make_unique<VolumeStriker>();
    case FightStyle::PowerStriker: return std::make_unique<PowerStriker>();
    case FightStyle::Grappler: return std::make_unique<Grappler>();
    case FightStyle::Wrestler: return std::make_unique<Wrestler>();
    }
    return std::make_unique<AllRounder>();
}
AIController::AIController(FightStyle style, Difficulty difficulty, unsigned seed)
    : strategy_(makeStrategy(style)), difficulty_(difficulty), params_(DifficultyParams::forLevel(difficulty)),
      rng_(seed == 0 ? std::random_device{}() : seed) {}

FighterCommand AIController::update(const Fighter& self, const Fighter& opponent, float dt) {
    FighterCommand cmd;
    if (stationary_ || !std::isfinite(dt) || dt <= 0 || self.isDown() || self.getState() == FighterState::Victory) return cmd;
    decisionTimer_ = std::max(0.0f, decisionTimer_ - dt);
    guardHold_ = std::max(0.0f, guardHold_ - dt);
    retreatTimer_ = std::max(0.0f, retreatTimer_ - dt);
    feintTimer_ = std::max(0.0f, feintTimer_ - dt);
    intentTimer_ = std::max(0.0f, intentTimer_ - dt);
    const float distance = std::abs(opponent.getX() - self.getX());
    const float toward = opponent.getX() >= self.getX() ? 1.0f : -1.0f;
    const AIContext ctx{self, opponent, distance, dt, params_, rng_};

    if (!opponent.isCounterable()) { reactTimer_ = -1; reactedThisAttack_ = false; }
    else {
        reactTimer_ = reactTimer_ < 0 ? dt : reactTimer_ + dt;
        if (!reactedThisAttack_ && reactTimer_ >= params_.reactionTime) {
            reactedThisAttack_ = true;
            if (self.canAct() && distance <= opponent.currentAttack().range + 65 && roll(rng_) < params_.defendChance) {
                if ((opponent.currentAttack().target == Target::Head || opponent.currentAttack().grapple) &&
                    self.getStamina() >= 6 && roll(rng_) < .45f) {
                    cmd.slip = true;
                    decisionTimer_ = roll(rng_) < params_.counterChance ? .35f : .65f;
                } else if (roll(rng_) < params_.counterChance && self.getStamina() >= 20) {
                    cmd.hasAttack = true; cmd.attack = AttackType::Cross;
                } else guardHold_ = .35f;
            }
        }
    }
    if (self.getStamina() < 22) { cmd.guard = true; cmd.moveDir = -toward; return cmd; }
    cmd.guard = guardHold_ > 0;
    if (cmd.slip || cmd.hasAttack) return cmd;
    if (!self.canAct()) return cmd;
    if (opponent.isDown()) { cmd.guard = true; return cmd; }
    if (retreatTimer_ > 0) cmd.moveDir = -toward;
    else if (distance > strategy_->preferredRange() + 18) {
        cmd.moveDir = toward;
        cmd.fastStep = distance > 320 && self.getStamina() > 65;
    } else if (distance < strategy_->preferredRange() - 22) cmd.moveDir = -toward;
    else {
        if (intentTimer_ <= 0) {
            moveIntent_ = roll(rng_) < .3f ? -toward : 0;
            intentTimer_ = .2f + roll(rng_) * .35f;
        }
        cmd.moveDir = moveIntent_;
    }
    if (cmd.guard || feintTimer_ > 0 || distance > 190 || decisionTimer_ > 0) return cmd;
    decisionTimer_ = (.45f + roll(rng_) * .45f) / (params_.aggression * strategy_->tempo());
    if (roll(rng_) < .12f) { feintTimer_ = .18f; cmd.moveDir = toward; return cmd; }
    const SpecialMove special = self.specialAttack();
    if (self.specialCooldownLeft() <= 0 && self.getStamina() >= special.staminaCost &&
        !special.steps.empty() && distance <= special.steps.front().range + 35 && roll(rng_) < strategy_->specialWillingness()) {
        cmd.special = true; cmd.moveDir = 0; return cmd;
    }
    cmd.attack = roll(rng_) < params_.smartChoice ? strategy_->chooseAttack(ctx) :
        pick(ctx, {AttackType::Jab, AttackType::Cross, AttackType::Hook, AttackType::LowKick, AttackType::BodyPunch});
    if (distance < 100 && roll(rng_) < .25f) {
        cmd.attack = pick(ctx, {AttackType::Hook, AttackType::Uppercut}); retreatTimer_ = .25f;
    }
    if (opponent.attackPhase() == AttackPhase::Recovery && roll(rng_) < params_.counterChance) cmd.attack = AttackType::Cross;
    const auto& attack = AttackData::get(cmd.attack);
    if (distance <= attack.range + 40 && self.getStamina() >= attack.staminaCost && (!attack.heavy || self.getStamina() >= 20)) {
        cmd.hasAttack = true; cmd.moveDir = 0;
    }
    return cmd;
}
