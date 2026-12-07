// Advanced ruleset: stance and feint gating, clinch, takedowns, ground positions, submissions, cage
// interaction, referee stand-ups and grappling statistics. Every function here is only called when
// MatchConfig::ruleset == Ruleset::Advanced (see Match::update); the Legacy path never reaches it.
// State transitions, legality and formulas: docs/COMBAT_STATE_MACHINE.md.
#include "Match.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr std::uint32_t bit(GrappleAction a) { return 1u << static_cast<int>(a); }
bool timed(GrappleAction a) {
    return a == GrappleAction::ClinchEnter || a == GrappleAction::Takedown || a == GrappleAction::Sweep ||
           a == GrappleAction::GroundStrike;
}
bool submissionAction(GrappleAction a) { return a == GrappleAction::Choke || a == GrappleAction::Armbar; }
SubmissionKind kindOf(GrappleAction a) {
    return a == GrappleAction::Choke ? SubmissionKind::Choke : a == GrappleAction::Armbar ? SubmissionKind::Armbar
                                                                                         : SubmissionKind::None;
}
GrappleAction actionOf(SubmissionKind k) {
    return k == SubmissionKind::Choke ? GrappleAction::Choke : k == SubmissionKind::Armbar ? GrappleAction::Armbar
                                                                                         : GrappleAction::None;
}
GroundPosition advanceTarget(GroundPosition p) {
    switch (p) {
    case GroundPosition::FullGuard: return GroundPosition::HalfGuard;
    case GroundPosition::HalfGuard: return GroundPosition::SideControl;
    case GroundPosition::SideControl: return GroundPosition::Mount;
    case GroundPosition::Mount: return GroundPosition::BackControl;
    default: return GroundPosition::None;
    }
}
GroundPosition escapeTarget(GroundPosition p) {
    switch (p) {
    case GroundPosition::HalfGuard: return GroundPosition::FullGuard;
    case GroundPosition::SideControl: case GroundPosition::Mount: case GroundPosition::BackControl:
        return GroundPosition::HalfGuard;
    default: return GroundPosition::None;
    }
}
bool guardPosition(GroundPosition p) { return p == GroundPosition::FullGuard || p == GroundPosition::HalfGuard; }
float groundStrikeBase(GroundPosition p, bool top) {
    if (!top) return 2.5f;
    switch (p) {
    case GroundPosition::FullGuard: return 3.5f; case GroundPosition::HalfGuard: return 4.5f;
    case GroundPosition::SideControl: return 5.5f; case GroundPosition::Mount: return 7.0f;
    case GroundPosition::BackControl: return 6.0f; default: return 0.0f;
    }
}
float submissionPositionFactor(SubmissionKind k, GroundPosition p, bool attackerTop) {
    if (!attackerTop) return 0.85f;                                   // from the bottom of full guard
    if (k == SubmissionKind::Choke) return p == GroundPosition::BackControl ? 1.35f : 1.15f;
    return p == GroundPosition::Mount ? 1.15f : 1.0f;
}
bool attackingNow(const Fighter& f) {
    return !f.isFeinting() && (f.attackPhase() == AttackPhase::Startup || f.attackPhase() == AttackPhase::Active);
}
float staminaFactor(const Fighter& f) { return 0.55f + 0.45f * f.getStamina() / 100.0f; }
}  // namespace

const char* toString(CombatPosition p) {
    switch (p) { case CombatPosition::Standing: return "standing"; case CombatPosition::Clinch: return "clinch";
    case CombatPosition::Ground: return "ground"; }
    return "unknown";
}
const char* toString(GroundPosition p) {
    switch (p) {
    case GroundPosition::None: return "none"; case GroundPosition::FullGuard: return "full_guard";
    case GroundPosition::HalfGuard: return "half_guard"; case GroundPosition::SideControl: return "side_control";
    case GroundPosition::Mount: return "mount"; case GroundPosition::BackControl: return "back_control";
    }
    return "unknown";
}
const char* toString(SubmissionKind k) {
    switch (k) { case SubmissionKind::None: return "none"; case SubmissionKind::Choke: return "choke";
    case SubmissionKind::Armbar: return "armbar"; }
    return "unknown";
}

