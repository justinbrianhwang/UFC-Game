#pragma once
#include "Fighter.h"
#include <memory>
#include <vector>

// Factory Pattern: the select screen only knows roster indices / ids; the factory decides
// which concrete Fighter subclass to instantiate.
class FighterFactory {
public:
    static const std::vector<FighterProfile>& roster();          // 8 built-in fighters, then registered custom ones
    static std::unique_ptr<Fighter> create(int rosterIndex);
    static std::unique_ptr<Fighter> create(const std::string& id);
    static int count();
    static int builtinCount() { return 8; }
    // Used by custom_fighters::registerFighter only (capacity is reserved, so references stay valid).
    static void appendProfile(const FighterProfile& profile);
};
