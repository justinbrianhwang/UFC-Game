#include "AnimationController.h"
#include <algorithm>
#include <cmath>

namespace {
Vector2 lerpV(Vector2 a, Vector2 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }
float lerpF(float a, float b, float t) { return a + (b - a) * t; }
float easeOut(float t) { return 1.0f - (1.0f - t) * (1.0f - t); }
float easeInOut(float t) { return t * t * (3.0f - 2.0f * t); }
}  // namespace

Pose Pose::lerp(const Pose& a, const Pose& b, float t) {
    Pose p;
    p.hip = lerpV(a.hip, b.hip, t);
    p.torsoLean = lerpF(a.torsoLean, b.torsoLean, t);
    p.headTilt = lerpF(a.headTilt, b.headTilt, t);
    p.leadHand = lerpV(a.leadHand, b.leadHand, t);
    p.rearHand = lerpV(a.rearHand, b.rearHand, t);
    p.leadFoot = lerpV(a.leadFoot, b.leadFoot, t);
    p.rearFoot = lerpV(a.rearFoot, b.rearFoot, t);
    p.leadElbowUp = lerpF(a.leadElbowUp, b.leadElbowUp, t);
    p.rearElbowUp = lerpF(a.rearElbowUp, b.rearElbowUp, t);
    p.bodyRotation = lerpF(a.bodyRotation, b.bodyRotation, t);
    p.offset = lerpV(a.offset, b.offset, t);
    return p;
}

Pose AnimationController::stancePose() { return Pose{}; }

Pose AnimationController::attackPose(AttackType t, bool special) {
    Pose p = stancePose();
    switch (t) {
        case AttackType::Jab:
            p.leadHand = {112, -8};
            p.torsoLean = 15;
            p.leadFoot = {54, 0};
            p.hip = {2, -157};
            break;
        case AttackType::Cross:
        case AttackType::Special:
            p.rearHand = {124, -6};
            p.leadHand = {28, -40};
            p.torsoLean = 24;
            p.hip = {8, -155};
            p.rearFoot = {-38, -6};
            break;
        case AttackType::Hook:
            p.leadHand = {74, -18};
            p.leadElbowUp = 1.0f;
            p.rearHand = {24, -40};
            p.torsoLean = 18;
            p.hip = {4, -154};
            break;
        case AttackType::Uppercut:
            p.rearHand = {62, -66};
            p.leadHand = {30, -42};
            p.torsoLean = 6;
            p.hip = {6, -160};
            p.rearFoot = {-40, -8};
            break;
        case AttackType::BodyPunch:
            p.hip = {8, -128};
            p.torsoLean = 30;
            p.rearHand = {98, 36};
            p.leadHand = {28, -36};
            p.leadFoot = {58, 0};
            p.rearFoot = {-58, 0};
            break;
        case AttackType::LowKick:
            p.rearFoot = {118, -42};
            p.hip = {-14, -162};
            p.torsoLean = -8;
            p.leadFoot = {30, 0};
            p.rearHand = {-10, 10};
            break;
        case AttackType::MiddleKick:
            p.rearFoot = {134, -150};
            p.hip = {-22, -166};
            p.torsoLean = -20;
            p.leadFoot = {24, 0};
            p.rearHand = {-30, 30};
            p.leadHand = {30, -40};
            break;
        case AttackType::HighKick:
            p.rearFoot = {116, -268};
            p.hip = {-26, -168};
            p.torsoLean = -30;
            p.leadFoot = {22, 0};
            p.rearHand = {-40, 40};
            p.leadHand = {26, -44};
            break;
        case AttackType::Takedown:
            p.hip = {12, -104};
            p.torsoLean = 55;
            p.leadHand = {82, 36};
            p.rearHand = {76, 46};
            p.leadFoot = {64, 0};
            p.rearFoot = {-66, 0};
            p.headTilt = 20;
            p.offset = {26, 0};
            break;
        case AttackType::Clinch:
            p.rearFoot = {66, -128};
            p.hip = {0, -162};
            p.leadHand = {62, -54};
            p.rearHand = {58, -48};
            p.torsoLean = 4;
            break;
        case AttackType::Count: break;
    }
    if (special) p.torsoLean += 4;   // a bit more commitment on specials
    return p;
}

