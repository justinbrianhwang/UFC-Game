#include "AIController.h"
#include "FighterFactory.h"
#include "Match.h"
#include "SimpleControls.h"
#include "FightEnv.h"
#include "ScriptedBots.h"
#include <algorithm>
#include <cmath>
#include <vector>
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

struct Telemetry {
    double exposure = 0, guarding = 0, stamina = 0;
    double attacks = 0, landed = 0, damage = 0;
    double firstKD = 0;
    int kdFights = 0, fights = 0, finalBell = 0, capped = 0;
    double humanExposure = 0, humanGuard = 0, humanStamina = 0, humanAttacks = 0;
    int aiCounters = 0;
    std::array<int, 5> methods{};
    std::array<int, 5> rounds{};
    void add(const Telemetry& t) {
        exposure += t.exposure; guarding += t.guarding; stamina += t.stamina;
        attacks += t.attacks; landed += t.landed; damage += t.damage;
        firstKD += t.firstKD; kdFights += t.kdFights; fights += t.fights;
        finalBell += t.finalBell; capped += t.capped;
        humanExposure += t.humanExposure; humanGuard += t.humanGuard;
        humanStamina += t.humanStamina; humanAttacks += t.humanAttacks;
        aiCounters += t.aiCounters;
        for (std::size_t i = 0; i < methods.size(); ++i) methods[i] += t.methods[i];
        for (std::size_t i = 0; i < rounds.size(); ++i) rounds[i] += t.rounds[i];
    }
};
struct Fight { MatchResult result; double seconds; Telemetry telemetry; };
// Wilson interval for a win-equivalent proportion (draws contribute 0.5).
// Paired corner differences below use seed-level differences, not independent fights.
std::pair<double, double> interval(double successes, int n) {
    if (!n) return {0, 100};
    constexpr double z = 1.96;
    const double p = successes / n, denom = 1 + z * z / n;
    const double centre = (p + z * z / (2 * n)) / denom;
    const double half = z * std::sqrt(p * (1 - p) / n + z * z / (4.0 * n * n)) / denom;
    return {std::max(0.0, 100 * (centre - half)), std::min(100.0, 100 * (centre + half))};
}
struct Paired {
    int n = 0;
    double sum = 0, squares = 0;
    void add(double difference) { ++n; sum += difference; squares += difference * difference; }
    double mean() const { return n ? 100 * sum / n : 0; }
    double half() const {
        return n > 1 ? 196 * std::sqrt(std::max(0.0, squares - sum * sum / n) / (n - 1) / n) : 0;
    }
};
void showRate(const Summary& row) {
    const auto ci = interval(row.points(), row.fights);
    std::cout << row.rate() << "% [" << ci.first << ", " << ci.second << "]";
}
double resultPoint(const MatchResult& r, int side) { return r.over ? (r.winner < 0 ? .5 : r.winner == side ? 1 : 0) : 0; }