std::uint32_t legalGrappleMask(const AdvancedState& s, int side, float distance) {
    std::uint32_t m = bit(GrappleAction::None);
    if (side < 0 || side > 1) return m;
    if (s.submission.active()) {
        if (s.submission.attacker == side) m |= bit(actionOf(s.submission.kind));
        else m |= bit(GrappleAction::DefendSubmission);
        return m;
    }
    switch (s.position) {
    case CombatPosition::Standing:
        m |= bit(GrappleAction::DefendTakedown) | bit(GrappleAction::Disengage);
        if (distance <= adv::kClinchEntryRange) m |= bit(GrappleAction::ClinchEnter);
        if (distance <= adv::kTakedownRange) m |= bit(GrappleAction::Takedown);
        break;
    case CombatPosition::Clinch:
        m |= bit(GrappleAction::Control) | bit(GrappleAction::Disengage) | bit(GrappleAction::Takedown) |
             bit(GrappleAction::DefendTakedown);
        break;
    case CombatPosition::Ground: {
        const bool top = s.top == side;
        const GroundPosition p = s.ground;
        if (top) {
            m |= bit(GrappleAction::Control) | bit(GrappleAction::GroundStrike);
            if (guardPosition(p)) m |= bit(GrappleAction::StandUp);
            if (s.submissionLockout[side] <= 0) {
                if (p == GroundPosition::BackControl || p == GroundPosition::Mount) m |= bit(GrappleAction::Choke);
                if (p == GroundPosition::Mount || p == GroundPosition::SideControl) m |= bit(GrappleAction::Armbar);
            }
        } else {
            if (escapeTarget(p) != GroundPosition::None) m |= bit(GrappleAction::Escape);
            if (guardPosition(p)) m |= bit(GrappleAction::Sweep) | bit(GrappleAction::StandUp);
            if (p == GroundPosition::FullGuard) {
                m |= bit(GrappleAction::GroundStrike);
                if (s.submissionLockout[side] <= 0) m |= bit(GrappleAction::Choke) | bit(GrappleAction::Armbar);
            }
        }
        break;
    }
    }
    return m;
}

float Match::grappleScore(int side) const {
    const Fighter& f = *fighters_[side];
    return static_cast<float>(std::clamp(f.profile().stats.grappling, 0, 100)) / 80.0f * staminaFactor(f);
}
float Match::cageDistance(int side) const {
    const float x = fighters_[side]->getX();
    return std::min(x - kArenaLeft, kArenaRight - x);
}
bool Match::backToCage(int side) const {
    const Fighter& f = *fighters_[side];
    const float behind = f.getFacing() > 0 ? f.getX() - kArenaLeft : kArenaRight - f.getX();
    return behind < (adv_.position == CombatPosition::Ground ? adv::kGroundCageNear : adv::kCageNear);
}
void Match::advEvent(MatchEvent::Type type, int side, const std::string& text, float magnitude) {
    const float x = (fighters_[0]->getX() + fighters_[1]->getX()) * .5f;
    push({type, side, text, x, kFloorY - kFighterHeight - 20, magnitude, AttackType::Jab, false});
}

