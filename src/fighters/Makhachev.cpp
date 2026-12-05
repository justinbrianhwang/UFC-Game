#include "Makhachev.h"

FighterProfile Makhachev::makeProfile() {
    FighterProfile p;
    p.id = "makhachev";
    p.name = "Islam Makhachev";
    p.shortName = "Makhachev";
    p.nickname = "The Eagle";
    p.country = "Russia";
    p.style = FightStyle::Wrestler;
    p.styleName = "Wrestler";
    p.styleDesc = "Takedown followed by ground control and strikes";
    p.specialName = "Takedown Control";
    p.specialDesc = "Takedown followed by ground control and strikes";
    p.stats = {88, 86, 95, 95, 100};
    p.look.trunks = {40, 110, 65, 255};
    p.look.hairStyle = 1;
    p.look.beard = 2;
    p.look.tattoos = false;
    p.look.bulk = 1.04f;
    return p;
}

Makhachev::Makhachev() : Fighter(makeProfile()) {}

SpecialMove Makhachev::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.staminaCost = 35.0f;
    move.cooldown = 10.0f;
    {
        AttackData step = AttackData::get(AttackType::Takedown);
        step.damage *= 2.250000f;
        step.staminaCost = 0;
        step.startupTime = 0.32f;
        step.recoveryTime = 0.55f;
        move.steps.push_back(step);
    }
    move.kind = SpecialKind::Takedown;
    move.steps[0].range = 90;
    return move;
}
