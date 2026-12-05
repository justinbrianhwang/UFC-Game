#pragma once
#include "DamageSystem.h"

class Fighter;
class ComboSystem;

// Resolves one attacker->defender exchange per frame (spec section 09):
// active hitbox vs hurtbox -> Miss / Dodge / Block / Hit, applied at most once per attack.
struct HitReport {
    bool happened = false;          // false if nothing was resolved this frame
    DamageResult result;
    AttackData attack;
    bool wasSpecial = false;
    std::string comboName;          // named combo completed by this hit ("" if none)
    float x = 0.0f, y = 0.0f;       // impact point (virtual px) for effects
};

class CombatSystem {
public:
    // rng01: uniform [0,1) random value (passed in so tests are deterministic).
    HitReport resolve(Fighter& attacker, Fighter& defender, ComboSystem& attackerCombo,
                      float rng01) const;

    // Keeps both fighters inside the arena and prevents them from passing through each other.
    static void separate(Fighter& a, Fighter& b);
    // Makes both fighters face each other (unless busy attacking / down).
    static void updateFacing(Fighter& a, Fighter& b);

private:
    DamageSystem damage_;
};