// ------------------------------------------------------------------------------------------ intents
void Match::advancedIntents(std::array<FighterCommand, 2>& cmds, float dt, bool first) {
    const float distance = std::abs(fighters_[0]->getX() - fighters_[1]->getX());
    const std::array<std::uint32_t, 2> masks{legalGrappleMask(adv_, 0, distance), legalGrappleMask(adv_, 1, distance)};
    std::array<float, 2> bonus{1.0f, 1.0f};
    for (int i = 0; i < 2; ++i) {
        FighterCommand& c = cmds[i];
        Fighter& f = *fighters_[i];
        if (advAi_[i]) advAi_[i]->decide(i, f, *fighters_[1 - i], adv_, distance, dt, c);
        if (static_cast<int>(c.grapple) < 0 || c.grapple >= GrappleAction::Count) c.grapple = GrappleAction::None;
        // The legacy grappling keys become real grappling actions under the advanced rules.
        if (c.hasAttack && c.attack == AttackType::Takedown) {
            c.hasAttack = false;
            if (c.grapple == GrappleAction::None) c.grapple = GrappleAction::Takedown;
        }
        if (c.hasAttack && c.attack == AttackType::Clinch && adv_.position == CombatPosition::Standing) {
            c.hasAttack = false;
            if (c.grapple == GrappleAction::None) c.grapple = GrappleAction::ClinchEnter;
        }
        if (c.special) {
            if (adv_.position == CombatPosition::Ground) c.special = false;
            else if (f.specialAttack().kind != SpecialKind::Strikes) {
                // A grappling special becomes a takedown attempt with a bonus (pays cost and cooldown).
                c.special = false;
                SpecialKind kind{};
                if (isLegal(masks[i], GrappleAction::Takedown) && !adv_.attempt[i].active() &&
                    adv_.recovery[i] <= 0 && f.consumeSpecial(kind)) {
                    c.grapple = GrappleAction::Takedown;
                    bonus[i] = 1.3f;
                    stats_[i].recordSpecial();
                    push({MatchEvent::Type::Special, i, f.profile().specialName, f.getX(),
                          kFloorY - kFighterHeight - 40, 0, AttackType::Special, false});
                }
            } else if (adv_.position == CombatPosition::Clinch) c.special = false;
        }
        if (adv_.position != CombatPosition::Standing) {
            clinchDrive_[i] = adv_.position == CombatPosition::Clinch && std::isfinite(c.moveDir)
                                  ? std::clamp(c.moveDir, -1.0f, 1.0f) : 0.0f;
            c.moveDir = 0; c.fastStep = c.slip = c.duck = false;
            if (first && (c.switchStance || c.feint)) {
                ++stats_[i].grappling().rejectedActions;
                advEvent(MatchEvent::Type::ActionRejected, i, "");
            }
            c.switchStance = c.feint = false;
        }
        if (adv_.position == CombatPosition::Clinch && c.hasAttack) {
            const float own = i == 0 ? adv_.clinchControl : -adv_.clinchControl;
            const bool allowed = c.attack == AttackType::Hook || c.attack == AttackType::Uppercut ||
                                 c.attack == AttackType::BodyPunch || (c.attack == AttackType::Clinch && own >= -0.3f);
            if (!allowed) {
                c.hasAttack = false;
                if (first) { ++stats_[i].grappling().rejectedActions; advEvent(MatchEvent::Type::ActionRejected, i, ""); }
            }
        }
        if (adv_.position == CombatPosition::Ground) c.hasAttack = false;
        if (adv_.position == CombatPosition::Standing) {
            if (c.switchStance && first) {
                if (f.switchStance()) {
                    ++stats_[i].grappling().stanceSwitches; ++stats_[i].roundGrapplingMut().stanceSwitches;
                    advEvent(MatchEvent::Type::StanceSwitch, i, toString(f.stance()));
                } else ++stats_[i].grappling().rejectedActions;
            }
            if (c.feint && first) {
                if (f.feint(c.attack)) {
                    ++stats_[i].grappling().feints; ++stats_[i].roundGrapplingMut().feints;
                } else ++stats_[i].grappling().rejectedActions;
                c.hasAttack = false;     // the step's intent was a feint, never a real strike as well
            }
        }
        if (adv_.attempt[i].active()) {  // committed to a shot / entry / sweep / ground strike
            c.moveDir = 0; c.fastStep = c.hasAttack = c.special = c.slip = c.duck = false;
        }
        adv_.guardHeld[i] = c.guard;
        GrappleAction g = c.grapple;
        if (g != GrappleAction::None && !isLegal(masks[i], g)) {
            if (first) {
                ++stats_[i].grappling().rejectedActions;
                advEvent(MatchEvent::Type::ActionRejected, i, toString(g));
            }
            g = GrappleAction::None;
        }
        adv_.held[i] = g;
    }
    // Timed attempts of both sides start from the same pre-action state.
    for (int i = 0; i < 2; ++i) {
        const GrappleAction g = adv_.held[i];
        if (!timed(g) || adv_.attempt[i].active() || adv_.recovery[i] > 0) continue;
        Fighter& f = *fighters_[i];
        if (f.isDown() || f.getState() == FighterState::HitStun || f.getState() == FighterState::Victory) continue;
        if (g == GrappleAction::GroundStrike && adv_.submission.active()) continue;
        const float cost = g == GrappleAction::Takedown ? adv::kTakedownStamina : g == GrappleAction::Sweep ? 4.0f : 3.0f;
        if (f.getStamina() < cost) { if (first) ++stats_[i].grappling().rejectedActions; continue; }
        f.spendStamina(cost);
        f.interruptAttack();
        GrappleAttempt a;
        a.action = g; a.bonus = bonus[i];
        a.duration = g == GrappleAction::ClinchEnter ? adv::kClinchEntrySeconds
                   : g == GrappleAction::Takedown ? (adv_.position == CombatPosition::Clinch ? adv::kTakedownFromClinchSeconds
                                                                                          : adv::kTakedownSeconds)
                   : g == GrappleAction::Sweep ? adv::kSweepSeconds : adv::kGroundStrikeSeconds;
        adv_.attempt[i] = a;
        attemptGround_[i] = adv_.ground;
        auto& gs = stats_[i].grappling(); auto& rs = stats_[i].roundGrapplingMut();
        switch (g) {
        case GrappleAction::ClinchEnter: ++gs.clinchAttempts; ++rs.clinchAttempts;
            advEvent(MatchEvent::Type::ClinchAttempt, i, ""); break;
        case GrappleAction::Takedown: ++gs.takedownAttempts; ++rs.takedownAttempts;
            advEvent(MatchEvent::Type::TakedownAttempt, i, "SHOOT"); break;
        case GrappleAction::Sweep: ++gs.sweepAttempts; ++rs.sweepAttempts; break;
        case GrappleAction::GroundStrike: ++gs.groundStrikesAttempted; ++rs.groundStrikesAttempted;
            stats_[i].recordAttempt(); break;
        default: break;
        }
    }
}

