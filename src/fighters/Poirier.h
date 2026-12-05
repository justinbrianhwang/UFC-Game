#pragma once
#include "Fighter.h"

class Poirier final : public Fighter {
public:
    static FighterProfile makeProfile();
    Poirier();
    SpecialMove specialAttack() const override;
};
