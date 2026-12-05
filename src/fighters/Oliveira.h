#pragma once
#include "Fighter.h"

class Oliveira final : public Fighter {
public:
    static FighterProfile makeProfile();
    Oliveira();
    SpecialMove specialAttack() const override;
};