// ------------------------------------------------------------------------------------------ transitions
void Match::advancedToStanding(float gap, bool keepCentre) {
    const bool zeroLeft = fighters_[0]->getX() <= fighters_[1]->getX();
    float mid = keepCentre ? (fighters_[0]->getX() + fighters_[1]->getX()) * .5f : (kArenaLeft + kArenaRight) * .5f;
    mid = std::clamp(mid, kArenaLeft + gap * .5f, kArenaRight - gap * .5f);
    const float left = mid - gap * .5f, right = mid + gap * .5f;
    fighters_[0]->setX(zeroLeft ? left : right);
    fighters_[1]->setX(zeroLeft ? right : left);
    for (auto& f : fighters_) { f->interruptAttack(); f->guard(false); }
    const auto intents = adv_.held;  // this step's intents stay readable for the rest of the step
    adv_.reset();
    adv_.held = intents;
}
void Match::advancedEnterClinch(int controller) {
    adv_.position = CombatPosition::Clinch;
    adv_.clinchControl = controller < 0 ? 0.0f : controller == 0 ? 0.3f : -0.3f;
    adv_.ground = GroundPosition::None; adv_.top = -1;
    adv_.progress = {0, 0}; adv_.progressAction = {GrappleAction::None, GrappleAction::None};
    adv_.attempt = {}; adv_.submission = {}; adv_.quiet = 0;
    for (auto& f : fighters_) f->interruptAttack();
}
void Match::advancedEnterGround(int top, GroundPosition position) {
    const auto lockout = adv_.submissionLockout;   // survives a reversal (the escape just happened)
    adv_.position = CombatPosition::Ground;
    adv_.submissionLockout = lockout;
    adv_.ground = position; adv_.top = top; adv_.clinchControl = 0;
    adv_.progress = {0, 0}; adv_.progressAction = {GrappleAction::None, GrappleAction::None};
    adv_.attempt = {}; adv_.submission = {}; adv_.quiet = 0;
    adv_.unanswered = {0, 0}; adv_.unansweredTimer = {0, 0};
    for (auto& f : fighters_) { f->interruptAttack(); f->guard(false); }
}

