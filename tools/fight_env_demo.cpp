#include "FightEnv.h"
#include "ScriptedBots.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>

namespace {
void fighterHeader(std::ostream& out, int side) {
    for (const char* name : {"x", "facing", "health", "stamina", "head_damage", "body_damage", "leg_damage",
                             "state", "phase", "attack", "phase_progress", "special_cooldown", "knockdowns"})
        out << ",f" << side << '_' << name;
}
void fighterRow(std::ostream& out, const FighterObservation& f) {
    out << ',' << f.x << ',' << f.facing << ',' << f.health << ',' << f.stamina << ',' << f.headDamage
        << ',' << f.bodyDamage << ',' << f.legDamage << ',' << static_cast<int>(f.state) << ',' << static_cast<int>(f.phase)
        << ',' << static_cast<int>(f.attack) << ',' << f.phaseProgress << ',' << f.specialCooldown << ',' << f.knockdowns;
}
void commandHeader(std::ostream& out, int side) {
    for (const char* name : {"move", "fast_step", "guard", "slip", "duck", "has_attack", "attack", "special"})
        out << ",a" << side << '_' << name;
}
void commandRow(std::ostream& out, const FighterCommand& c) {
    out << ',' << c.moveDir << ',' << c.fastStep << ',' << c.guard << ',' << c.slip << ',' << c.duck
        << ',' << c.hasAttack << ',' << static_cast<int>(c.attack) << ',' << c.special;
}
void eventsRow(std::ostream& out, const std::vector<MatchEvent>& events) {
    out << ",\"";
    bool first = true;
    for (const auto& e : events) {
        if (!first) out << ';';
        first = false;
        out << static_cast<int>(e.type) << '|' << e.fighter << '|' << e.x << '|' << e.y << '|'
            << e.magnitude << '|' << static_cast<int>(e.attack) << '|' << e.heavy << '|';
        for (char c : e.text) {
            if (c == '"') out << '"';
            if (c == '\\' || c == '|' || c == ';') out << '\\';
            if (c == '\n') out << "\\n";
            else if (c == '\r') out << "\\r";
            else out << c;
        }
    }
    out << "\"\n";
}
}
// The trace path may contain non-ASCII characters (e.g. a Korean Windows user folder): on Windows the
// path comes from wmain (UTF-16) because a char** argv would be converted to the ANSI code page.
static int run(const std::filesystem::path& tracePath, const std::string& shownPath) {
    try {
        std::ofstream out(tracePath, std::ios::binary);
        if (!out) { std::cerr << "Cannot open trace path\n"; return 1; }
        out.imbue(std::locale::classic()); out << std::setprecision(std::numeric_limits<float>::max_digits10);
        out << "time"; fighterHeader(out, 0); fighterHeader(out, 1);
        out << ",distance,round,max_rounds,round_time_left,round_phase,over,winner,method,fight_seconds";
        commandHeader(out, 0); commandHeader(out, 1); out << ",events\n";
        MatchConfig config; config.seed = 2100;
        FightEnv env(0, 1, config);
        AIController ai(env.match().fighter(1).profile().style, Difficulty::Hard, 4202);
        ai.setAdaptive(true);
        constexpr float dt = 1.0f / 60;
        int steps = 0;
        while (!env.observe().over && steps < 900 * 60) {
            FighterCommand a, b;
            if (env.observe().roundPhase == RoundManager::Phase::Fighting) {
                a = habitCommand(HabitBot::Masher, env.match().fighter(0), env.match().fighter(1), steps);
                b = ai.update(env.match().fighter(1), env.match().fighter(0), dt);
            }
            const auto result = env.step(a, b); ++steps;
            const auto& o = result.observation;
            out << static_cast<double>(steps) / 60;
            fighterRow(out, o.fighters[0]); fighterRow(out, o.fighters[1]);
            out << ',' << o.distance << ',' << o.round << ',' << o.maxRounds << ',' << o.roundTimeLeft << ','
                << static_cast<int>(o.roundPhase) << ',' << o.over << ',' << o.winner << ','
                << static_cast<int>(o.method) << ',' << o.fightSeconds;
            commandRow(out, a); commandRow(out, b); eventsRow(out, result.events);
        }
        out.flush();
        if (!out) { std::cerr << "Trace write failed\n"; return 1; }
        std::cout << "Wrote " << steps << " steps to " << shownPath << '\n';
        return env.observe().over ? 0 : 1;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) { std::cerr << "Usage: fight_env_demo trace.csv\n"; return 2; }
    const std::filesystem::path path(argv[1]);
    return run(path, path.u8string());
}
#else
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "Usage: fight_env_demo trace.csv\n"; return 2; }
    return run(std::filesystem::u8path(argv[1]), argv[1]);
}
#endif
