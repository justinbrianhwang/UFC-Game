#include "Oliveira.h"

FighterProfile Oliveira::makeProfile() {
    FighterProfile p;
    p.id = "oliveira";
    p.name = "Charles Oliveira";
    p.shortName = "Oliveira";
    p.nickname = "Do Bronx";
    p.country = "Brazil";
    p.style = FightStyle::Grappler;
    p.styleName = "Grappler";
    p.styleDesc = "Threaten a submission against a worn-down opponent";
    p.specialName = "Submission Attempt";
    p.specialDesc = "Threaten a submission against a worn-down opponent";
    p.stats = {88, 88, 90, 82, 99};
    p.look.trunks = {220, 180, 30, 255};
    p.look.hairStyle = 4;
    p.look.beard = 0;
    p.look.tattoos = true;
    p.look.bulk = 0.94f;
    return p;
}

Oliveira::Oliveira() : Fighter(makeProfile()) {}

SpecialMove Oliveira::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.staminaCost = 38.0f;
    move.cooldown = 12.0f;
    {
        AttackData step = AttackData::get(AttackType::Takedown);
        step.damage *= 1.750000f;
        step.staminaCost = 0;
        step.startupTime = 0.30f;
        step.recoveryTime = 0.55f;
        move.steps.push_back(step);
    }
    move.kind = SpecialKind::Submission;
    move.steps[0].range = 90;
    return move;
}