// ------------------------------------------------------------------------------------------ timed attempts
void Match::advancedResolveAttempts() {
    std::array<bool, 2> due{false, false};
    for (int i = 0; i < 2; ++i) {
        GrappleAttempt& a = adv_.attempt[i];
        if (!a.active()) continue;
        Fighter& f = *fighters_[i];
        const bool interrupted = f.isDown() || f.getState() == FighterState::HitStun;
        const bool stale = (a.action == GrappleAction::Sweep || a.action == GrappleAction::GroundStrike) &&
                           (adv_.position != CombatPosition::Ground || adv_.ground != attemptGround_[i]);
        if (stale) { a = {}; continue; }
        if (interrupted && a.action != GrappleAction::GroundStrike) {
            // Stuffed by a strike during the shot / entry / sweep.
            if (a.action == GrappleAction::Takedown) {
                ++stats_[1 - i].grappling().takedownsDefended; ++stats_[1 - i].roundGrapplingMut().takedownsDefended;
                advEvent(MatchEvent::Type::TakedownDefended, 1 - i, "STUFFED");
            } else if (a.action == GrappleAction::ClinchEnter) advEvent(MatchEvent::Type::ClinchDefended, 1 - i, "");
            else advEvent(MatchEvent::Type::SweepDefended, 1 - i, "");
            a = {};
            continue;
        }
        due[i] = a.elapsed >= a.duration - 1e-6f;
    }
    if (!due[0] && !due[1]) return;
    // One shared roll per resolving substep: reflected identical situations resolve identically.
    const float u = std::uniform_real_distribution<float>(0.0f, 1.0f)(advRng_);
    const float roll = adv::kRollBase + adv::kRollSpan * u;
    auto standingType = [](GrappleAction g) { return g == GrappleAction::Takedown || g == GrappleAction::ClinchEnter; };
    if (due[0] && due[1] && standingType(adv_.attempt[0].action) && standingType(adv_.attempt[1].action) &&
        adv_.position != CombatPosition::Ground) {
        advancedEnterClinch(-1);
        advEvent(MatchEvent::Type::Scramble, 0, "SCRAMBLE");
        return;
    }
    // Standing-type attempts first, then sweeps, then ground strikes (fixed order, not by side).
    for (const GrappleAction kind : {GrappleAction::ClinchEnter, GrappleAction::Takedown, GrappleAction::Sweep,
                                     GrappleAction::GroundStrike}) {
        for (int i = 0; i < 2; ++i) {
            if (!due[i] || adv_.attempt[i].action != kind) continue;
            const GrappleAttempt a = adv_.attempt[i];
            adv_.attempt[i] = {};
            due[i] = false;
            Fighter& at = *fighters_[i];
            Fighter& df = *fighters_[1 - i];
            const int d = 1 - i;
            const float distance = std::abs(at.getX() - df.getX());
            auto& gs = stats_[i].grappling(); auto& rs = stats_[i].roundGrapplingMut();
            auto& gd = stats_[d].grappling(); auto& rd = stats_[d].roundGrapplingMut();
            if (kind == GrappleAction::ClinchEnter) {
                if (adv_.position != CombatPosition::Standing) continue;
                const float att = grappleScore(i) * (backToCage(d) ? 1.1f : 1.0f);
                const float def = grappleScore(d) * (adv_.held[d] == GrappleAction::Disengage ? 1.6f : 1.0f) *
                                  (df.isDodging() ? 2.0f : 1.0f) * (attackingNow(df) ? 0.7f : 1.0f);
                if (!df.isDown() && distance <= adv::kClinchEntryRange + 20 && att * roll > def * 0.85f) {
                    ++gs.clinchEntries; ++rs.clinchEntries;
                    advancedEnterClinch(i);
                    advEvent(MatchEvent::Type::ClinchEntered, i, "CLINCH");
                    return;
                }
                adv_.recovery[i] = adv::kClinchFailRecovery;
                at.applyGrappleRecovery(adv::kClinchFailRecovery);
                advEvent(MatchEvent::Type::ClinchDefended, d, "");
            } else if (kind == GrappleAction::Takedown) {
                const bool fromClinch = adv_.position == CombatPosition::Clinch;
                if (adv_.position == CombatPosition::Ground) continue;
                const float own = i == 0 ? adv_.clinchControl : -adv_.clinchControl;
                const bool sprawl = adv_.held[d] == GrappleAction::DefendTakedown;
                if (sprawl) { ++gd.takedownDefenseAttempts; ++rd.takedownDefenseAttempts; }
                const float att = grappleScore(i) * a.bonus * (fromClinch ? (1 + 0.6f * std::max(0.0f, own)) * 1.15f : 1.0f);
                const float def = grappleScore(d) * (sprawl ? adv::kSprawlBonus : 1.0f) *
                                  (attackingNow(df) ? 0.6f : 1.0f) * (backToCage(d) ? adv::kWallSupportBonus : 1.0f) *
                                  (df.isDown() ? 0.3f : 1.0f);
                const bool inRange = fromClinch || distance <= adv::kTakedownRange + 20;
                if (inRange && att * roll > def) {
                    ++gs.takedownsLanded; ++rs.takedownsLanded;
                    const bool strong = att * roll >= def * adv::kStrongTakedownMargin;
                    advancedEnterGround(i, strong ? GroundPosition::HalfGuard : GroundPosition::FullGuard);
                    df.spendStamina(8);
                    advEvent(MatchEvent::Type::TakedownLanded, i, "TAKEDOWN");
                    return;
                }
                ++gd.takedownsDefended; ++rd.takedownsDefended;
                at.spendStamina(adv::kTakedownFailStamina);
                if (fromClinch) {
                    adv_.clinchControl = std::clamp(adv_.clinchControl + (i == 0 ? -0.3f : 0.3f), -1.0f, 1.0f);
                    adv_.recovery[i] = adv::kTakedownFailRecovery;
                } else {
                    adv_.recovery[i] = adv::kTakedownFailRecovery;
                    at.applyGrappleRecovery(adv::kTakedownFailRecovery);
                }
                advEvent(MatchEvent::Type::TakedownDefended, d, sprawl ? "SPRAWL" : "STUFFED");
            } else if (kind == GrappleAction::Sweep) {
                if (adv_.position != CombatPosition::Ground || adv_.top != d || !guardPosition(adv_.ground)) continue;
                const float att = grappleScore(i) * (adv_.ground == GroundPosition::FullGuard ? 1.0f : 0.85f);
                const float def = grappleScore(d) * (adv_.held[d] == GrappleAction::Control ? 1.2f : 1.0f) *
                                  (adv_.attempt[d].action == GrappleAction::GroundStrike ? 0.7f : 1.0f);
                if (att * roll > def * 1.05f) {
                    ++gs.sweeps; ++rs.sweeps;
                    advancedEnterGround(i, GroundPosition::FullGuard);
                    advEvent(MatchEvent::Type::Sweep, i, "SWEEP");
                    return;
                }
                at.spendStamina(adv::kSweepFailStamina);
                adv_.progressAction[d] = GrappleAction::Control;
                adv_.progress[d] = std::min(0.99f, adv_.progress[d] + adv::kSweepFailTopProgress);
                advEvent(MatchEvent::Type::SweepDefended, d, "");
            } else {  // ground strike
                if (adv_.position != CombatPosition::Ground || adv_.ground != attemptGround_[i] || adv_.submission.active())
                    continue;
                const bool top = adv_.top == i;
                float damage = groundStrikeBase(adv_.ground, top) * at.powerFactor() * at.staminaDamageFactor() *
                               df.defenseFactor();
                const bool blocked = adv_.guardHeld[d];
                if (blocked) damage *= adv::kGroundStrikeGuardFactor;
                const float before = df.getHealth();
                df.takeDamage(damage, Target::Head, 0.0f);
                const float dealt = before - df.getHealth();
                if (blocked) {
                    stats_[i].recordBlockedDamage(dealt);
                    advEvent(MatchEvent::Type::GroundStrikeBlocked, i, "", dealt);
                } else {
                    stats_[i].recordLanded(Target::Head, dealt);
                    ++gs.groundStrikesLanded; ++rs.groundStrikesLanded;
                    if (top) { ++adv_.unanswered[d]; adv_.unansweredTimer[d] = adv::kGroundTkoWindow; }
                    advEvent(MatchEvent::Type::GroundStrike, i, "", dealt);
                }
                gs.groundStrikeDamage += dealt; rs.groundStrikeDamage += dealt;
                adv_.quiet = 0;
            }
        }
    }
}

