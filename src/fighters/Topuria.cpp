#include "Topuria.h"

FighterProfile Topuria::makeProfile() {
    FighterProfile p;
    p.id = "topuria";
    p.name = "Ilia Topuria";
    p.shortName = "Topuria";
    p.nickname = "El Matador";
    p.country = "Georgia / Spain";
    p.style = FightStyle::PressureBoxer;
    p.styleName = "Pressure Boxer";
    p.styleDesc = "Close-range boxing and fast combinations";
    p.specialName = "El Matador Combination";
    p.specialDesc = "Close-range boxing and fast combinations";
    p.stats = {98, 92, 88, 93, 85};
    p.look.trunks = {180, 25, 35, 255};
    p.look.hairStyle = 1;
    p.look.beard = 1;
    p.look.tattoos = true;
    p.look.bulk = 1.08f;
    return p;
}

Topuria::Topuria() : Fighter(makeProfile()) {}

SpecialMove Topuria::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.staminaCost = 32.0f;
    move.cooldown = 9.0f;
    {
        AttackData step = AttackData::get(AttackType::Jab);
        step.damage *= 1.120000f;
        step.staminaCost = 0;
        step.startupTime = 0.07f;
        step.recoveryTime = 0.08f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Cross);
        step.damage *= 1.120000f;
        step.staminaCost = 0;
        step.startupTime = 0.08f;
        step.recoveryTime = 0.09f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Hook);
        step.damage *= 1.120000f;
        step.staminaCost = 0;
        step.startupTime = 0.10f;
        step.recoveryTime = 0.10f;
        move.steps.push_back(step);
    }
    {
        AttackData step = AttackData::get(AttackType::Uppercut);
        step.damage *= 1.120000f;
        step.staminaCost = 0;
        step.startupTime = 0.12f;
        step.recoveryTime = 0.28f;
        move.steps.push_back(step);
    }
    return move;
}
