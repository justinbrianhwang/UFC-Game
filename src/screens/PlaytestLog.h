#pragma once
#include "FighterFactory.h"
#include "Game.h"
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

// Local playtest log: one CSV line per fight (finished, restarted or abandoned) next to the profile,
// so playtest sessions produce real data on fight length and how fights end. Nothing is sent anywhere.
namespace playtest {

inline const char* modeName(GameMode m) {
    switch (m) {
        case GameMode::VsCpu: return "vs_cpu";
        case GameMode::Championship: return "championship";
        case GameMode::Versus: return "versus";
        case GameMode::Training: return "training";
    }
    return "?";
}

inline const char* methodName(FinishMethod m) {
    switch (m) {
        case FinishMethod::KO: return "KO";
        case FinishMethod::TKO: return "TKO";
        case FinishMethod::Submission: return "SUB";
        case FinishMethod::Decision: return "DECISION";
        case FinishMethod::Draw: return "DRAW";
        case FinishMethod::None: break;
    }
    return "NONE";
}

// outcome: "finished", "restarted" (pause -> restart) or "abandoned" (pause -> main menu)
inline void logFight(Game& game, const Match& m, const char* outcome) {
    if (game.options().capture || m.isTraining() || game.profilePath().empty()) return;
    try {
        const auto dir = std::filesystem::u8path(game.profilePath()).parent_path();
        std::filesystem::create_directories(dir);
        const auto path = dir / "playtest_log.csv";
        const bool fresh = !std::filesystem::exists(path);
        std::ofstream out(path, std::ios::app);
        if (!out) return;
        if (fresh)
            out << "time,version,mode,controls,outcome,p1_fighter,p2_fighter,p2_is_cpu,difficulty,rounds,"
                   "winner,method,end_round,fight_seconds,p1_thrown,p1_landed,p1_damage,p1_knockdowns,"
                   "p2_thrown,p2_landed,p2_damage,p2_knockdowns,title_fight\n";
        char when[32];
        std::time_t t = std::time(nullptr);
        std::tm tmv{};
#ifdef _WIN32
        localtime_s(&tmv, &t);
#else
        localtime_r(&t, &tmv);
#endif
        std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tmv);
        const GameSession& s = game.session();
        const MatchResult& r = m.result();
        const bool over = r.over;
        const char* winner = !over ? "" : r.winner == 0 ? "P1" : r.winner == 1 ? (m.isVersus() ? "P2" : "CPU") : "DRAW";
        const ChampionshipLadder& lad = game.profile().championship;
        const bool title = s.championship() && lad.active() && !lad.isChampion() && lad.currentBout().titleFight;
        char line[512];
        const FightStatistics& a = m.stats(0);
        const FightStatistics& b = m.stats(1);
        std::snprintf(line, sizeof(line), "%s,%s,%s,%s,%s,%s,%s,%d,%s,%d,%s,%s,%d,%.1f,%d,%d,%.0f,%d,%d,%d,%.0f,%d,%d\n",
                      when, kGameVersion, modeName(s.mode),
                      m.isVersus() ? "simple" : toString(game.profile().controls), outcome,
                      m.fighter(0).profile().id.c_str(), m.fighter(1).profile().id.c_str(), m.isVersus() ? 0 : 1,
                      m.isVersus() ? "-" : toString(m.difficulty()), m.rounds().maxRounds(), winner,
                      over ? methodName(r.method) : "NONE", m.rounds().round(), m.fightSeconds(),
                      a.totalStrikes(), a.landedStrikes(), a.damageDealt(), a.knockdowns(),
                      b.totalStrikes(), b.landedStrikes(), b.damageDealt(), b.knockdowns(), title ? 1 : 0);
        out << line;
    } catch (...) {
    }
}

}  // namespace playtest
