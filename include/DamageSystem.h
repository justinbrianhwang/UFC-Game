#pragma once
#include "AttackData.h"

class Fighter;

enum class HitOutcome { Miss, Dodged, PerfectDodge, Blocked, Hit, CounterHit };

struct DamageResult {
    HitOutcome outcome = HitOutcome::Miss;
    float hpDamage = 0.0f;
    float staminaDamage = 0.0f;   // extra stamina drain on the defender (body shots, grapples)
    float hitStun = 0.0f;
    bool knockdown = false;
    bool ko = false;
    bool submission = false;      // Oliveira's special finished the fight
};

// Modifiers coming from the combo system for the hit being resolved.
struct ComboBonus {
    std::string name;             // "" if no named combo completed on this hit
    float damageMult = 1.0f;
    float extraHitStun = 0.0f;
    float legDamageBonus = 0.0f;  // extra flat damage when the hit targets the leg
    float counterMult = 1.0f;     // Slip Counter
    float staminaDamage = 0.0f;   // Body-Uppercut
};

// Pure damage maths (spec section 10):
// final = base x power x stamina x (combo/counter) x defense ; guard -> 25 %.
class DamageSystem {
public:
    static constexpr float kGuardFactor = 0.25f;
    static constexpr float kCounterFactor = 1.3f;

    // rng01: a uniform [0,1) random value supplied by the caller (keeps this deterministic in tests)
    DamageResult compute(const Fighter& attacker, const Fighter& defender, const AttackData& atk,
                         HitOutcome outcome, const ComboBonus& combo, float rng01) const;
};
