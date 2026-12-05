#include "Championship.h"
#include "FighterFactory.h"
#include <algorithm>
#include <locale>
#include <limits>
#include <random>
#include <sstream>

namespace {
int rating(int fighter) {
    const auto& stats = FighterFactory::roster()[static_cast<std::size_t>(fighter)].stats;
    return stats.power + stats.speed + stats.stamina + stats.defense + stats.grappling;
}
int championFor(int player) {
    int champion = -1;
    for (int i = 0; i < FighterFactory::count(); ++i) {
        if (i != player && (champion < 0 || rating(i) > rating(champion))) champion = i;
    }
    return champion;
}
Difficulty difficultyFor(Difficulty base, int bout) {
    return static_cast<Difficulty>(std::min(static_cast<int>(Difficulty::Champion),
                                          static_cast<int>(base) + (bout >= 2 ? 1 : 0)));
}
void describe(ChampionshipBout& bout, int index) {
    static constexpr const char* billing[]{"PRELIMINARY BOUT", "MAIN CARD", "TITLE ELIMINATOR", "TITLE FIGHT"};
    bout.titleFight = index == ChampionshipLadder::kBouts - 1;
    bout.rounds = bout.titleFight ? 5 : 3;
    bout.billing = billing[index];
}
}

StyleFamily styleFamily(FightStyle style) {
    if (style == FightStyle::Grappler || style == FightStyle::Wrestler) return StyleFamily::Grappler;
    if (style == FightStyle::AllRounder) return StyleFamily::AllRounder;
    return StyleFamily::Striker;
}

ChampionshipLadder::ChampionshipLadder(int playerIndex, Difficulty base, unsigned seed) {
    if (playerIndex < 0 || playerIndex >= FighterFactory::count() ||
        base < Difficulty::Easy || base > Difficulty::Champion) return;
    const int champion = championFor(playerIndex);
    std::vector<int> pool;
    for (int i = 0; i < FighterFactory::count(); ++i)
        if (i != playerIndex && i != champion) pool.push_back(i);
    if (pool.size() < kBouts - 1) return;

    std::mt19937 rng(seed);
    std::vector<int> selected;
    const auto family = [](int i) { return styleFamily(FighterFactory::roster()[static_cast<std::size_t>(i)].style); };
    const bool grapplerAvailable = std::any_of(pool.begin(), pool.end(), [&](int i) {
        return family(i) == StyleFamily::Grappler;
    });
    int best = std::numeric_limits<int>::max();
    unsigned ties = 0;
    for (int a : pool) for (int b : pool) for (int c : pool) {
        if (a == b || a == c || b == c) continue;
        const int sequence[]{a, b, c, champion};
        int score = 0;
        bool grappler = false;
        for (int i = 0; i < kBouts; ++i) {
            grappler = grappler || family(sequence[i]) == StyleFamily::Grappler;
            if (i == 0) continue;
            if (family(sequence[i - 1]) == family(sequence[i])) score += 10000;
            if (rating(sequence[i - 1]) > rating(sequence[i])) ++score;
        }
        if (grapplerAvailable && !grappler) score += 1000;
        if (score < best) { best = score; ties = 0; }
        if (score == best && rng() % ++ties == 0) selected = {a, b, c};
    }
    selected.push_back(champion);
    for (int i = 0; i < kBouts; ++i) {
        ChampionshipBout bout;
        bout.opponent = selected[static_cast<std::size_t>(i)];
        bout.difficulty = difficultyFor(base, i);
        bout.opponentRank = i == kBouts - 1 ? 0 : 10 - i * 3 - static_cast<int>(rng() % 3u);
        describe(bout, i);
        bouts_.push_back(bout);
    }
    player_ = playerIndex;
    base_ = base;
    active_ = true;
}

const ChampionshipBout& ChampionshipLadder::currentBout() const {
    return bouts_.at(static_cast<std::size_t>(stage_));
}
void ChampionshipLadder::recordWin() {
    if (active_ && !isChampion()) ++stage_;
}
void ChampionshipLadder::recordLoss() {
    if (active_ && !isChampion()) ++losses_;
}
void ChampionshipLadder::abandon() { *this = ChampionshipLadder{}; }

std::string ChampionshipLadder::serialize() const {
    if (!active_) return {};
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "v1 " << player_ << ' ' << static_cast<int>(base_) << ' ' << stage_ << ' ' << losses_;
    for (const auto& bout : bouts_)
        out << ' ' << bout.opponent << ' ' << static_cast<int>(bout.difficulty) << ' ' << bout.opponentRank;
    return out.str();
}

bool ChampionshipLadder::deserialize(const std::string& text) {
    abandon();
    if (text.empty()) return true;
    if (text.find_first_of("\r\n") != std::string::npos) return false;
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    ChampionshipLadder parsed;
    std::string version;
    int base = 0;
    if (!(in >> version >> parsed.player_ >> base >> parsed.stage_ >> parsed.losses_) || version != "v1" ||
        parsed.player_ < 0 || parsed.player_ >= FighterFactory::count() || base < 0 || base > 3 ||
        parsed.stage_ < 0 || parsed.stage_ > kBouts || parsed.losses_ < 0) return false;
    parsed.base_ = static_cast<Difficulty>(base);
    for (int i = 0; i < kBouts; ++i) {
        ChampionshipBout bout;
        int difficulty = 0;
        if (!(in >> bout.opponent >> difficulty >> bout.opponentRank) ||
            bout.opponent < 0 || bout.opponent >= FighterFactory::count() ||
            bout.opponent == parsed.player_ || difficulty != static_cast<int>(difficultyFor(parsed.base_, i))) return false;
        for (const auto& previous : parsed.bouts_)
            if (previous.opponent == bout.opponent) return false;
        if (i == kBouts - 1) {
            if (bout.opponentRank != 0 || bout.opponent != championFor(parsed.player_)) return false;
        } else {
            if (bout.opponentRank < 8 - i * 3 || bout.opponentRank > 10 - i * 3) return false;
        }
        bout.difficulty = static_cast<Difficulty>(difficulty);
        describe(bout, i);
        parsed.bouts_.push_back(bout);
    }
    in >> std::ws;
    if (!in.eof()) return false;
    parsed.active_ = true;
    *this = parsed;
    return true;
}
