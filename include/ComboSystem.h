#pragma once
#include "DamageSystem.h"
#include "Types.h"
#include <deque>
#include <string>
#include <vector>

// Keys that participate in combo recognition (spec section 11). Slip = W.
enum class ComboKey { J, K, L, U, H, N, B, M, Slip };

// Records recent inputs in a std::deque buffer and recognises named sequences
// (One-Two, One-Two-Hook, ...). Also counts consecutive landed hits for "N HIT COMBO".
class ComboSystem {
public:
    static constexpr float kInputWindow = 0.9f;    // max gap between two inputs of a sequence
    static constexpr float kHitChainWindow = 1.2f; // max gap between landed hits of a chain

    struct ComboDef {
        std::string name;
        std::vector<ComboKey> keys;
        ComboBonus bonus;
    };

    ComboSystem();

    void reset();
    void update(float dt);                          // advances the internal clock

    // Called when an attack (or slip) is *input/started*. Returns the bonus of a combo that this
    // input completes (bonus.name empty if none). The bonus is stored as "pending" and should be
    // applied to this attack's hit via consumePendingBonus().
    ComboBonus registerInput(ComboKey key);
    ComboBonus consumePendingBonus();

    // Landed-hit chain counter. Returns the current chain length after this hit.
    int registerLandedHit();
    void breakChain();                              // got hit / whiffed
    int currentChain() const { return chain_; }
    int longestChain() const { return longest_; }

    static ComboKey keyFor(AttackType t);           // Jab->J ... HighKick->M
    static bool isComboKey(AttackType t);
    static const std::vector<ComboDef>& definitions();

private:
    struct Entry { ComboKey key; float time; };
    std::deque<Entry> buffer_;
    float clock_ = 0.0f;
    float lastHitTime_ = -100.0f;
    int chain_ = 0;
    int longest_ = 0;
    ComboBonus pending_;
};
