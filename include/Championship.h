#pragma once
#include "Types.h"
#include <string>
#include <vector>

// One fight on the road to the title.
struct ChampionshipBout {
    int opponent = 0;                       // roster index
    Difficulty difficulty = Difficulty::Normal;
    int rounds = 3;                         // 3, the title fight is 5
    int opponentRank = 0;                   // 0 = reigning champion, otherwise the ranking (#1..#15)
    std::string billing;                    // "PRELIMINARY BOUT", "MAIN CARD", "TITLE ELIMINATOR", "TITLE FIGHT"
    bool titleFight = false;
};

// Championship mode: a fixed ladder of kBouts fights against different opponents, ending with a
// five-round title fight against the champion. Losing a bout does not end the run; the player
// retries the same bout (losses are counted). Serializable so a run survives restarts.
class ChampionshipLadder {
public:
    static constexpr int kBouts = 4;

    ChampionshipLadder() = default;         // inactive
    // Builds the ladder for the player's fighter. Opponents are all different from each other and
    // from the player. The champion is the remaining fighter with the highest total rating (sum of
    // the five stats); the three earlier opponents are picked with `seed` from the rest and ordered
    // from lowest to highest rating. Difficulty: bouts 0-1 = base, bouts 2-3 = base + 1 (capped at
    // Champion). Ranks: bout 0 in #10..#8, bout 1 in #7..#5, bout 2 in #4..#2, title fight 0.
    ChampionshipLadder(int playerIndex, Difficulty base, unsigned seed);

    bool active() const { return active_; }
    int playerIndex() const { return player_; }
    Difficulty baseDifficulty() const { return base_; }
    int stage() const { return stage_; }    // index of the next bout; kBouts once the title is won
    bool isChampion() const { return active_ && stage_ >= kBouts; }
    int losses() const { return losses_; }
    const std::vector<ChampionshipBout>& bouts() const { return bouts_; }
    const ChampionshipBout& currentBout() const;   // valid while active() && !isChampion()

    void recordWin();                       // advance to the next bout
    void recordLoss();                      // stay on this bout, ++losses
    void abandon();                         // back to inactive

    // Single-line text form ("" when inactive) and its inverse. deserialize() returns false and
    // leaves the ladder inactive on malformed input or out-of-range indices.
    std::string serialize() const;
    bool deserialize(const std::string& text);

private:
    bool active_ = false;
    int player_ = 0;
    Difficulty base_ = Difficulty::Normal;
    int stage_ = 0;
    int losses_ = 0;
    std::vector<ChampionshipBout> bouts_;
};