void AnimationController::reset() {
    current_ = stancePose();
    sprite_ = "idle";
    prevSprite_ = "idle";
    spriteBlend_ = 1.0f;
    walkPhase_ = 0.0f;
    breathe_ = 0.0f;
    hasLastX_ = false;
}

Pose AnimationController::computeTarget(const Fighter& f, bool matchOver) {
    Pose stance = stancePose();
    // idle breathing
    stance.hip.y += std::sin(breathe_ * 2.2f) * 2.0f;
    stance.leadHand.y += std::sin(breathe_ * 2.2f + 0.6f) * 3.0f;
    stance.rearHand.y += std::sin(breathe_ * 2.2f + 1.1f) * 3.0f;

    float st = f.stateTime();
    switch (f.getState()) {
        case FighterState::Idle:
            sprite_ = "idle";
            return stance;

        case FighterState::Walking: {
            Pose p = stance;
            float s = std::sin(walkPhase_);
            float c = std::cos(walkPhase_);
            p.leadFoot.x += s * 16;
            p.rearFoot.x -= s * 16;
            p.leadFoot.y = -std::max(0.0f, c) * 12;
            p.rearFoot.y = -std::max(0.0f, -c) * 12;
            p.hip.y += std::abs(s) * 4 - 2;
            return p;
        }

        case FighterState::Guarding: {
            sprite_ = "guard";
            Pose p = stance;
            p.leadHand = {24, -50};
            p.rearHand = {18, -54};
            p.torsoLean = 14;
            p.hip.y = -150;
            p.headTilt = 10;
            return p;
        }

        case FighterState::Dodging: {
            sprite_ = "dodge";
            Pose p = stance;
            float k = std::sin(std::min(1.0f, st / 0.35f) * 3.14159f);   // in and out
            if (f.dodgeKind() == DodgeKind::Duck) {
                p.hip = {-4, lerpF(-158, -108, k)};
                p.torsoLean = lerpF(8, 34, k);
                p.leadFoot = {54, 0};
                p.rearFoot = {-62, 0};
                p.leadHand = {28, -46};
                p.rearHand = {20, -50};
            } else {
                p.torsoLean = lerpF(8, 30, k);
                p.headTilt = 14 * k;
                p.hip = {lerpF(-5, 6, k), lerpF(-158, -146, k)};
                p.leadHand = {26, -46};
                p.rearHand = {20, -52};
            }
            return p;
        }

        case FighterState::HitStun: {
            sprite_ = "hit";
            Pose p = stance;
            float k = std::max(0.0f, 1.0f - st / 0.35f);
            p.torsoLean = lerpF(8, -16, k);
            p.headTilt = -22 * k;
            p.hip = {-12, -156};
            p.leadHand = {34, -6};
            p.rearHand = {22, -12};
            p.offset = {-10 * k, 0};
            return p;
        }

        case FighterState::Knockdown:
        case FighterState::Knockout: {
            sprite_ = "knockdown";
            Pose p = stance;
            p.hip = {0, -160};
            p.torsoLean = 0;
            p.headTilt = -10;
            p.leadHand = {-20, 70};
            p.rearHand = {10, 80};
            p.leadFoot = {16, 0};
            p.rearFoot = {-10, -4};
            p.bodyRotation = -86;
            p.offset = {-30, 132};
            // getting up during the last 0.6 s of a knockdown
            if (!matchOver && f.getState() == FighterState::Knockdown && st > 1.9f) {
                float t = easeInOut(std::min(1.0f, (st - 1.9f) / 0.6f));
                return Pose::lerp(p, stance, t);
            }
            return p;
        }

        case FighterState::Victory: {
            sprite_ = "victory";
            Pose p = stance;
            float bob = std::sin(st * 6.0f) * 6.0f;
            p.leadHand = {8, -112 + bob};
            p.rearHand = {18, -118 - bob};
            p.torsoLean = -4;
            p.hip = {-5, -162};
            p.leadFoot = {26, 0};
            p.rearFoot = {-30, 0};
            return p;
        }

        case FighterState::Attacking: {
            AttackType type = f.currentAttack().type;
            bool special = f.isPerformingSpecial();
            switch (type) {
                case AttackType::Jab: sprite_ = "jab"; break;
                case AttackType::Cross: case AttackType::Special: sprite_ = "cross"; break;
                case AttackType::Hook: sprite_ = "hook"; break;
                case AttackType::Uppercut: sprite_ = "uppercut"; break;
                case AttackType::BodyPunch: sprite_ = "body_punch"; break;
                case AttackType::LowKick: case AttackType::MiddleKick: case AttackType::HighKick:
                    sprite_ = "kick"; break;
                default: sprite_ = "grapple"; break;
            }
            Pose full = attackPose(type, special);
            float t = f.attackPhaseProgress();
            switch (f.attackPhase()) {
                case AttackPhase::Startup: {
                    // anticipation: pull back slightly, then start the extension
                    Pose wind = Pose::lerp(stance, full, -0.12f);
                    if (t < 0.4f) return Pose::lerp(stance, wind, easeOut(t / 0.4f));
                    return Pose::lerp(wind, full, 0.55f * easeOut((t - 0.4f) / 0.6f));
                }
                case AttackPhase::Active: return Pose::lerp(Pose::lerp(stance, full, 0.55f), full,
                                                            easeOut(std::min(1.0f, t * 2.5f)));
                case AttackPhase::Recovery: return Pose::lerp(full, stance, easeInOut(t));
                case AttackPhase::None: return stance;
            }
            return full;
        }
    }
    return stance;
}

