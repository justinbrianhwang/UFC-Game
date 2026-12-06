#pragma once
#include "Types.h"
#include <string>
#include <vector>

// One bout in the bracket. Fighters are roster indices.
struct TournamentMatch {
    int a = -1, b = -1;              // -1 = not decided yet (winner of an earlier bout)
    int winner = -1;                 // roster index once played
    FinishMethod method = FinishMethod::None;
    int round = 0;                   // round the bout ended in
    bool played = false;
    bool simulated = false;          // decided by the headless simulator (not watched / not fought)
};

// Eight-man single-elimination tournament: quarter-finals (bouts 0-3), semi-finals (4-5: winners of
// 0/1 and 2/3), final (6: winners of 4/5). The player either enters with one fighter (the other
// seven are the rest of the roster) or spectates (playerFighter = -1). Bouts not involving the
// player can be watched or simulated. Serializable so a tournament survives restarts.
class Tournament {
public:
    static constexpr int kEntrants = 8;
    static constexpr int kBouts = 7;

    Tournament() = default;                                     // inactive
    // Seeds the eight roster fighters into the bracket in a random order derived from `seed`
    // (deterministic, no std::shuffle / std::uniform_int_distribution). playerFighter = -1 to spectate.
    // `difficulty` is the AI level for the player's opponents and for AI-vs-AI bouts.
    Tournament(int playerFighter, Difficulty difficulty, unsigned seed);

    bool active() const { return active_; }
    bool spectator() const { return player_ < 0; }
    int playerFighter() const { return player_; }
    Difficulty difficulty() const { return difficulty_; }
    unsigned seed() const { return seed_; }
    const std::vector<TournamentMatch>& bouts() const { return bouts_; }

    int currentBout() const;                // next unplayed bout in order 0..6, -1 when finished
    bool finished() const { return active_ && currentBout() < 0; }
    bool playerInBout(int bout) const;      // the player's fighter is a or b
    bool playerEliminated() const;
    int champion() const;                   // winner of the final, -1 before
    // Records the result of bout `bout` (must be the current bout, winner must be a or b) and
    // fills the next round's slot. Returns false if invalid.
    bool record(int bout, int winner, FinishMethod method, int round, bool simulated);
    void abandon();

    static const char* stageName(int bout);  // "QUARTER-FINAL", "SEMI-FINAL", "FINAL"

    std::string serialize() const;           // single line, "" when inactive
    bool deserialize(const std::string& text);

private:
    bool active_ = false;
    int player_ = -1;
    Difficulty difficulty_ = Difficulty::Normal;
    unsigned seed_ = 0;
    std::vector<TournamentMatch> bouts_;
};
