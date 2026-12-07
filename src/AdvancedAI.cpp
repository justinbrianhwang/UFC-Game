#include "AdvancedAI.h"
#include <algorithm>
#include <cmath>

namespace {
float preferenceFor(FightStyle s) {
    switch (s) {
    case FightStyle::Grappler: return 0.95f;
    case FightStyle::Wrestler: return 0.9f;
    case FightStyle::AllRounder: return 0.5f;
    case FightStyle::PressureBoxer: return 0.25f;
    default: return 0.15f;
    }
}
bool feinter(FightStyle s) {
    return s == FightStyle::CounterStriker || s == FightStyle::PocketBoxer || s == FightStyle::AllRounder ||
           s == FightStyle::VolumeStriker;
}
bool switcher(FightStyle s) {
    return s == FightStyle::CounterStriker || s == FightStyle::PowerStriker || s == FightStyle::AllRounder;
}
}  // namespace

AdvancedAI::AdvancedAI(FightStyle style, Difficulty difficulty, unsigned seed)
    : style_(style), params_(DifficultyParams::forLevel(difficulty)), rng_(seed == 0 ? 1u : seed),
      grappler_(preferenceFor(style)) {
    shotTimer_ = 1.0f + uniform();
    stanceTimer_ = 8.0f + 10.0f * uniform();
}

GrappleAction AdvancedAI::choose(int side, const Fighter& self, const Fighter& opponent, const AdvancedState& s,
                                 float distance, std::uint32_t legal) {
    const float own = side == 0 ? s.clinchControl : -s.clinchControl;
    const float smart = params_.smartChoice;
    auto pick = [&](GrappleAction a) { return isLegal(legal, a) ? a : GrappleAction::None; };
    if (s.position == CombatPosition::Clinch) {
        if (grappler_ > 0.6f && own > 0.2f && self.getStamina() > 30 && uniform() < 0.5f) return pick(GrappleAction::Takedown);
        if (grappler_ < 0.4f && (own < 0.1f || uniform() < 0.3f)) return pick(GrappleAction::Disengage);
        return pick(GrappleAction::Control);
    }
    if (s.position != CombatPosition::Ground) return GrappleAction::None;
    const bool top = s.top == side;
    const GroundPosition p = s.ground;
    // Submission odds: own grappling and stamina against the opponent's (what a fighter can feel).
    const float mine = self.profile().stats.grappling * (0.55f + 0.45f * self.getStamina() / 100.0f);
    const float theirs = opponent.profile().stats.grappling * (0.55f + 0.45f * opponent.getStamina() / 100.0f);
    const bool goodOdds = mine > theirs * 1.05f || opponent.getHealth() < 40 || opponent.getStamina() < 25;
    if (top) {
        const bool subReady = (isLegal(legal, GrappleAction::Choke) || isLegal(legal, GrappleAction::Armbar)) && goodOdds;
        const bool openOpponent = opponent.getStamina() < 45 || opponent.getHealth() < 50;
        if (subReady && self.getStamina() > 25 && (openOpponent || grappler_ > 0.8f) && uniform() < 0.35f + 0.3f * smart)
            return isLegal(legal, GrappleAction::Choke) && (p == GroundPosition::BackControl || uniform() < 0.5f)
                       ? GrappleAction::Choke : pick(GrappleAction::Armbar);
        if (p == GroundPosition::BackControl || uniform() < 0.45f - 0.25f * grappler_) return pick(GrappleAction::GroundStrike);
        if (grappler_ < 0.3f && (p == GroundPosition::FullGuard || p == GroundPosition::HalfGuard) && uniform() < 0.25f)
            return pick(GrappleAction::StandUp);
        return pick(GrappleAction::Control);
    }
    // bottom
    if (p == GroundPosition::FullGuard || p == GroundPosition::HalfGuard) {
        const float r = uniform();
        if (grappler_ > 0.6f) {
            if (p == GroundPosition::FullGuard && goodOdds && r < 0.2f)
                return uniform() < 0.5f ? pick(GrappleAction::Armbar) : pick(GrappleAction::Choke);
            if (r < 0.55f) return pick(GrappleAction::Sweep);
            return p == GroundPosition::HalfGuard ? pick(GrappleAction::Escape) : pick(GrappleAction::StandUp);
        }
        if (r < 0.15f) return pick(GrappleAction::Sweep);
        if (p == GroundPosition::HalfGuard && r < 0.35f) return pick(GrappleAction::Escape);
        return pick(GrappleAction::StandUp);
    }
    return pick(GrappleAction::Escape);
}