void AnimationController::update(const Fighter& f, float dt, bool matchOver) {
    breathe_ += dt;
    float x = f.getX();
    float dx = hasLastX_ ? x - lastX_ : 0.0f;
    lastX_ = x;
    hasLastX_ = true;

    if (f.getState() == FighterState::Walking) walkPhase_ += std::abs(dx) * 0.045f + dt * 2.0f;

    std::string before = sprite_;
    Pose target = computeTarget(f, matchOver);
    if (f.getState() == FighterState::Walking) {
        bool forward = (dx * f.getFacing()) >= 0.0f;
        sprite_ = forward ? "walk_forward" : "walk_backward";
    }
    // ---- multi-frame animation: pick the frame inside the current state.
    // Frames are <key>_<n>.png next to the key pose; missing frames fall back to the key pose.
    {
        float st = f.stateTime();
        switch (f.getState()) {
            case FighterState::Attacking: {
                // <base>_0 = wind-up, <base>_1 = half extension, <base> = full extension
                float t = f.attackPhaseProgress();
                switch (f.attackPhase()) {
                    case AttackPhase::Startup: sprite_ += t < 0.45f ? "_0" : "_1"; break;
                    case AttackPhase::Recovery: sprite_ += t < 0.5f ? "_1" : "_0"; break;
                    default: break;
                }
                break;
            }
            case FighterState::Walking: {
                int idx = static_cast<int>(walkPhase_ / 1.5708f) % 4;
                if (sprite_ == "walk_backward") idx = 3 - idx;        // play the cycle in reverse
                sprite_ = idx == 0 ? "walk_forward" : "walk_forward_" + std::to_string(idx);
                break;
            }
            case FighterState::Victory:
                if (static_cast<int>(st / 0.5f) % 2 == 1) sprite_ = "victory_1";
                break;
            case FighterState::HitStun:
                if (st > 0.12f) sprite_ = "hit_1";                                    // stumble
                break;
            case FighterState::Knockdown:
            case FighterState::Knockout:
                if (st < 0.16f) sprite_ = "knockdown_0";                              // buckling
                else if (st < 0.38f) sprite_ = "knockdown_1";                         // falling
                break;
            default: break;
        }
    }
    // getting up from a knockdown shows the standing sprite again
    if (!matchOver && f.getState() == FighterState::Knockdown && f.stateTime() > 2.1f) sprite_ = "idle";
    if (sprite_ != before) {
        prevSprite_ = before;
        spriteBlend_ = 0.0f;
    }
    spriteBlend_ = std::min(1.0f, spriteBlend_ + dt / 0.05f);

    float k = 16.0f;
    FighterState s = f.getState();
    if (s == FighterState::Attacking) k = f.attackPhase() == AttackPhase::Active ? 60.0f : 32.0f;
    else if (s == FighterState::HitStun) k = 40.0f;
    else if (s == FighterState::Knockdown || s == FighterState::Knockout) k = 7.0f;
    else if (s == FighterState::Dodging) k = 30.0f;
    float a = 1.0f - std::exp(-k * dt);
    current_ = Pose::lerp(current_, target, a);
}
