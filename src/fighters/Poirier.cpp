#include "Poirier.h"

FighterProfile Poirier::makeProfile() {
    FighterProfile p;
    p.id = "poirier";
    p.name = "Dustin Poirier";
    p.shortName = "Poirier";
    p.nickname = "The Diamond";
    p.country = "USA";
    p.style = FightStyle::PocketBoxer;
    p.styleName = "Pocket Boxer";
    p.styleDesc = "Two pocket hooks into a straight cross";
    p.specialName = "Diamond Combination";
    p.specialDesc = "Two pocket hooks into a straight cross";
    p.stats = {94, 85, 92, 90, 78};
    p.look.trunks = {75, 95, 155, 255};
    p.look.hairStyle = 0;
    p.look.beard = 1;
    p.look.tattoos = true;
    p.look.bulk = 1.05f;
    return p;
}

Poirier::Poirier() : Fighter(makeProfile()) {}

SpecialMove Poirier::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.staminaCost = 30.0f;
    move.cooldown = 8.0f;
    {
        AttackData step = AttackData::get(AttackType::Hook);
        step.damage *= 1.050000f;
        step.staminaCost = 0;
        step.startupTime = 0.12f;
        step.recoveryTime = 0.12f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Hook);
        step.damage *= 1.050000f;
        step.staminaCost = 0;
        step.startupTime = 0.12f;
        step.recoveryTime = 0.12f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Cross);
        step.damage *= 1.200000f;
        step.staminaCost = 0;
        step.startupTime = 0.13f;
        step.recoveryTime = 0.30f;
        move.steps.push_back(step);
    }
    return move;
}
