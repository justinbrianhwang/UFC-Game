#pragma once
#include "Fighter.h"
#include "raylib.h"
#include <string>

// A 2D skeleton pose in fighter-local space: origin = between the feet on the floor,
// +x = the direction the fighter faces, +y = down. Limbs are solved with 2-bone IK.
struct Pose {
    Vector2 hip{-5, -158};
    float torsoLean = 8.0f;        // degrees, + leans forward
    float headTilt = 0.0f;         // degrees
    Vector2 leadHand{42, -22};     // relative to the lead shoulder
    Vector2 rearHand{30, -30};     // relative to the rear shoulder
    Vector2 leadFoot{38, 0};       // relative to origin
    Vector2 rearFoot{-48, 0};
    float leadElbowUp = 0.0f;      // 1 = elbow bends upward (hook), 0 = downward
    float rearElbowUp = 0.0f;
    float bodyRotation = 0.0f;     // degrees; whole-body rotation around the hip (knockdown)
    Vector2 offset{0, 0};          // translation applied after the rotation

    static Pose lerp(const Pose& a, const Pose& b, float t);
};

// Animation state for one fighter (spec section 07): maps the fighter's state machine
// (Idle / Walking / Attacking[startup,active,recovery] / Guarding / ...) to a target pose and
// smoothly blends toward it. Also picks the sprite name used when PNG sprites exist.
class AnimationController {
public:
    void reset();
    void update(const Fighter& f, float dt, bool matchOver = false);

    const Pose& pose() const { return current_; }
    // Sprite file stem for assets/fighters/<id>/<stem>.png, e.g. "idle", "jab", "kick".
    const std::string& spriteName() const { return sprite_; }
    const std::string& previousSprite() const { return prevSprite_; }
    float spriteBlend() const { return spriteBlend_; }   // 0 = just switched .. 1 = settled
    float walkCycle() const { return walkPhase_; }

    static Pose stancePose();
    static Pose attackPose(AttackType t, bool special);   // fully extended pose

private:
    Pose computeTarget(const Fighter& f, bool matchOver);

    Pose current_ = stancePose();
    std::string sprite_ = "idle";
    std::string prevSprite_ = "idle";
    float spriteBlend_ = 1.0f;
    float walkPhase_ = 0.0f;
    float breathe_ = 0.0f;
    float lastX_ = 0.0f;
    bool hasLastX_ = false;
};
