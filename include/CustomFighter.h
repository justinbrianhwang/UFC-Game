#pragma once
// Custom fictional fighters from a validated JSON definition (docs/CUSTOM_FIGHTERS.md). No code, paths or
// assets are taken from the definition: sprites, if any, are looked up only as assets/fighters/<id>/*.png.
#include "Fighter.h"
#include <memory>
#include <string>
#include <vector>

struct CustomFighterDef {
    FighterProfile profile;
    SpecialKind specialKind = SpecialKind::Strikes;
    std::vector<AttackType> sequence;    // strikes special: 2..4 techniques
    float specialCooldown = 9.0f;
    std::string canonical;               // canonical JSON text (stable key order, no whitespace)
    std::string fingerprint;             // FNV-1a 64 of `canonical`, hex
    bool balanced = false;               // every stat 60..95 and total <= 440 ("standard" preset class)
};

class CustomFighter : public Fighter {
public:
    explicit CustomFighter(const CustomFighterDef& def) : Fighter(def.profile), def_(def) {}
    SpecialMove specialAttack() const override;
private:
    CustomFighterDef def_;
};

namespace custom_fighters {
inline constexpr int kMaxCustom = 64;
inline constexpr std::size_t kMaxDefinitionBytes = 16 * 1024;
// Parses and validates a definition; throws std::invalid_argument with the reason.
CustomFighterDef parse(const std::string& json);
// Registers a definition and returns its roster index (8, 9, ...). The same content registers once (the
// existing index is returned); a different definition with an id already in use is refused.
int registerFighter(const std::string& json);
const CustomFighterDef* get(int rosterIndex);   // nullptr for built-in fighters
int builtinCount();
}  // namespace custom_fighters
