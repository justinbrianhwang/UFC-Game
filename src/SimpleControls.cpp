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