void AdvancedAI::decide(int side, const Fighter& self, const Fighter& opponent, const AdvancedState& s,
                        float distance, float dt, FighterCommand& cmd) {
    if (side < 0 || side > 1 || !std::isfinite(dt) || dt <= 0) return;
    const std::uint32_t legal = legalGrappleMask(s, side, distance);
    const int other = 1 - side;
    holdTimer_ = std::max(0.0f, holdTimer_ - dt);
    shotTimer_ = std::max(0.0f, shotTimer_ - dt);
    stanceTimer_ = std::max(0.0f, stanceTimer_ - dt);

    // Defence against submissions has priority (with a difficulty-dependent reaction).
    if (s.submission.active() && s.submission.attacker == other) {
        if (!reacting_ || reactTo_ != GrappleAction::Choke) {
            reacting_ = true; reactTo_ = GrappleAction::Choke;
            reactTimer_ = params_.reactionTime * (1.5f - params_.defendChance);
        }
        reactTimer_ -= dt;
        cmd.grapple = reactTimer_ <= 0 ? GrappleAction::DefendSubmission : GrappleAction::None;
        cmd.hasAttack = cmd.special = cmd.feint = cmd.switchStance = false;
        return;
    }
    if (s.submission.active() && s.submission.attacker == side) {
        cmd.grapple = s.submission.kind == SubmissionKind::Choke ? GrappleAction::Choke : GrappleAction::Armbar;
        // give up a hopeless attempt (stamina) - otherwise keep squeezing
        if (self.getStamina() < 8) cmd.grapple = GrappleAction::None;
        return;
    }
    const GrappleAction seen = s.attempt[other].action;
    if (s.position == CombatPosition::Standing) {
        // React to a visible shot / clinch entry: sprawl or disengage after the reaction time.
        if (seen == GrappleAction::Takedown || seen == GrappleAction::ClinchEnter) {
            if (!reacting_ || reactTo_ != seen) {
                reacting_ = true; reactTo_ = seen;
                reactTimer_ = uniform() < params_.defendChance ? params_.reactionTime * 0.6f : 99.0f;
            }
            reactTimer_ -= dt;
            if (reactTimer_ <= 0) {
                cmd.grapple = seen == GrappleAction::Takedown ? GrappleAction::DefendTakedown : GrappleAction::Disengage;
                cmd.hasAttack = cmd.special = false;
                return;
            }
        } else reacting_ = false;
        if (s.attempt[side].active() || s.recovery[side] > 0 || !self.canAct()) return;
        if (stanceTimer_ <= 0 && distance > 220 && switcher(style_) && uniform() < 0.5f) {
            cmd.switchStance = true; cmd.hasAttack = false;
            stanceTimer_ = 10.0f + 15.0f * uniform();
            return;
        }
        if (cmd.hasAttack && feinter(style_) && cmd.attack <= AttackType::HighKick && uniform() < 0.12f) {
            cmd.feint = true; cmd.hasAttack = false;
            return;
        }
        if (shotTimer_ <= 0) {
            shotTimer_ = 0.4f;
            const float tempo = params_.aggression * 0.06f;
            if (distance <= adv::kTakedownRange && distance > 90 && self.getStamina() > 30 &&
                uniform() < tempo * grappler_ * (opponent.isDown() ? 3.0f : 1.0f)) {
                cmd.grapple = GrappleAction::Takedown; cmd.hasAttack = cmd.special = false;
                return;
            }
            if (distance <= adv::kClinchEntryRange && self.getStamina() > 20 && uniform() < tempo * (0.2f + grappler_ * 0.6f)) {
                cmd.grapple = GrappleAction::ClinchEnter; cmd.hasAttack = cmd.special = false;
                return;
            }
        }
        return;
    }
    reacting_ = false;
    if (s.position == CombatPosition::Clinch) {
        // Strikes in the clinch: knees when in control, short punches otherwise.
        const float own = side == 0 ? s.clinchControl : -s.clinchControl;
        if (cmd.hasAttack) cmd.attack = own >= 0 ? AttackType::Clinch : (uniform() < 0.5f ? AttackType::BodyPunch : AttackType::Uppercut);
        cmd.special = false;
    }
    if (s.position == CombatPosition::Ground) {
        cmd.hasAttack = cmd.special = false;
        // Keep the guard up when the top fighter is winding up a strike (bottom).
        cmd.guard = s.top == other && seen == GrappleAction::GroundStrike && uniform() < params_.defendChance + 0.2f;
    }
    if (holdTimer_ <= 0 || !isLegal(legal, hold_) || s.attempt[side].active()) {
        hold_ = choose(side, self, opponent, s, distance, legal);
        holdTimer_ = 0.6f + 1.4f * uniform();
    }
    if (hold_ == GrappleAction::GroundStrike && s.attempt[side].active()) return;
    cmd.grapple = hold_;
    if (hold_ == GrappleAction::GroundStrike || hold_ == GrappleAction::Sweep || hold_ == GrappleAction::Takedown)
        holdTimer_ = std::min(holdTimer_, 0.35f);  // timed actions: decide again soon after
}