// Scripted SIMPLE input, with fixed 18-frame action opportunities (3.33/s).
// Reaction uses delayed observation of a wind-up, not future knowledge of contact.
class HumanBot {
public:
    explicit HumanBot(bool survivor, unsigned seed) : survivor_(survivor), frame_(static_cast<int>(seed % 18)) {}
    FighterCommand update(const Fighter& self, const Fighter& opponent) {
        ++frame_;
        PadState pad;
        const float distance = std::abs(self.getX() - opponent.getX());
        const int toward = opponent.getX() > self.getX() ? 1 : -1;
        const bool windup = opponent.isCounterable();
        if (windup && !wasWindup_) reactionAt_ = frame_ + (survivor_ ? 6 : 15);
        wasWindup_ = windup;
        if (reactionAt_ >= 0 && frame_ >= reactionAt_) {
            guardUntil_ = frame_ + 27;
            reactionAt_ = -1;
            if (survivor_ && self.canAct() && self.getStamina() > 30 && distance < 210 &&
                (opponent.currentAttack().target == Target::Head || opponent.currentAttack().grapple))
                pad.upPressed = true;
        }
        int move = 0;
        if (survivor_) {
            pad.guard = distance < 240; // Drop guard at range to recover at full rate.
            if (distance < 270) move = -toward;
            if (frame_ % 150 == 0 && self.getStamina() > 65 && self.canAct() &&
                opponent.attackPhase() == AttackPhase::Recovery && distance < 155) {
                pad.punch = true; move = 0; pad.guard = false;
            }
        } else {
            pad.guard = frame_ < guardUntil_ || self.getStamina() < 25;
            move = distance > 135 ? toward : distance < 95 ? -toward : 0;
            if (self.getStamina() < 25) move = -toward;
            if (frame_ % 18 == 0 && !pad.guard && self.getStamina() > 25) {
                const int action = (frame_ / 18) % 10;
                move = 0;
                if (action == 6 || action == 9) { pad.kick = true; pad.down = action == 6; }
                else if (action == 8) pad.special = true;
                else { pad.punch = true; pad.down = action == 4; }
            }
        }
        pad.left = move < 0; pad.right = move > 0;
        return controls_.translate(pad, self.getFacing(), dt);
    }
    void started(AttackType attack) { controls_.onAttackStarted(attack); }
    void reset() { controls_.reset(); wasWindup_ = false; reactionAt_ = -1; guardUntil_ = 0; }
private:
    SimpleControls controls_;
    bool survivor_, wasWindup_ = false;
    int frame_, reactionAt_ = -1, guardUntil_ = 0;
};


