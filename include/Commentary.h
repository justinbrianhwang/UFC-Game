#pragma once
// Event-driven text commentary (docs/ADVANCED_COMBAT.md "Presentation"). It reads MatchEvents only - it never
// reads or changes the simulation, consumes no simulation random numbers and never advances time. Template
// choice uses its own seeded stream (cosmetic). Every line names the event it comes from; nothing is invented.
#include "Match.h"
#include <array>
#include <deque>
#include <random>
#include <string>
#include <vector>

struct CommentaryLine {
    std::string text;
    int priority = 0;               // 5 finish / decision, 4 knockdown, 3 takedown / sweep / submission / round end ...
    float time = 0.0f;              // fight seconds when it was produced
    MatchEvent::Type source = MatchEvent::Type::Hit;
    int fighter = 0;
};

class Commentary {
public:
    explicit Commentary(unsigned seed = 1) { reset(seed); }
    void reset(unsigned seed);
    void setEnabled(bool on) { enabled_ = on; }
    bool enabled() const { return enabled_; }
    // Minimum gap between lines below priority 3 (kMinGap normally; frequent commentary uses a shorter one).
    void setMinGap(float seconds) { minGap_ = seconds; }
    // Lines for the events of one update (at most two: the most important events first). Lines below priority 3
    // are rate-limited (at least minGap seconds apart); the same template is never used twice in a row.
    std::vector<CommentaryLine> onEvents(const std::vector<MatchEvent>& events, float fightSeconds,
                                         const std::array<std::string, 2>& names);
    static constexpr float kMinGap = 1.6f;
    static int priority(MatchEvent::Type t);

private:
    std::mt19937 rng_;
    bool enabled_ = true;
    float lastTime_ = -100.0f;
    float minGap_ = kMinGap;
    std::string lastTemplate_;
};
