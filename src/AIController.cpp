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
    float tempo() const override { return 1.15f; }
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
    float preferredRange() const override { return 130; }
    float tempo() const override { return .78f; }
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
    float tempo() const override { return 1.05f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        if (ctx.opponent.isGuarding()) return AttackType::LowKick;
        return pick(ctx, {AttackType::LowKick, AttackType::Jab, AttackType::Cross, AttackType::MiddleKick});
    }
};
class VolumeStriker final : public AIStrategy {
public:
    const char* name() const override { return "Volume Striker"; }
    float preferredRange() const override { return 140; }
    float tempo() const override { return 1.05f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        if (roll(ctx.rng) < .3f) return pick(ctx, {AttackType::BodyPunch, AttackType::LowKick});
        cross_ = !cross_; return cross_ ? AttackType::Jab : AttackType::Cross;
    }
private: bool cross_ = false;
};
class PowerStriker final : public AIStrategy {
public:
    const char* name() const override { return "Power Striker"; }
    float preferredRange() const override { return 125; }
    float specialWillingness() const override { return .4f; }
    float tempo() const override { return .85f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        return ctx.distance > 130 ? AttackType::LowKick :
            pick(ctx, {AttackType::Jab, AttackType::Cross, AttackType::LowKick, AttackType::Hook});
    }
};
class Grappler final : public AIStrategy {
public:
    const char* name() const override { return "Grappler"; }
    float preferredRange() const override { return 95; }
    float specialWillingness() const override { return .65f; }
    float tempo() const override { return 1.15f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        if (ctx.opponent.isGuarding()) return AttackType::Clinch;
        return pick(ctx, {AttackType::Jab, AttackType::Clinch, AttackType::BodyPunch, AttackType::Cross});
    }
};
class Wrestler final : public AIStrategy {
public:
    const char* name() const override { return "Wrestler"; }
    float preferredRange() const override { return 95; }
    float specialWillingness() const override { return .55f; }
    float tempo() const override { return 1.12f; }
    AttackType chooseAttack(const AIContext& ctx) override {
        if (ctx.opponent.isGuarding()) return AttackType::Clinch;
        return pick(ctx, {AttackType::Jab, AttackType::Cross, AttackType::Clinch, AttackType::BodyPunch});
    }
};
}

