#include "Volkanovski.h"

FighterProfile Volkanovski::makeProfile() {
    FighterProfile p;
    p.id = "volkanovski";
    p.name = "Alexander Volkanovski";
    p.shortName = "Volkanovski";
    p.nickname = "The Great";
    p.country = "Australia";
    p.style = FightStyle::AllRounder;
    p.styleName = "All-Rounder";
    p.styleDesc = "Slip the attack and answer with cross-hook";
    p.specialName = "Great Counter";
    p.specialDesc = "Slip the attack and answer with cross-hook";
    p.stats = {85, 94, 97, 95, 90};
    p.look.trunks = {190, 150, 30, 255};
    p.look.hairStyle = 3;
    p.look.beard = 1;
    p.look.tattoos = false;
    p.look.bulk = 1.1f;
    return p;
}

Volkanovski::Volkanovski() : Fighter(makeProfile()) {}

SpecialMove Volkanovski::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.staminaCost = 28.0f;
    move.cooldown = 9.0f;
    {
        AttackData step = AttackData::get(AttackType::Cross);
        step.damage *= 1.300000f;
        step.staminaCost = 0;
        step.startupTime = 0.08f;
        step.recoveryTime = 0.10f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Hook);
        step.damage *= 1.200000f;
        step.staminaCost = 0;
        step.startupTime = 0.10f;
        step.recoveryTime = 0.30f;
        move.steps.push_back(step);
    }
    move.invulnerableTime = .3f;
    move.counterBonus = 1.4f;
    return move;
}
