#pragma once
#include "Fighter.h"

class Holloway final : public Fighter {
public:
    static FighterProfile makeProfile();
    Holloway();
    SpecialMove specialAttack() const override;
};
