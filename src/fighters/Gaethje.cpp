#include "Gaethje.h"

FighterProfile Gaethje::makeProfile() {
    FighterProfile p;
    p.id = "gaethje";
    p.name = "Justin Gaethje";
    p.shortName = "Gaethje";
    p.nickname = "The Highlight";
    p.country = "USA";
    p.style = FightStyle::PowerStriker;
    p.styleName = "Power Striker";
    p.styleDesc = "A heavy overhand with high knockdown power";
    p.specialName = "Highlight Overhand";
    p.specialDesc = "A heavy overhand with high knockdown power";
    p.stats = {97, 85, 85, 82, 80};
    p.look.trunks = {70, 70, 75, 255};
    p.look.hairStyle = 1;
    p.look.beard = 1;
    p.look.tattoos = false;
    p.look.bulk = 1.05f;
    return p;
}

Gaethje::Gaethje() : Fighter(makeProfile()) {}

SpecialMove Gaethje::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.staminaCost = 35.0f;
    move.cooldown = 11.0f;
    {
        AttackData step = AttackData::get(AttackType::Hook);
        step.damage *= 2.153846f;
        step.staminaCost = 0;
        step.startupTime = 0.42f;
        step.recoveryTime = 0.60f;
        move.steps.push_back(step);
    }
    move.steps[0].range = 120;
    move.steps[0].knockdownPower = .65f;
    return move;
}
