#include "AIController.h"
#include "FighterFactory.h"
#include "Match.h"
#include <array>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
constexpr float dt = 1.0f / 60;
struct Summary {
    int fights = 0, wins = 0, draws = 0, finishes = 0, firstRound = 0, capped = 0;
    double seconds = 0;
    double points() const { return wins + .5 * draws; }
    double rate() const { return fights ? 100 * points() / fights : 0; }
    void add(const MatchResult& r, int side, double elapsed) {
        ++fights;
        wins += r.over && r.winner == side;
        draws += r.over && r.winner < 0;
        capped += !r.over;
        const bool finish = r.method == FinishMethod::KO || r.method == FinishMethod::TKO || r.method == FinishMethod::Submission;
        finishes += finish;
        firstRound += finish && r.endRound == 1;
        seconds += elapsed;
    }
};
struct Fight { MatchResult result; double seconds; };
Fight play(int a, int b, Difficulty da, Difficulty db, unsigned seed, bool reverseSeeds) {
    MatchConfig config; config.versus = true; config.seed = seed;
    Match match(FighterFactory::create(a), FighterFactory::create(b), config);
    AIController first(match.fighter(0).profile().style, da, seed * 2 + (reverseSeeds ? 2u : 1u));
    AIController second(match.fighter(1).profile().style, db, seed * 2 + (reverseSeeds ? 1u : 2u));
    double elapsed = 0;
    for (int frame = 0; frame < 240 * 60 && !match.isOver(); ++frame) {
        FighterCommand ca, cb;
        if (match.rounds().phase() == RoundManager::Phase::Fighting) {
            ca = first.update(match.fighter(0), match.fighter(1), dt);
            cb = second.update(match.fighter(1), match.fighter(0), dt);
            elapsed += dt;
        }
        match.update(dt, ca, cb);
        match.drainEvents();
    }
    return {match.result(), elapsed};
}
}

int main(int argc, char** argv) {
    bool quick = false;
    if (argc == 2 && std::string(argv[1]) == "--quick") quick = true;
    else if (argc != 1) { std::cerr << "Usage: balance_sim [--quick]\n"; return 2; }
    const int samples = quick ? 4 : 40; // Per pair per corner order.
    const int count = FighterFactory::count();
    std::array<std::array<Summary, 8>, 8> matrix{};
    std::array<Summary, 8> overall{};
    Summary total;
    std::cout << std::fixed << std::setprecision(1)
              << "Fixed seeds; dt=1/60; " << samples << " seeds per corner order; draws count as half wins.\n"
              << "Hard vs Hard (row win %, excluding mirrors from overall)\n" << std::flush;
    for (int a = 0; a < count; ++a) for (int b = a + 1; b < count; ++b) {
        for (int sample = 0; sample < samples; ++sample) for (int order = 0; order < 2; ++order) {
            const unsigned seed = 17001u + static_cast<unsigned>((a * 8 + b) * 1000 + sample);
            const auto f = play(order ? b : a, order ? a : b, Difficulty::Hard, Difficulty::Hard, seed, order != 0);
            matrix[a][b].add(f.result, order, f.seconds);
            matrix[b][a].add(f.result, 1 - order, f.seconds);
            overall[a].add(f.result, order, f.seconds); overall[b].add(f.result, 1 - order, f.seconds);
            total.add(f.result, 0, f.seconds);
        }
    }
    std::cout << std::setw(13) << "Fighter";
    for (int i = 0; i < count; ++i) std::cout << std::setw(7) << i;
    std::cout << " Overall\n";
    for (int a = 0; a < count; ++a) {
        std::cout << std::setw(13) << FighterFactory::roster()[a].shortName;
        for (int b = 0; b < count; ++b) {
            if (a == b) std::cout << std::setw(7) << "-";
            else std::cout << std::setw(7) << matrix[a][b].rate();
        }
        std::cout << std::setw(8) << overall[a].rate() << '\n';
    }
    std::cout << "Fights=" << total.fights << " finish=" << 100.0 * total.finishes / total.fights
              << "% R1 finish=" << 100.0 * total.firstRound / total.fights << "% average="
              << total.seconds / total.fights << "s capped=" << total.capped << '\n' << std::flush;
    std::array<Summary, 4> ladder{};
    std::cout << "Mirror difficulty vs Normal (both corners)\n" << std::setw(13) << "Fighter"
              << "   Easy Normal   Hard Champion\n";
    for (int a = 0; a < count; ++a) {
        std::cout << std::setw(13) << FighterFactory::roster()[a].shortName;
        for (int d = 0; d < 4; ++d) {
            Summary row;
            for (int sample = 0; sample < samples; ++sample) for (int order = 0; order < 2; ++order) {
                const auto difficulty = static_cast<Difficulty>(d);
                const auto f = play(a, a, order ? Difficulty::Normal : difficulty,
                    order ? difficulty : Difficulty::Normal, 91001u + static_cast<unsigned>(a * 1000 + sample), order != 0);
                row.add(f.result, order, f.seconds); ladder[d].add(f.result, order, f.seconds);
            }
            std::cout << std::setw(d == 3 ? 9 : 7) << row.rate();
        }
        std::cout << '\n' << std::flush;
    }
    std::cout << std::setw(13) << "Overall";
    for (const auto& row : ladder) std::cout << std::setw(7) << row.rate();
    std::cout << "\nHard mirror corner bias (P1 win %, independent seeds swapped between corners)\n";
    Summary corners;
    for (int a = 0; a < count; ++a) {
        Summary row;
        for (int sample = 0; sample < samples; ++sample) for (int order = 0; order < 2; ++order) {
            const auto f = play(a, a, Difficulty::Hard, Difficulty::Hard,
                191001u + static_cast<unsigned>(a * 1000 + sample), order != 0);
            row.add(f.result, 0, f.seconds); corners.add(f.result, 0, f.seconds);
        }
        std::cout << FighterFactory::roster()[a].shortName << '=' << row.rate() << "% ";
    }
    std::cout << "\nP1=" << corners.rate() << "%\n";
    int capped = total.capped + corners.capped;
    for (const auto& row : ladder) capped += row.capped;
    if (capped) std::cerr << "ERROR: " << capped << " fights reached the 240s cap.\n";
    return capped ? 1 : 0;
}
