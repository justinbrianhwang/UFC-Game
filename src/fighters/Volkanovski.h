#pragma once
#include "Fighter.h"

class Volkanovski final : public Fighter {
public:
    static FighterProfile makeProfile();
    Volkanovski();
    SpecialMove specialAttack() const override;
};
