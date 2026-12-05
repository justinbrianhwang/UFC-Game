#pragma once
#include "Fighter.h"

class McGregor final : public Fighter {
public:
    static FighterProfile makeProfile();
    McGregor();
    SpecialMove specialAttack() const override;
};
