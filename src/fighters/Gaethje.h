#pragma once
#include "Fighter.h"

class Gaethje final : public Fighter {
public:
    static FighterProfile makeProfile();
    Gaethje();
    SpecialMove specialAttack() const override;
};
