#pragma once
#include "Fighter.h"

class Topuria final : public Fighter {
public:
    static FighterProfile makeProfile();
    Topuria();
    SpecialMove specialAttack() const override;
};
