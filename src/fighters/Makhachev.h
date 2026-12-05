#pragma once
#include "Fighter.h"

class Makhachev final : public Fighter {
public:
    static FighterProfile makeProfile();
    Makhachev();
    SpecialMove specialAttack() const override;
};
