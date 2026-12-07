// Bounded native-AI balance experiment for the Legacy and Advanced rulesets (run separately, never mixed).
//
//   advanced_balance [--seeds N] [--difficulty easy|normal|hard|champion] [--ruleset legacy|advanced|both]
//                    [--cap SECONDS] [--json PATH]
//
// Every ordered roster pairing (8 x 8, both physical sides) x N seeds, both sides driven by the built-in AI
// at the same difficulty (Match spectate mode). Prints and writes: natural completion rate, capped
// matches, win distribution by side and by fighter, finish methods, duration, and (advanced) grappling
// statistics. Nothing is excluded; capped matches are reported, not counted as results.
#include "FighterFactory.h"
#include "Match.h"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {
struct Totals {
    int matches = 0, finished = 0, capped = 0, side0 = 0, side1 = 0, draws = 0;
    std::map<std::string, int> methods;
    double seconds = 0;
    std::vector<int> wins = std::vector<int>(8, 0), bouts = std::vector<int>(8, 0);
    // advanced
    double takedownAttempts = 0, takedowns = 0, clinchEntries = 0, subAttempts = 0, subFinishes = 0, sweeps = 0,
           escapes = 0, standUps = 0, groundStrikes = 0, feints = 0, switches = 0, topSeconds = 0, clinchSeconds = 0,
           refereeBreaks = 0, rejected = 0;
    std::map<std::string, double> positionSeconds;
};
Difficulty parseDifficulty(const std::string& s) {
    if (s == "easy") return Difficulty::Easy;
    if (s == "normal") return Difficulty::Normal;
    if (s == "champion") return Difficulty::Champion;
    return Difficulty::Hard;
}
Totals runAll(Ruleset ruleset, int seeds, Difficulty difficulty, float cap) {
    Totals t;
    const int n = FighterFactory::count();
    for (int a = 0; a < n; ++a)
        for (int b = 0; b < n; ++b)
            for (int s = 1; s <= seeds; ++s) {
                MatchConfig c;
                c.ruleset = ruleset; c.seed = static_cast<unsigned>(1000003u * (a * n + b) + 7919u * s);
                c.spectate = true; c.spectatorDifficulty = difficulty; c.difficulty = difficulty;
                Match m(FighterFactory::create(a), FighterFactory::create(b), c);
                int breaks = 0;
                const int frames = static_cast<int>(std::floor(cap * 60.0f));
                for (int f = 0; f < frames && !m.isOver(); ++f) {
                    m.update(1.0f / 60.0f, FighterCommand{}, FighterCommand{});
                    for (const auto& e : m.drainEvents()) if (e.type == MatchEvent::Type::RefereeBreak) ++breaks;
                }
                ++t.matches; ++t.bouts[a]; ++t.bouts[b];
                if (!m.isOver()) { ++t.capped; continue; }
                ++t.finished;
                const auto& r = m.result();
                t.seconds += r.totalSeconds;
                ++t.methods[toString(r.method)];
                if (r.winner == 0) { ++t.side0; ++t.wins[a]; }
                else if (r.winner == 1) { ++t.side1; ++t.wins[b]; }
                else ++t.draws;
                for (int i = 0; i < 2; ++i) {
                    const auto& g = m.stats(i).grappling();
                    t.takedownAttempts += g.takedownAttempts; t.takedowns += g.takedownsLanded;
                    t.clinchEntries += g.clinchEntries; t.subAttempts += g.submissionAttempts;
                    t.subFinishes += g.submissionFinishes; t.sweeps += g.sweeps; t.escapes += g.escapes;
                    t.standUps += g.standUps; t.groundStrikes += g.groundStrikesLanded; t.feints += g.feints;
                    t.switches += g.stanceSwitches; t.topSeconds += g.groundTopSeconds;
                    t.clinchSeconds += g.clinchControlSeconds; t.rejected += g.rejectedActions;
                    for (int p = 1; p <= 5; ++p) t.positionSeconds[toString(static_cast<GroundPosition>(p))] += g.topSeconds[p];
                }
                t.refereeBreaks += breaks;
            }
    return t;
}
std::string json(const std::string& name, const Totals& t, bool advanced) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(4);
    const double f = t.finished > 0 ? t.finished : 1;
    o << "  \"" << name << "\": {\"matches\": " << t.matches << ", \"finished\": " << t.finished
      << ", \"capped\": " << t.capped << ", \"natural_completion_rate\": " << double(t.finished) / t.matches
      << ", \"side0_wins\": " << t.side0 << ", \"side1_wins\": " << t.side1 << ", \"draws\": " << t.draws
      << ", \"mean_fight_seconds\": " << t.seconds / f << ", \"methods\": {";
    bool first = true;
    for (const auto& [k, v] : t.methods) { o << (first ? "" : ", ") << '"' << k << "\": " << v; first = false; }
    o << "}, \"fighter_win_rate\": [";
    for (int i = 0; i < 8; ++i) o << (i ? ", " : "") << (t.bouts[i] ? double(t.wins[i]) / t.bouts[i] : 0.0);
    o << "]";
    if (advanced) {
        o << ", \"per_finished_match\": {\"takedown_attempts\": " << t.takedownAttempts / f << ", \"takedowns\": " << t.takedowns / f
          << ", \"clinch_entries\": " << t.clinchEntries / f << ", \"submission_attempts\": " << t.subAttempts / f
          << ", \"submission_finishes\": " << t.subFinishes / f << ", \"sweeps\": " << t.sweeps / f
          << ", \"escapes\": " << t.escapes / f << ", \"stand_ups\": " << t.standUps / f
          << ", \"ground_strikes_landed\": " << t.groundStrikes / f << ", \"feints\": " << t.feints / f
          << ", \"stance_switches\": " << t.switches / f << ", \"ground_top_seconds\": " << t.topSeconds / f
          << ", \"clinch_control_seconds\": " << t.clinchSeconds / f << ", \"referee_breaks\": " << t.refereeBreaks / f
          << ", \"rejected_actions\": " << t.rejected / f << ", \"top_seconds_by_position\": {";
        first = true;
        for (const auto& [k, v] : t.positionSeconds) { o << (first ? "" : ", ") << '"' << k << "\": " << v / f; first = false; }
        o << "}}";
    }
    o << "}";
    return o.str();
}
}  // namespace