// ------------------------------------------------------------------------------------------ held actions
void Match::advancedHeld(float dt) {
    const auto h = adv_.held;
    for (int i = 0; i < 2; ++i) {
        Fighter& f = *fighters_[i];
        if (h[i] == GrappleAction::Control) f.spendStamina(adv::kControlStaminaPerSecond * dt);
        else if (h[i] == GrappleAction::Disengage || h[i] == GrappleAction::Escape || h[i] == GrappleAction::StandUp ||
                 h[i] == GrappleAction::DefendTakedown || h[i] == GrappleAction::DefendSubmission)
            f.spendStamina(adv::kHeldStaminaPerSecond * dt);
    }
    auto track = [&](int i, GrappleAction action) {
        if (adv_.progressAction[i] != action) {
            adv_.progressAction[i] = action; adv_.progress[i] = 0;
            auto& g = stats_[i].grappling(); auto& r = stats_[i].roundGrapplingMut();
            if (action == GrappleAction::Control && adv_.position == CombatPosition::Ground) { ++g.advanceAttempts; ++r.advanceAttempts; }
            if (action == GrappleAction::Escape) { ++g.escapeAttempts; ++r.escapeAttempts; }
            if (action == GrappleAction::StandUp) { ++g.standUpAttempts; ++r.standUpAttempts; }
        }
    };
    if (adv_.position == CombatPosition::Clinch) {
        if (fighters_[0]->isDown() || fighters_[1]->isDown()) { advancedToStanding(adv::kSeparationGap, true); return; }
        std::array<float, 2> r{};
        for (int i = 0; i < 2; ++i) r[i] = grappleScore(i) * (backToCage(1 - i) ? 1.3f : 1.0f);
        const float delta = adv::kClinchControlRate * dt *
                            ((h[0] == GrappleAction::Control ? r[0] : 0.0f) - (h[1] == GrappleAction::Control ? r[1] : 0.0f));
        adv_.clinchControl = std::clamp(adv_.clinchControl + delta, -1.0f, 1.0f);
        std::array<bool, 2> broke{false, false};
        for (int i = 0; i < 2; ++i) {
            if (h[i] != GrappleAction::Disengage) { if (adv_.progressAction[i] == GrappleAction::Disengage) track(i, GrappleAction::None); continue; }
            track(i, GrappleAction::Disengage);
            const float own = i == 0 ? adv_.clinchControl : -adv_.clinchControl;
            const float resist = h[1 - i] == GrappleAction::Control ? adv::kControlResist * grappleScore(1 - i) : adv::kPassiveResist;
            const float rate = adv::kDisengageRate * (1 + 0.6f * std::max(0.0f, own)) * staminaFactor(*fighters_[i]) - resist;
            adv_.progress[i] = std::max(0.0f, adv_.progress[i] + rate * dt);
            broke[i] = adv_.progress[i] >= 1.0f;
        }
        if (broke[0] || broke[1]) {
            for (int i = 0; i < 2; ++i) if (broke[i]) { ++stats_[i].grappling().clinchBreaks; ++stats_[i].roundGrapplingMut().clinchBreaks; }
            const int who = broke[0] && broke[1] ? -1 : broke[0] ? 0 : 1;
            advancedToStanding(adv::kSeparationGap, true);
            advEvent(MatchEvent::Type::ClinchBroken, who < 0 ? 0 : who, "BREAK");
        }
        return;
    }
    if (adv_.position != CombatPosition::Ground || adv_.submission.active()) return;
    const int t = adv_.top, b = 1 - adv_.top;
    const GroundPosition p = adv_.ground;
    // top
    GrappleAction topAction = GrappleAction::None;
    if (h[t] == GrappleAction::Control && advanceTarget(p) != GroundPosition::None) topAction = GrappleAction::Control;
    else if (h[t] == GrappleAction::StandUp && guardPosition(p)) topAction = GrappleAction::StandUp;
    track(t, topAction);
    GrappleAction bottomAction = GrappleAction::None;
    if (h[b] == GrappleAction::Escape && escapeTarget(p) != GroundPosition::None) bottomAction = GrappleAction::Escape;
    else if (h[b] == GrappleAction::StandUp && guardPosition(p)) bottomAction = GrappleAction::StandUp;
    track(b, bottomAction);
    if (bottomAction != GrappleAction::None || adv_.attempt[b].action == GrappleAction::Sweep || adv_.guardHeld[b])
        adv_.unanswered[b] = 0;   // the bottom fighter is answering
    const float topControlResist = h[t] == GrappleAction::Control ? adv::kControlResist * grappleScore(t) : adv::kPassiveResist;
    if (topAction == GrappleAction::Control) {
        const float resist = h[b] == GrappleAction::Escape ? adv::kControlResist * grappleScore(b) : adv::kPassiveResist;
        adv_.progress[t] = std::max(0.0f, adv_.progress[t] + (adv::kAdvanceRate * grappleScore(t) - resist) * dt);
    } else if (topAction == GrappleAction::StandUp) {
        adv_.progress[t] = std::max(0.0f, adv_.progress[t] + (adv::kTopStandRate * staminaFactor(*fighters_[t]) - adv::kPassiveResist) * dt);
    }
    if (bottomAction == GrappleAction::Escape) {
        adv_.progress[b] = std::max(0.0f, adv_.progress[b] + (adv::kEscapeRate * grappleScore(b) - topControlResist) * dt);
    } else if (bottomAction == GrappleAction::StandUp) {
        const float wall = cageDistance(b) < adv::kGroundCageNear ? adv::kWallWalkBonus : 1.0f;
        adv_.progress[b] = std::max(0.0f, adv_.progress[b] + (adv::kBottomStandRate * grappleScore(b) * wall - topControlResist) * dt);
    }
    const bool topDone = topAction != GrappleAction::None && adv_.progress[t] >= 1.0f;
    const bool bottomDone = bottomAction != GrappleAction::None && adv_.progress[b] >= 1.0f;
    if (topDone && bottomDone) {      // simultaneous completion: nobody gets it
        adv_.progress = {0, 0};
        advEvent(MatchEvent::Type::Scramble, t, "SCRAMBLE");
        return;
    }
    auto& gt = stats_[t].grappling(); auto& rt = stats_[t].roundGrapplingMut();
    auto& gb = stats_[b].grappling(); auto& rb = stats_[b].roundGrapplingMut();
    if (topDone) {
        if (topAction == GrappleAction::Control) {
            adv_.ground = advanceTarget(p); adv_.progress = {0, 0};
            adv_.progressAction = {GrappleAction::None, GrappleAction::None};
            ++gt.advances; ++rt.advances; adv_.quiet = 0;
            advEvent(MatchEvent::Type::PositionAdvanced, t, toString(adv_.ground));
        } else {
            ++gt.standUps; ++rt.standUps;
            advancedToStanding(adv::kSeparationGap, true);
            advEvent(MatchEvent::Type::StandUp, t, "STAND UP");
        }
    } else if (bottomDone) {
        if (bottomAction == GrappleAction::Escape) {
            adv_.ground = escapeTarget(p); adv_.progress = {0, 0};
            adv_.progressAction = {GrappleAction::None, GrappleAction::None};
            ++gb.escapes; ++rb.escapes; adv_.quiet = 0;
            advEvent(MatchEvent::Type::Escape, b, toString(adv_.ground));
        } else {
            ++gb.standUps; ++rb.standUps;
            advancedToStanding(adv::kSeparationGap, true);
            advEvent(MatchEvent::Type::StandUp, b, "STAND UP");
        }
    }
}