Fight play(int a, int b, Difficulty da, Difficulty db, unsigned seed, bool reverseSeeds,
           int humanSide = -1, bool survivor = false, bool adaptiveA = false, bool adaptiveB = false,
           int habitBot = -1, bool collectTelemetry = false) {
    // The public API preserves the forward-order controller/contact seed mapping.
    // Swapped streams, mixed adaptation and frame telemetry require the explicit loop.
    if (humanSide < 0 && !reverseSeeds && !collectTelemetry && adaptiveA == adaptiveB) {
        const auto bout = simulateBout(a, b, da, db, seed, adaptiveA, 3, 240);
        MatchResult r; r.over = !bout.capped; r.winner = bout.winnerSide; r.method = bout.method;
        r.endRound = bout.round; r.totalSeconds = bout.seconds;
        return {r, bout.seconds, {}};
    }
    // The statistical corner experiment uses independent contact streams in the
    // two orders, while controller seeds follow their fighters. Exact common-roll
    // reflection is tested separately by logic_tests, not used as a zero-width CI.
    MatchConfig config; config.versus = true; config.seed = seed + (reverseSeeds ? 100000000u : 0u);
    Match match(FighterFactory::create(a), FighterFactory::create(b), config);
    AIController first(match.fighter(0).profile().style, da, seed * 2 + (reverseSeeds ? 2u : 1u));
    AIController second(match.fighter(1).profile().style, db, seed * 2 + (reverseSeeds ? 1u : 2u));
    first.setAdaptive(adaptiveA); second.setAdaptive(adaptiveB);
    HumanBot human(survivor, seed);
    Telemetry telemetry;
    double firstKD = -1;
    for (int frame = 0; frame < 240 * 60 && !match.isOver(); ++frame) {
        FighterCommand ca, cb;
        const bool fighting = match.rounds().phase() == RoundManager::Phase::Fighting;
        if (fighting) {
            ca = humanSide == 0 ? human.update(match.fighter(0), match.fighter(1)) : first.update(match.fighter(0), match.fighter(1), dt);
            cb = humanSide == 1 ? human.update(match.fighter(1), match.fighter(0)) : second.update(match.fighter(1), match.fighter(0), dt);
            if (humanSide >= 0 && habitBot >= 0) {
                auto command = habitCommand(static_cast<HabitBot>(habitBot), match.fighter(humanSide), match.fighter(1 - humanSide), frame);
                (humanSide == 0 ? ca : cb) = command;
            }
        }
        const double before = match.fightSeconds();
        match.update(dt, ca, cb);
        const double elapsed = match.fightSeconds() - before;
        for (int side = 0; side < 2; ++side) {
            telemetry.exposure += elapsed;
            telemetry.guarding += match.fighter(side).isGuarding() ? elapsed : 0;
            telemetry.stamina += match.fighter(side).getStamina() * elapsed;
        }
        if (humanSide >= 0) {
            telemetry.humanExposure += elapsed;
            telemetry.humanGuard += match.fighter(humanSide).isGuarding() ? elapsed : 0;
            telemetry.humanStamina += match.fighter(humanSide).getStamina() * elapsed;
        }
        for (const auto& event : match.drainEvents()) {
            if (event.type == MatchEvent::Type::AttackStarted && event.fighter == humanSide) human.started(event.attack);
            if (event.type == MatchEvent::Type::RoundStart) human.reset();
            if (event.type == MatchEvent::Type::Knockdown && firstKD < 0) firstKD = match.fightSeconds();
        }
    }
    for (int side = 0; side < 2; ++side) {
        telemetry.attacks += match.stats(side).totalStrikes();
        telemetry.landed += match.stats(side).landedStrikes();
        telemetry.damage += match.stats(side).damageDealt();
    }
    if (humanSide >= 0) telemetry.humanAttacks = match.stats(humanSide).totalStrikes();
    if (humanSide >= 0) telemetry.aiCounters = match.stats(1 - humanSide).counterHits();
    const auto& r = match.result();
    telemetry.fights = 1; telemetry.capped = !r.over;
    if (r.over) {
        ++telemetry.methods[static_cast<std::size_t>(r.method) - 1];
        ++telemetry.rounds[static_cast<std::size_t>(r.endRound) - 1];
        // Simultaneous early finishes can be Draw; only the final bell counts here.
        telemetry.finalBell = r.endRound == 3 && r.endTime >= RoundManager::kRoundSeconds - .01f &&
            (r.method == FinishMethod::Decision || r.method == FinishMethod::Draw);
    }
    if (firstKD >= 0) { telemetry.firstKD = firstKD; telemetry.kdFights = 1; }
    return {r, match.fightSeconds(), telemetry};
}
void showTelemetry(const char* label, const Telemetry& t) {
    std::cout << label << " n=" << t.fights << " attacks/min=" << 60 * t.attacks / t.exposure
        << " guard=" << 100 * t.guarding / t.exposure << "% stamina=" << t.stamina / t.exposure
        << " landed/min=" << 60 * t.landed / t.exposure << " damage/min=" << 60 * t.damage / t.exposure
        << " firstKD=";
    if (t.kdFights) std::cout << t.firstKD / t.kdFights << "s";
    else std::cout << "none";
    std::cout << " (n=" << t.kdFights << ")" << " duration=" << t.exposure / (2 * t.fights) << "s\n  methods KO/TKO/SUB/Decision/Draw=";
    for (int i = 0; i < 5; ++i) std::cout << (i ? "/" : "") << t.methods[i];
    std::cout << " rounds 1/2/3=" << t.rounds[0] << '/' << t.rounds[1] << '/' << t.rounds[2];
    // Both corner orders share controller seeds. Count each pair as one
    // independent observation for a conservative final-bell proportion interval.
    const auto ci = interval(t.finalBell * .5, t.fights / 2);
    std::cout << " final-bell=" << t.finalBell << '/' << t.fights << " (" << 100.0 * t.finalBell / t.fights
        << "% [" << ci.first << ", " << ci.second << "]) capped=" << t.capped << '\n';
    if (t.humanExposure > 0)
        std::cout << "  survivor guard=" << 100 * t.humanGuard / t.humanExposure
            << "% stamina=" << t.humanStamina / t.humanExposure
            << " attacks/min=" << 60 * t.humanAttacks / t.humanExposure << '\n';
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

    std::cout << "\nHard mirror corner bias (P1 win-equivalent %, 95% CI; independent seeds swapped)\n";
    Summary corners;
    Paired mirrorClusters;
    for (int a = 0; a < count; ++a) {
        Summary row;
        Paired clusters;
        for (int sample = 0; sample < samples; ++sample) {
            double pairPoints = 0;
            for (int order = 0; order < 2; ++order) {
                const auto f = play(a, a, Difficulty::Hard, Difficulty::Hard,
                    191001u + static_cast<unsigned>(a * 1000 + sample), order != 0);
                row.add(f.result, 0, f.seconds); corners.add(f.result, 0, f.seconds);
                pairPoints += resultPoint(f.result, 0);
            }
            clusters.add(pairPoints * .5); mirrorClusters.add(pairPoints * .5);
        }
        // Seed-pair cluster interval accounts for swapping the same two controllers.
        std::cout << FighterFactory::roster()[a].shortName << " n=" << row.fights << " P1=" << row.rate()
            << "% CI=[" << clusters.mean() - clusters.half() << ", " << clusters.mean() + clusters.half() << "]\n";
    }
    std::cout << "Overall P1=" << corners.rate() << "% CI=[" << mirrorClusters.mean() - mirrorClusters.half()
        << ", " << mirrorClusters.mean() + mirrorClusters.half() << "]\n" << std::flush;
    int capped = total.capped + corners.capped;
    for (const auto& row : ladder) capped += row.capped;

    // 1,600 independent seed pairs: worst-case 95% paired half-width <= 4.91 pp.
    const int humanSamples = quick ? 4 : 200;
    Summary humanCorners[2]; Paired humanDifference;
    std::cout << "Simple human vs Normal, same roster mirrors; 3.33 action opportunities/s, 250ms reaction\n";
    for (int a = 0; a < count; ++a) {
        Summary rows[2]; Paired difference;
        for (int sample = 0; sample < humanSamples; ++sample) {
            double points[2]{};
            for (int side = 0; side < 2; ++side) {
                const auto f = play(a, a, Difficulty::Normal, Difficulty::Normal,
                    291001u + static_cast<unsigned>(a * 1000 + sample), side != 0, side);
                rows[side].add(f.result, side, f.seconds); humanCorners[side].add(f.result, side, f.seconds);
                points[side] = resultPoint(f.result, side); capped += !f.result.over;
            }
            difference.add(points[0] - points[1]); humanDifference.add(points[0] - points[1]);
        }
        std::cout << FighterFactory::roster()[a].shortName << " n/corner=" << rows[0].fights << " left=";
        showRate(rows[0]); std::cout << " right="; showRate(rows[1]);
        std::cout << " delta=" << difference.mean() << "pp CI=[" << difference.mean() - difference.half()
            << ", " << difference.mean() + difference.half() << "]\n" << std::flush;
    }
    std::cout << std::setprecision(2) << "Overall left="; showRate(humanCorners[0]); std::cout << " right="; showRate(humanCorners[1]);
    std::cout << " delta=" << humanDifference.mean() << "pp CI=[" << humanDifference.mean() - humanDifference.half()
        << ", " << humanDifference.mean() + humanDifference.half() << "] pairs=" << humanDifference.n << '\n' << std::setprecision(1);

    const char* levels[]{"Easy", "Normal", "Hard", "Champion"};
    for (bool survivor : {false, true}) {
        std::cout << (survivor ? "Defensive survivor vs AI (both corners)\n" : "AI vs AI at equal difficulty\n");
        for (int d = 0; d < 4; ++d) {
            Telemetry aggregate;
            for (int a = 0; a < count; ++a) for (int sample = 0; sample < samples; ++sample) for (int side = 0; side < 2; ++side) {
                const int b = (a + 1 + sample % 7) % count;
                const auto level = static_cast<Difficulty>(d);
                const auto f = play(side ? b : a, side ? a : b, level, level,
                    391001u + static_cast<unsigned>(a * 1000 + sample), side != 0, survivor ? side : -1, survivor,
                    false, false, -1, true);
                aggregate.add(f.telemetry);
            }
            showTelemetry(levels[d], aggregate); capped += aggregate.capped;
            std::cout << std::flush;
        }
    }
    std::cout << "adaptive vs fixed (Hard, both corners)\n";
    Summary mixed;
    std::array<Summary, 8> adaptiveRoster{};
    for (int a = 0; a < count; ++a) for (int b = a + 1; b < count; ++b)
        for (int sample = 0; sample < samples; ++sample) for (int order = 0; order < 2; ++order) {
            const unsigned seed = 17001u + static_cast<unsigned>((a * 8 + b) * 1000 + sample);
            const auto equal = play(order ? b : a, order ? a : b, Difficulty::Hard, Difficulty::Hard,
                seed, order != 0, -1, false, true, true);
            adaptiveRoster[a].add(equal.result, order, equal.seconds);
            adaptiveRoster[b].add(equal.result, 1 - order, equal.seconds); capped += !equal.result.over;
            // Cross each pairing with both adaptive assignments, so roster identity
            // and corner cannot masquerade as an adaptation benefit.
            for (int adaptiveSide = 0; adaptiveSide < 2; ++adaptiveSide) {
                const auto f = play(order ? b : a, order ? a : b, Difficulty::Hard, Difficulty::Hard,
                    seed, order != 0, -1, false, adaptiveSide == 0, adaptiveSide == 1);
                mixed.add(f.result, adaptiveSide, f.seconds); capped += !f.result.over;
            }
        }
    std::cout << "Adaptive Hard vs fixed Hard n=" << mixed.fights << " win="; showRate(mixed); std::cout << '\n';
    std::cout << "Equal Hard roster: fixed -> adaptive (delta pp)\n";
    for (int a = 0; a < count; ++a)
        std::cout << FighterFactory::roster()[a].shortName << ' ' << overall[a].rate() << " -> "
            << adaptiveRoster[a].rate() << " (" << adaptiveRoster[a].rate() - overall[a].rate() << ")\n";
    const char* bots[]{"masher", "turtle", "high-kicker"};
    for (int bot = 0; bot < 3; ++bot) {
        Summary rows[2]; int counters[2]{}; Paired difference;
        for (int a = 0; a < count; ++a) for (int sample = 0; sample < samples; ++sample) {
            double points[2]{};
            for (int side = 0; side < 2; ++side) for (int adaptive = 0; adaptive < 2; ++adaptive) {
                const auto f = play(a, a, Difficulty::Hard, Difficulty::Hard,
                    491001u + static_cast<unsigned>(a * 1000 + sample), side != 0, side, false,
                    adaptive != 0 && side == 1, adaptive != 0 && side == 0, bot, true);
                rows[adaptive].add(f.result, 1 - side, f.seconds);
                counters[adaptive] += f.telemetry.aiCounters;
                points[adaptive] += resultPoint(f.result, 1 - side) * .5;
                capped += !f.result.over;
            }
            difference.add(points[1] - points[0]);
        }
        std::cout << bots[bot] << " n/variant=" << rows[0].fights << " fixed=" << rows[0].rate()
            << "% adaptive=" << rows[1].rate() << "% delta=" << difference.mean()
            << "pp paired CI=[" << difference.mean() - difference.half() << ", " << difference.mean() + difference.half()
            << "] counters=" << counters[0] << " -> " << counters[1]
            << " duration=" << rows[0].seconds / rows[0].fights << "s -> "
            << rows[1].seconds / rows[1].fights << "s\n" << std::flush;
    }
    if (capped) std::cerr << "ERROR: " << capped << " fights reached the 240s cap.\n";
    return capped ? 1 : 0;
}
