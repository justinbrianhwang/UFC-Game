#pragma once
#include "Fighter.h"
#include <memory>
#include <vector>

// Factory Pattern: the select screen only knows roster indices / ids; the factory decides
// which concrete Fighter subclass to instantiate.
class FighterFactory {
public:
    static const std::vector<FighterProfile>& roster();          // 8 fighters, fixed order
    static std::unique_ptr<Fighter> create(int rosterIndex);
    static std::unique_ptr<Fighter> create(const std::string& id);
    static int count();
};