// ------------------------------------------------------------------------------------------ submissions
void Match::advancedSubmission(float dt) {
    if (adv_.position != CombatPosition::Ground) { adv_.submission = {}; return; }
    SubmissionState& s = adv_.submission;
    if (!s.active()) {
        for (int i = 0; i < 2; ++i) {
            const GrappleAction g = adv_.held[i];
            if (!submissionAction(g) || adv_.attempt[i].active() || adv_.submissionLockout[i] > 0 ||
                fighters_[i]->getStamina() < adv::kSubmissionMinStamina) continue;
            fighters_[i]->spendStamina(adv::kSubmissionStartStamina);
            s.kind = kindOf(g); s.attacker = i; s.progress = 0; s.elapsed = 0;
            adv_.progress = {0, 0}; adv_.progressAction = {GrappleAction::None, GrappleAction::None};
            adv_.attempt[1 - i] = {};
            adv_.quiet = 0;
            ++stats_[i].grappling().submissionAttempts; ++stats_[i].roundGrapplingMut().submissionAttempts;
            advEvent(MatchEvent::Type::SubmissionAttempt, i, toString(s.kind));
            return;   // legality guarantees at most one side can start (top and bottom subs never overlap)
        }
        return;
    }
    const int a = s.attacker, d = 1 - a;
    Fighter& at = *fighters_[a];
    Fighter& df = *fighters_[d];
    if (adv_.held[a] != actionOf(s.kind) || at.getStamina() <= 0) {
        advEvent(MatchEvent::Type::SubmissionAbandoned, a, toString(s.kind));
        adv_.submissionLockout[a] = adv::kSubmissionRetryLockout;
        s = {};
        return;
    }
    const bool attackerTop = adv_.top == a;
    const float hp = 1 + 0.6f * (1 - df.getHealth() / 100.0f);
    const float att = adv::kSubmissionRate * grappleScore(a) * submissionPositionFactor(s.kind, adv_.ground, attackerTop) * hp;
    const bool defending = adv_.held[d] == GrappleAction::DefendSubmission;
    const float def = defending ? adv::kSubmissionDefendRate * grappleScore(d) : adv::kSubmissionPassiveResist;
    at.spendStamina(adv::kSubmissionStaminaPerSecond * dt);
    if (defending) df.spendStamina(adv::kSubmissionDefendStaminaPerSecond * dt);
    s.progress = std::max(0.0f, s.progress + (att - def) * dt);
    s.elapsed += dt;
    auto& ga = stats_[a].grappling(); auto& ra = stats_[a].roundGrapplingMut();
    ga.maxSubmissionProgress = std::max(ga.maxSubmissionProgress, std::min(1.0f, s.progress));
    ra.maxSubmissionProgress = std::max(ra.maxSubmissionProgress, std::min(1.0f, s.progress));
    if (s.progress >= 1.0f) {
        ++ga.submissionFinishes; ++ra.submissionFinishes;
        s.progress = 1.0f;
        endFight(a, FinishMethod::Submission);
        return;
    }
    if (s.elapsed > adv::kSubmissionEscapeAfter && s.progress <= 0.0f) {
        ++stats_[d].grappling().submissionEscapes; ++stats_[d].roundGrapplingMut().submissionEscapes;
        const bool reversal = attackerTop && (adv_.ground == GroundPosition::Mount || adv_.ground == GroundPosition::SideControl ||
                                              adv_.ground == GroundPosition::BackControl);
        s = {};
        adv_.submissionLockout[a] = adv::kSubmissionRetryLockout;
        adv_.quiet = 0;
        if (reversal) {
            advancedEnterGround(d, GroundPosition::HalfGuard);
            ++stats_[d].grappling().reversals; ++stats_[d].roundGrapplingMut().reversals;
            advEvent(MatchEvent::Type::SubmissionEscaped, d, "REVERSAL");
        } else advEvent(MatchEvent::Type::SubmissionEscaped, d, "ESCAPE");
    }
}

