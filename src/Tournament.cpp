#include "Tournament.h"
#include <algorithm>
#include <array>
#include <limits>
#include <locale>
#include <random>
#include <sstream>

Tournament::Tournament(int playerFighter, Difficulty difficulty, unsigned seed) {
    if (playerFighter < -1 || playerFighter >= kEntrants || difficulty < Difficulty::Easy ||
        difficulty > Difficulty::Champion) return;
    player_ = playerFighter; difficulty_ = difficulty; seed_ = seed; active_ = true;
    std::array<int, kEntrants> entrants{0, 1, 2, 3, 4, 5, 6, 7};
    std::mt19937 rng(seed);
    for (unsigned i = kEntrants - 1; i > 0; --i) std::swap(entrants[i], entrants[rng() % (i + 1)]);
    bouts_.resize(kBouts);
    for (int i = 0; i < 4; ++i) { bouts_[i].a = entrants[2 * i]; bouts_[i].b = entrants[2 * i + 1]; }
}
int Tournament::currentBout() const {
    if (active_) for (int i = 0; i < kBouts; ++i) if (!bouts_[i].played) return i;
    return -1;
}
bool Tournament::playerInBout(int bout) const {
    return active_ && player_ >= 0 && bout >= 0 && bout < kBouts &&
        (bouts_[bout].a == player_ || bouts_[bout].b == player_);
}
bool Tournament::playerEliminated() const {
    if (active_ && player_ >= 0) for (int i = 0; i < kBouts; ++i)
        if (playerInBout(i) && bouts_[i].played && bouts_[i].winner != player_) return true;
    return false;
}
int Tournament::champion() const { return finished() ? bouts_.back().winner : -1; }
bool Tournament::record(int bout, int winner, FinishMethod method, int round, bool simulated) {
    if (!active_ || bout < 0 || bout >= kBouts || bout != currentBout() ||
        method < FinishMethod::KO || method > FinishMethod::Decision || round < 1 || round > 5) return false;
    auto& entry = bouts_[bout];
    if (winner < 0 || (winner != entry.a && winner != entry.b) || entry.a < 0 || entry.b < 0) return false;
    entry.winner = winner; entry.method = method; entry.round = round; entry.played = true; entry.simulated = simulated;
    if (bout < 6) {
        auto& next = bouts_[bout < 4 ? 4 + bout / 2 : 6];
        (bout % 2 == 0 ? next.a : next.b) = winner;
    }
    return true;
}
void Tournament::abandon() { *this = Tournament{}; }
const char* Tournament::stageName(int bout) {
    return bout >= 0 && bout < 4 ? "QUARTER-FINAL" : bout >= 4 && bout < 6 ? "SEMI-FINAL" : bout == 6 ? "FINAL" : "";
}
std::string Tournament::serialize() const {
    if (!active_) return {};
    std::ostringstream out; out.imbue(std::locale::classic());
    out << "v1 " << player_ << ' ' << static_cast<int>(difficulty_) << ' ' << seed_;
    for (const auto& b : bouts_) out << ' ' << b.winner << ' ' << static_cast<int>(b.method)
        << ' ' << b.round << ' ' << b.played << ' ' << b.simulated;
    return out.str();
}
bool Tournament::deserialize(const std::string& text) {
    abandon();
    if (text.empty()) return true;
    if (text.find_first_of("\r\n") != std::string::npos) return false;
    std::istringstream in(text); in.imbue(std::locale::classic());
    std::string version; int player = -1, difficulty = 0;
    long long seed = -1;
    if (!(in >> version >> player >> difficulty >> seed) || version != "v1" || seed < 0 ||
        seed > std::numeric_limits<unsigned>::max()) return false;
    Tournament parsed(player, static_cast<Difficulty>(difficulty), static_cast<unsigned>(seed));
    if (!parsed.active()) return false;
    bool pending = false;
    for (int i = 0; i < kBouts; ++i) {
        int winner, method, round, played, simulated;
        if (!(in >> winner >> method >> round >> played >> simulated) ||
            (played != 0 && played != 1) || (simulated != 0 && simulated != 1)) return false;
        if (played) {
            if (pending || !parsed.record(i, winner, static_cast<FinishMethod>(method), round, simulated != 0)) return false;
        } else {
            pending = true;
            if (winner != -1 || method != 0 || round != 0 || simulated != 0) return false;
        }
    }
    in >> std::ws;
    if (!in.eof()) return false;
    *this = parsed; return true;
}
