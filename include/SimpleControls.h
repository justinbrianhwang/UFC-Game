#pragma once
#include "Types.h"

// Abstract controller state for one player for one frame. The front-end fills it from the
// keyboard (single-player layout, or the P1 / P2 halves of the keyboard in versus mode) or from
// a gamepad; the core never sees raw keys.
struct PadState {
    bool left = false, right = false;     // held (screen directions)
    bool up = false, down = false;        // held
    bool upPressed = false;               // edge: up went down this frame
    bool downPressed = false;             // edge: down went down this frame
    bool punch = false;                   // edge: pressed this frame
    bool kick = false;                    // edge
    bool grapple = false;                 // edge
    bool special = false;                 // edge
    bool guard = false;                   // held
    bool dash = false;                    // held
};

// "Simple" control scheme: four action buttons whose technique depends on the direction held
// (directions are relative to the fighter: forward = toward the opponent).
//
//   PUNCH    neutral -> Jab, then Cross, then Hook if pressed again within kChainWindow
//            forward -> Cross   back -> Hook   up -> Uppercut   down -> Body punch
//   KICK     neutral / forward / back -> Middle kick   down -> Low kick   up -> High kick
//   GRAPPLE  neutral / forward -> Takedown   back / down -> Clinch knee
//   SPECIAL  signature special
//   up (tap, no button) -> Slip      down (tap, no button) -> Duck
//   guard (hold) -> Guard            dash (hold) -> fast step
//
// Stateful only for the neutral punch chain, so each player needs their own instance.
// The chain follows what really happened in the fight: translate() asks for the current step but
// only onAttackStarted() (fed from MatchEvent::AttackStarted) advances it. A press that the fighter
// ignores (mid wind-up, stunned, out of stamina) or that replaces a buffered press never skips a step.
class SimpleControls {
public:
    static constexpr float kChainWindow = 0.6f;   // seconds between neutral punches to chain

    // facing: +1 = fighter faces screen-right. dt advances the chain timer.
    FighterCommand translate(const PadState& pad, int facing, float dt);
    void reset();
    // Call for every attack of this player's fighter that actually started.
    void onAttackStarted(AttackType started);

    int chainStep() const { return chainStep_; }  // 0 = next neutral punch is a Jab
    bool neutralPending() const { return pendingTimer_ > 0.0f; }

    // A neutral press waits this long for its attack to start (covers the fighter's 0.3 s input buffer).
    static constexpr float kPendingWindow = 0.45f;

private:
    int chainStep_ = 0;
    float chainTimer_ = 0.0f;
    float pendingTimer_ = 0.0f;           // > 0 while a neutral chain press is waiting to start
    AttackType pendingAttack_ = AttackType::Jab;
};
