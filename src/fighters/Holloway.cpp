#include "Holloway.h"

FighterProfile Holloway::makeProfile() {
    FighterProfile p;
    p.id = "holloway";
    p.name = "Max Holloway";
    p.shortName = "Holloway";
    p.nickname = "Blessed";
    p.country = "USA";
    p.style = FightStyle::VolumeStriker;
    p.styleName = "Volume Striker";
    p.styleDesc = "Five rapid punches with relentless volume";
    p.specialName = "Blessed Rush";
    p.specialDesc = "Five rapid punches with relentless volume";
    p.stats = {83, 94, 100, 88, 75};
    p.look.trunks = {170, 40, 35, 255};
    p.look.hairStyle = 1;
    p.look.beard = 0;
    p.look.tattoos = true;
    p.look.bulk = 0.92f;
    return p;
}

Holloway::Holloway() : Fighter(makeProfile()) {}

SpecialMove Holloway::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.staminaCost = 35.0f;
    move.cooldown = 8.0f;
    {
        AttackData step = AttackData::get(AttackType::Jab);
        step.damage *= 1.100000f;
        step.staminaCost = 0;
        step.startupTime = 0.04f;
        step.recoveryTime = 0.04f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Cross);
        step.damage *= 1.050000f;
        step.staminaCost = 0;
        step.startupTime = 0.05f;
        step.recoveryTime = 0.04f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Jab);
        step.damage *= 1.100000f;
        step.staminaCost = 0;
        step.startupTime = 0.04f;
        step.recoveryTime = 0.04f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Cross);
        step.damage *= 1.050000f;
        step.staminaCost = 0;
        step.startupTime = 0.05f;
        step.recoveryTime = 0.04f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Jab);
        step.damage *= 1.400000f;
        step.staminaCost = 0;
        step.startupTime = 0.04f;
        step.recoveryTime = 0.25f;
        move.steps.push_back(step);
    }
    return move;
}
