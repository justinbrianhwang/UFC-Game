#include "SimpleControls.h"
#include <algorithm>
#include <cmath>

FighterCommand SimpleControls::translate(const PadState& pad, int facing, float dt) {
    if (std::isfinite(dt) && dt > 0) {
        chainTimer_ = std::max(0.0f, chainTimer_ - dt);
        pendingTimer_ = std::max(0.0f, pendingTimer_ - dt);
    }
    if (chainTimer_ <= 0 && pendingTimer_ <= 0) chainStep_ = 0;

    FighterCommand cmd;
    const int horizontal = (pad.right ? 1 : 0) - (pad.left ? 1 : 0);
    const bool forward = horizontal != 0 && horizontal == facing;
    const bool back = horizontal != 0 && horizontal == -facing;
    const bool action = pad.special || pad.grapple || pad.kick || pad.punch;
    cmd.moveDir = static_cast<float>(horizontal);
    cmd.fastStep = pad.dash;
    cmd.guard = pad.guard;
    cmd.slip = pad.upPressed && !action;
    cmd.duck = pad.downPressed && !action;
    if (!action) return cmd;

    if (pad.special) {
        cmd.special = true;
    } else {
        cmd.hasAttack = true;
        if (pad.grapple) {
            cmd.attack = pad.down ? AttackType::Clinch :
                pad.up ? AttackType::Takedown : back ? AttackType::Clinch : AttackType::Takedown;
        } else if (pad.kick) {
            cmd.attack = pad.up ? AttackType::HighKick :
                pad.down ? AttackType::LowKick : AttackType::MiddleKick;
        } else if (pad.up) cmd.attack = AttackType::Uppercut;
        else if (pad.down) cmd.attack = AttackType::BodyPunch;
        else if (forward) cmd.attack = AttackType::Cross;
        else if (back) cmd.attack = AttackType::Hook;
        else {
            constexpr AttackType chain[]{AttackType::Jab, AttackType::Cross, AttackType::Hook};
            cmd.attack = chain[chainStep_];
            pendingAttack_ = cmd.attack;
            pendingTimer_ = kPendingWindow;
            return cmd;
        }
    }
    reset();
    return cmd;
}

void SimpleControls::reset() {
    chainStep_ = 0;
    chainTimer_ = 0.0f;
    pendingTimer_ = 0.0f;
    pendingAttack_ = AttackType::Jab;
}

void SimpleControls::onAttackStarted(AttackType started) {
    if (pendingTimer_ > 0 && started == pendingAttack_) {
        chainStep_ = (chainStep_ + 1) % 3;
        chainTimer_ = kChainWindow;
        pendingTimer_ = 0;
    } else reset();
}

// ---------------------------------------------------------------- advanced ruleset
AdvancedControlContext AdvancedControlContext::from(const AdvancedState& s, int side) {
    AdvancedControlContext c;
    c.position = s.position;
    c.top = s.top == side;
    c.ground = s.ground;
    c.ownSubmission = s.submission.active() && s.submission.attacker == side;
    c.ownKind = c.ownSubmission ? s.submission.kind : SubmissionKind::None;
    c.opponentSubmission = s.submission.active() && s.submission.attacker != side;
    return c;
}

FighterCommand SimpleControls::translateAdvanced(const PadState& pad, int facing, float dt, const AdvancedControlContext& ctx) {
    FighterCommand cmd = translate(pad, facing, dt);
    advancedOverlay(pad, facing, ctx, cmd);
    return cmd;
}

void SimpleControls::advancedOverlay(const PadState& pad, int facing, const AdvancedControlContext& ctx, FighterCommand& cmd) {
    const int horizontal = (pad.right ? 1 : 0) - (pad.left ? 1 : 0);
    const bool forward = horizontal != 0 && horizontal == facing;
    const bool back = horizontal != 0 && horizontal == -facing;
    const bool hold = pad.grappleHeld || pad.grapple;
    cmd.grapple = GrappleAction::None;
    if (ctx.position == CombatPosition::Standing) {
        if (pad.stanceSwitch || (pad.guard && pad.grapple)) {          // switch stance
            cmd.switchStance = true;
            cmd.hasAttack = false;
            return;
        }
        if ((pad.feintModifier || pad.dash) && cmd.hasAttack && !pad.grapple && cmd.attack <= AttackType::HighKick) {
            cmd.feint = true;                                         // fake the chosen technique
            cmd.hasAttack = false;
        }
        if (pad.guard && pad.down) cmd.grapple = GrappleAction::DefendTakedown;   // sprawl (held)
        // GRAPPLE press keeps its SIMPLE meaning (forward/neutral/up: takedown, back/down: clinch entry);
        // the engine turns those keys into the grappling attempts.
        return;
    }
    cmd.slip = cmd.duck = false;
    if (ctx.position == CombatPosition::Clinch) {
        if (pad.grapple && (forward || pad.up)) {
            cmd.grapple = GrappleAction::Takedown; cmd.hasAttack = false;
        } else if (hold) {
            cmd.grapple = back ? GrappleAction::Disengage : GrappleAction::Control;
            if (pad.grapple) cmd.hasAttack = false;
        } else if (pad.guard && pad.down) cmd.grapple = GrappleAction::DefendTakedown;
        if (cmd.hasAttack) {
            if (pad.kick) cmd.attack = AttackType::Clinch;          // knee
            else if (pad.punch) cmd.attack = pad.up ? AttackType::Uppercut : pad.down ? AttackType::BodyPunch : AttackType::Hook;
        }
        cmd.special = false;
        return;
    }
    // ground
    cmd.hasAttack = cmd.special = false;
    if (ctx.opponentSubmission) {
        if (hold || pad.guard) cmd.grapple = GrappleAction::DefendSubmission;
        return;
    }
    if (ctx.ownSubmission) {
        if (hold) cmd.grapple = ctx.ownKind == SubmissionKind::Choke ? GrappleAction::Choke : GrappleAction::Armbar;
        return;
    }
    if (pad.punch) { cmd.grapple = GrappleAction::GroundStrike; return; }
    if (!ctx.top && pad.grapple && forward) { cmd.grapple = GrappleAction::Sweep; return; }
    if (!hold) return;
    if (pad.up) cmd.grapple = GrappleAction::Choke;
    else if (pad.down) cmd.grapple = GrappleAction::Armbar;
    else if (back) cmd.grapple = GrappleAction::StandUp;
    else cmd.grapple = ctx.top ? GrappleAction::Control : GrappleAction::Escape;
}
