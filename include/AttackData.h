#pragma once
#include "Types.h"
#include <string>
#include <vector>

// Static description of one technique (spec section 09). Times are in seconds, range in px
// measured from the attacker's centre line toward the opponent.
struct AttackData {
    AttackType type = AttackType::Jab;
    std::string name;
    float damage = 0.0f;
    float staminaCost = 0.0f;
    float range = 0.0f;
    float startupTime = 0.0f;
    float activeTime = 0.0f;
    float recoveryTime = 0.0f;
    float hitStun = 0.0f;          // seconds the defender is stunned on clean hit
    Target target = Target::Head;
    bool heavy = false;            // "strong attack": blocked at ST 0~19, triggers screen shake
    float knockdownPower = 0.0f;   // 0..1 contribution to knockdown chance on clean head hit
    bool grapple = false;          // takedown / clinch / submission: ignores guard, beaten by dodge

    float totalTime() const { return startupTime + activeTime + recoveryTime; }

    // Table lookup for the basic techniques (not Special).
    static const AttackData& get(AttackType type);
};

enum class SpecialKind { Strikes, Takedown, Submission };

// A fighter's unique technique (spec section 12): a sequence of strikes or a grapple.
// Returned by the pure virtual Fighter::specialAttack().
struct SpecialMove {
    std::string name;
    std::string description;
    SpecialKind kind = SpecialKind::Strikes;
    std::vector<AttackData> steps;   // executed back-to-back (each step has its own phases)
    float staminaCost = 30.0f;
    float cooldown = 8.0f;
    float counterBonus = 1.0f;       // extra multiplier when it lands as a counter
    float invulnerableTime = 0.0f;   // i-frames at the start (e.g. Volkanovski's slip)
};