DifficultyParams DifficultyParams::forLevel(Difficulty d) {
    switch (d) {
    case Difficulty::Easy: return {.12f, .45f, .85f, .3f, .05f};
    case Difficulty::Hard: return {.05f, .85f, 1.1f, .8f, .35f};
    case Difficulty::Champion: return {.025f, .98f, 1.25f, .9f, .65f};
    default: return {.08f, .60f, 1, .6f, .2f};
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
    model_.observe(opponent, self, dt);
    if (stationary_ || !std::isfinite(dt) || dt <= 0 || self.isDown() || self.getState() == FighterState::Victory) return cmd;
    float mash = 0, turtle = 0, kicks = 0, retreat = 0, dodges = 0, shots = 0;
    for (const auto& read : activeReads()) {
        switch (read.kind) {
        case Adaptation::CounterMashing: mash = read.strength; break;
        case Adaptation::PunishGuard: turtle = read.strength; break;
        case Adaptation::RangeVsKicks: kicks = read.strength; break;
        case Adaptation::PressureRetreat: retreat = read.strength; break;
        case Adaptation::BaitDodges: dodges = read.strength; break;
        case Adaptation::StuffTakedowns: shots = read.strength; break;
        }
    }
    const float counterChance = params_.counterChance + (1 - params_.counterChance) * mash;
    const float preferredRange = strategy_->preferredRange() + 35 * kicks + 20 * shots - 18 * retreat - 15 * turtle;
    decisionTimer_ = std::max(0.0f, decisionTimer_ - dt);
    guardHold_ = std::max(0.0f, guardHold_ - dt);
    retreatTimer_ = std::max(0.0f, retreatTimer_ - dt);
    feintTimer_ = std::max(0.0f, feintTimer_ - dt);
    intentTimer_ = std::max(0.0f, intentTimer_ - dt);
    const float distance = std::abs(opponent.getX() - self.getX());
    const float toward = opponent.getX() >= self.getX() ? 1.0f : -1.0f;
    const AIContext ctx{self, opponent, distance, dt, params_, rng_};

    // Predict the next repeated strike at the end of recovery. Reactively jabbing
    // into a jab already in startup is too late; this intercept uses observed rhythm.
    if (mash > 0 && self.canAct() && self.getStamina() >= 25 && distance <= 155 &&
        opponent.attackPhase() == AttackPhase::Recovery && opponent.attackPhaseProgress() > .55f &&
        roll(rng_) < .75f * mash) {
        cmd.hasAttack = true; cmd.attack = AttackType::Jab; guardHold_ = 0;
        decisionTimer_ = .35f; return cmd;
    }

    if (!opponent.isCounterable()) { reactTimer_ = -1; reactedThisAttack_ = false; }
    else {
        reactTimer_ = reactTimer_ < 0 ? dt : reactTimer_ + dt;
        if (!reactedThisAttack_ && reactTimer_ >= params_.reactionTime * (1 - .4f * mash)) {
            reactedThisAttack_ = true;
            const float defendChance = std::min(1.0f, params_.defendChance + .2f * std::max(kicks, shots));
            if (self.canAct() && distance <= opponent.currentAttack().range + 65 && roll(rng_) < defendChance) {
                // A slip lasts .35 s: starting one at the first sight of a .40 s
                // high kick can end before contact. Read the kick, guard through
                // its remaining startup, and intercept at punching distance.
                if (kicks > 0 && opponent.currentAttack().type == AttackType::HighKick && roll(rng_) < kicks) {
                    if (distance <= 155 && self.getStamina() >= 25 && roll(rng_) < kicks) {
                        cmd.hasAttack = true; cmd.attack = AttackType::Jab; guardHold_ = 0;
                        decisionTimer_ = .35f; return cmd;
                    }
                    guardHold_ = std::max(.45f, opponent.currentAttack().startupTime + .15f);
                } else if ((opponent.currentAttack().target == Target::Head || opponent.currentAttack().grapple) &&
                    self.getStamina() >= 6 && roll(rng_) < (opponent.currentAttack().grapple ? .45f + .3f * shots : .20f + .35f * std::max(mash, kicks))) {
                    cmd.slip = true;
                    decisionTimer_ = roll(rng_) < counterChance ? .35f : .65f;
                } else guardHold_ = .45f;
            }
        }
    }
    if (self.getStamina() < 22) { cmd.guard = true; cmd.moveDir = -toward; return cmd; }
    cmd.guard = guardHold_ > 0;
    if (cmd.slip || cmd.hasAttack) return cmd;
    if (!self.canAct()) return cmd;
    if (opponent.isDown()) { cmd.guard = true; return cmd; }
    if (retreatTimer_ > 0) cmd.moveDir = -toward;
    else if (distance > preferredRange + 18) {
        cmd.moveDir = toward;
        cmd.fastStep = distance > 320 - 160 * retreat && self.getStamina() > 65;
    } else if (distance < preferredRange - 22) cmd.moveDir = -toward;
    else {
        if (intentTimer_ <= 0) {
            moveIntent_ = roll(rng_) < .3f ? -toward : 0;
            intentTimer_ = .2f + roll(rng_) * .35f;
        }
        cmd.moveDir = moveIntent_;
    }
    if (cmd.guard || feintTimer_ > 0 || distance > 190 || decisionTimer_ > 0) return cmd;
    decisionTimer_ = (2.5f + roll(rng_) * 1.5f) / (params_.aggression * strategy_->tempo());
    if (roll(rng_) < .12f + .35f * dodges) {
        feintTimer_ = .18f + .2f * dodges; cmd.moveDir = toward;
        if (dodges > 0) decisionTimer_ = feintTimer_ + .12f;
        return cmd;
    }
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
    if (opponent.attackPhase() == AttackPhase::Recovery && roll(rng_) < counterChance) cmd.attack = AttackType::Cross;
    // Reweight the chosen style attack only when a sufficiently strong habit exists.
    if (turtle > 0 && roll(rng_) < .65f * turtle)
        cmd.attack = pick(ctx, {AttackType::Takedown, AttackType::Clinch, AttackType::BodyPunch});
    if (shots > 0 && opponent.attackPhase() == AttackPhase::Recovery && roll(rng_) < .5f * shots)
        cmd.attack = AttackType::Uppercut;
    if (kicks > 0 && distance > 140 && roll(rng_) < .4f * kicks) cmd.attack = AttackType::LowKick;
    const auto& attack = AttackData::get(cmd.attack);
    if (distance <= attack.range + 40 && self.getStamina() >= attack.staminaCost && (!attack.heavy || self.getStamina() >= 20)) {
        cmd.hasAttack = true; cmd.moveDir = 0;
    } else if (distance > attack.range + 40) {
        // Close the remaining gap instead of spending an entire attack decision
        // waiting after choosing a short punch or clinch outside its reach.
        cmd.moveDir = toward;
        decisionTimer_ = .15f;
    }
    return cmd;
}

std::vector<AdaptationRead> AIController::activeReads() const {
    if (!adaptive_) return {};
    constexpr float factors[]{.25f, .55f, .8f, 1.0f};
    auto reads = model_.reads();
    for (auto& read : reads) read.strength *= factors[std::clamp(static_cast<int>(difficulty_), 0, 3)];
    reads.erase(std::remove_if(reads.begin(), reads.end(), [](const AdaptationRead& r) { return r.strength < .15f; }), reads.end());
    return reads;
}
