#include "McGregor.h"

FighterProfile McGregor::makeProfile() {
    FighterProfile p;
    p.id = "mcgregor";
    p.name = "Conor McGregor";
    p.shortName = "McGregor";
    p.nickname = "The Notorious";
    p.country = "Ireland";
    p.style = FightStyle::CounterStriker;
    p.styleName = "Counter Striker";
    p.styleDesc = "Long left hand with a devastating counter";
    p.specialName = "Notorious Left Hand";
    p.specialDesc = "Long left hand with a devastating counter";
    p.stats = {97, 95, 72, 82, 65};
    p.look.trunks = {20, 125, 65, 255};
    p.look.hairStyle = 2;
    p.look.beard = 2;
    p.look.tattoos = true;
    p.look.bulk = 1.0f;
    return p;
}

McGregor::McGregor() : Fighter(makeProfile()) {}

SpecialMove McGregor::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.staminaCost = 30.0f;
    move.cooldown = 10.0f;
    {
        AttackData step = AttackData::get(AttackType::Cross);
        step.damage *= 2.400000f;
        step.staminaCost = 0;
        step.startupTime = 0.22f;
        step.recoveryTime = 0.48f;
        move.steps.push_back(step);
    }
    move.steps[0].range = 145;
    move.steps[0].knockdownPower = .30f;
    move.counterBonus = 1.6f;
    return move;
}