int main(int argc, char** argv) {
    int seeds = 4;
    std::string difficulty = "hard", which = "both", path;
    float cap = 900.0f;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string k = argv[i], v = argv[i + 1];
        if (k == "--seeds") seeds = std::max(1, std::atoi(v.c_str()));
        else if (k == "--difficulty") difficulty = v;
        else if (k == "--ruleset") which = v;
        else if (k == "--cap") cap = static_cast<float>(std::atof(v.c_str()));
        else if (k == "--json") path = v;
    }
    std::ostringstream out;
    out << "{\n  \"seeds_per_pairing\": " << seeds << ", \"difficulty\": \"" << difficulty << "\", \"cap_seconds\": " << cap
        << ", \"pairings\": 64, \"fighters\": [";
    for (int i = 0; i < FighterFactory::count(); ++i) out << (i ? ", " : "") << '"' << FighterFactory::create(i)->profile().id << '"';
    out << "]";
    if (which == "legacy" || which == "both") out << ",\n" << json("legacy", runAll(Ruleset::Legacy, seeds, parseDifficulty(difficulty), cap), false);
    if (which == "advanced" || which == "both") out << ",\n" << json("advanced", runAll(Ruleset::Advanced, seeds, parseDifficulty(difficulty), cap), true);
    out << "\n}\n";
    std::cout << out.str();
    if (!path.empty()) { std::ofstream f(path, std::ios::binary); f << out.str(); }
    return 0;
}