// ------------------------------------------------------------------------------------------ placement, stats
void Match::advancedPlacement(float dt) {
    if (adv_.position == CombatPosition::Standing) return;
    const bool zeroLeft = fighters_[0]->getX() <= fighters_[1]->getX();
    float mid = (fighters_[0]->getX() + fighters_[1]->getX()) * .5f;
    if (adv_.position == CombatPosition::Clinch) {
        const int controller = adv_.clinchControl > 0.3f ? 0 : adv_.clinchControl < -0.3f ? 1 : -1;
        if (controller >= 0) mid += clinchDrive_[controller] * adv::kClinchDriveSpeed * dt;
    }
    const float half = adv::kClinchGap * .5f;
    mid = std::clamp(mid, kArenaLeft + half, kArenaRight - half);
    fighters_[0]->setX(zeroLeft ? mid - half : mid + half);
    fighters_[1]->setX(zeroLeft ? mid + half : mid - half);
}
void Match::advancedStats(float dt) {
    for (int i = 0; i < 2; ++i) {
        auto& g = stats_[i].grappling(); auto& r = stats_[i].roundGrapplingMut();
        if (adv_.position == CombatPosition::Clinch) {
            const float own = i == 0 ? adv_.clinchControl : -adv_.clinchControl;
            if (own > 0.3f) { g.clinchControlSeconds += dt; r.clinchControlSeconds += dt; }
        }
        if (adv_.position == CombatPosition::Ground) {
            const auto idx = static_cast<std::size_t>(adv_.ground);
            if (adv_.top == i) { g.groundTopSeconds += dt; r.groundTopSeconds += dt; g.topSeconds[idx] += dt; r.topSeconds[idx] += dt; }
            else { g.groundBottomSeconds += dt; r.groundBottomSeconds += dt; g.bottomSeconds[idx] += dt; r.bottomSeconds[idx] += dt; }
        } else if (backToCage(i) && std::abs(fighters_[0]->getX() - fighters_[1]->getX()) < 160.0f) {
            g.cagePinnedSeconds += dt; r.cagePinnedSeconds += dt;
        }
    }
}

// ------------------------------------------------------------------------------------------ per substep
void Match::advancedUpdate(float dt) {
    for (int i = 0; i < 2; ++i) {
        adv_.recovery[i] = std::max(0.0f, adv_.recovery[i] - dt);
        adv_.submissionLockout[i] = std::max(0.0f, adv_.submissionLockout[i] - dt);
        if (adv_.unansweredTimer[i] > 0) {
            adv_.unansweredTimer[i] = std::max(0.0f, adv_.unansweredTimer[i] - dt);
            if (adv_.unansweredTimer[i] == 0) adv_.unanswered[i] = 0;
        }
        if (adv_.attempt[i].active()) adv_.attempt[i].elapsed += dt;
        if (fighters_[i]->popFeintRevealed()) advEvent(MatchEvent::Type::FeintRevealed, i, "FEINT");
    }
    if (adv_.position != CombatPosition::Standing) adv_.quiet += dt;
    advancedResolveAttempts();
    if (isOver()) return;
    advancedSubmission(dt);
    if (isOver()) return;
    advancedHeld(dt);
    if (adv_.position == CombatPosition::Ground && adv_.top >= 0) {
        const int b = 1 - adv_.top;
        if (adv_.unanswered[b] >= adv::kGroundTkoStrikes && fighters_[b]->getHealth() < adv::kGroundTkoHealth &&
            !fighters_[b]->isKnockedOut()) {
            endFight(adv_.top, FinishMethod::TKO);
            return;
        }
    }
    const float limit = adv_.position == CombatPosition::Clinch ? adv::kClinchStalemate
                      : adv_.position == CombatPosition::Ground ? adv::kGroundStalemate : 0.0f;
    if (limit > 0 && adv_.quiet > limit) {
        advancedToStanding(adv::kSeparationGap, false);
        advEvent(MatchEvent::Type::RefereeBreak, 0, "REFEREE BREAK");
    }
    advancedPlacement(dt);
    advancedStats(dt);
}
