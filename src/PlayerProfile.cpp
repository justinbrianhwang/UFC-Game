#include "PlayerProfile.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <system_error>

namespace {
bool validFighter(int fighter) { return fighter >= 0 && fighter < PlayerProfile::kRosterSize; }
bool isFinish(FinishMethod method) {
    return method == FinishMethod::KO || method == FinishMethod::TKO || method == FinishMethod::Submission;
}
bool safeKey(const std::string& key) {
    return !key.empty() && key.size() <= 80 && std::all_of(key.begin(), key.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    });
}
bool validDate(const std::string& date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    for (std::size_t i = 0; i < date.size(); ++i)
        if (i != 4 && i != 7 && (date[i] < '0' || date[i] > '9')) return false;
    const int year = std::stoi(date.substr(0, 4)), month = std::stoi(date.substr(5, 2)), day = std::stoi(date.substr(8, 2));
    const int days[]{31, 28 + (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)), 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return year > 0 && month >= 1 && month <= 12 && day >= 1 && day <= days[month - 1];
}
int addCount(int a, int b) {
    return static_cast<int>(std::min(static_cast<long long>(a) + b,
                                     static_cast<long long>(std::numeric_limits<int>::max())));
}
std::string trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}
template<class... Values>
bool parse(const std::string& text, Values&... values) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    if (!(in >> ... >> values)) return false;
    in >> std::ws;
    return in.eof();
}
int total(const std::array<FighterCareer, PlayerProfile::kRosterSize>& careers, int FighterCareer::*field) {
    int value = 0;
    for (const auto& career : careers) value = addCount(value, career.*field);
    return value;
}
}

ProgressGain PlayerProfile::recordFight(const FightReport& report) {
    if (!validFighter(report.fighter) || !validFighter(report.opponent)) return {};
    ProgressGain gain;
    gain.levelBefore = level(report.fighter);
    gain.xp = xpFor(report);
    auto& record = careers_[static_cast<std::size_t>(report.fighter)];
    record.fights = addCount(record.fights, 1);
    if (report.outcome > 0) record.wins = addCount(record.wins, 1);
    else if (report.outcome < 0) record.losses = addCount(record.losses, 1);
    else record.draws = addCount(record.draws, 1);
    if (report.outcome > 0 && isFinish(report.method)) record.finishes = addCount(record.finishes, 1);
    if (report.outcome > 0 && (report.method == FinishMethod::KO || report.method == FinishMethod::TKO))
        knockoutWins_ = addCount(knockoutWins_, 1);
    record.xp = addCount(record.xp, gain.xp);
    if (report.stats) {
        record.strikesThrown = addCount(record.strikesThrown, report.stats->totalStrikes());
        record.strikesLanded = addCount(record.strikesLanded, report.stats->landedStrikes());
        record.knockdowns = addCount(record.knockdowns, report.stats->knockdowns());
        record.damage = static_cast<float>(std::min(static_cast<double>(record.damage) + report.stats->damageDealt(),
                                                   static_cast<double>(std::numeric_limits<float>::max())));
    }
    history_.push_front({report.fighter, report.opponent, report.outcome, report.method, report.round,
                         report.difficulty, report.championship, report.titleFight,
                         std::isfinite(report.seconds) ? std::max(0.0f, report.seconds) : 0.0f});
    if (history_.size() > kHistorySize) history_.pop_back();
    gain.levelAfter = level(report.fighter);
    return gain;
}
void PlayerProfile::recordTitle(int fighter) {
    if (validFighter(fighter)) {
        auto& titles = careers_[static_cast<std::size_t>(fighter)].titles;
        titles = addCount(titles, 1);
    }
}
void PlayerProfile::resetRecords() {
    careers_ = {};
    history_.clear();
    versusMatches_ = 0;
    tournamentWins_ = knockoutWins_ = 0;
    achievements_.clear(); tournament.abandon();
    championship.abandon();
}
const FighterCareer& PlayerProfile::career(int fighter) const {
    static const FighterCareer empty;
    return validFighter(fighter) ? careers_[static_cast<std::size_t>(fighter)] : empty;
}
int PlayerProfile::totalFights() const { return total(careers_, &FighterCareer::fights); }
int PlayerProfile::totalWins() const { return total(careers_, &FighterCareer::wins); }
int PlayerProfile::totalLosses() const { return total(careers_, &FighterCareer::losses); }
int PlayerProfile::totalDraws() const { return total(careers_, &FighterCareer::draws); }
int PlayerProfile::totalFinishes() const { return total(careers_, &FighterCareer::finishes); }
int PlayerProfile::totalTitles() const { return total(careers_, &FighterCareer::titles); }
float PlayerProfile::averageFightSeconds() const {
    double seconds = 0;
    for (const auto& entry : history_) seconds += entry.seconds;
    return history_.empty() ? 0.0f : static_cast<float>(seconds / history_.size());
}
int PlayerProfile::decisionsInHistory() const {
    return static_cast<int>(std::count_if(history_.begin(), history_.end(), [](const FightHistoryEntry& entry) {
        return entry.method == FinishMethod::Decision || entry.method == FinishMethod::Draw;
    }));
}

int PlayerProfile::xpForLevel(int value) const {
    value = std::clamp(value, 1, kMaxLevel);
    return 75 * value * (value - 1);
}
int PlayerProfile::level(int fighter) const {
    int value = 1;
    while (value < kMaxLevel && career(fighter).xp >= xpForLevel(value + 1)) ++value;
    return value;
}
float PlayerProfile::levelProgress(int fighter) const {
    const int value = level(fighter);
    if (value == kMaxLevel) return 1.0f;
    return std::clamp(static_cast<float>(career(fighter).xp - xpForLevel(value)) /
                      static_cast<float>(xpForLevel(value + 1) - xpForLevel(value)), 0.0f, 1.0f);
}
float PlayerProfile::staminaRegenBonus(int fighter) const { return .01f * static_cast<float>(level(fighter) - 1); }
const char* PlayerProfile::rankName(int value) {
    static constexpr const char* names[]{"ROOKIE", "AMATEUR", "PROSPECT", "REGIONAL CHAMP", "CONTENDER",
                                         "RANKED", "TOP FIVE", "ELITE", "TITLE CONTENDER", "LEGEND"};
    return names[std::clamp(value, 1, kMaxLevel) - 1];
}
int PlayerProfile::xpFor(const FightReport& report) {
    int xp = report.outcome > 0 ? 100 : report.outcome == 0 ? 60 : 40;
    if (report.outcome > 0 && isFinish(report.method)) xp += 50;
    if (report.stats) xp += std::clamp(report.stats->landedStrikes(), 0, 60);
    if (report.outcome > 0 && report.titleFight) xp += 100;
    constexpr float factors[]{.75f, 1.0f, 1.25f, 1.5f};
    return static_cast<int>(std::lround(static_cast<float>(xp) * factors[std::clamp(static_cast<int>(report.difficulty), 0, 3)]));
}

std::string PlayerProfile::serialize() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    out << "version=1\ncontrols=" << (controls == ControlScheme::Pro ? "pro" : "simple")
        << "\nmusic_muted=" << (musicMuted ? 1 : 0) << "\nversus=" << versusMatches_ << '\n';
    out << "adaptive_ai=" << (adaptiveAI ? 1 : 0) << '\n';
    if (ruleset == Ruleset::Advanced) out << "ruleset=advanced\n";   // absent = classic (files of 2.3.0 unchanged)
    if (commentary != 1) out << "commentary=" << commentary << '\n';  // absent = normal
    if (highlight != 1) out << "highlight=" << highlight << '\n';     // absent = short
    for (int i = 0; i < kRosterSize; ++i) {
        const auto& c = careers_[static_cast<std::size_t>(i)];
        out << "career." << i << '=' << c.fights << ' ' << c.wins << ' ' << c.losses << ' ' << c.draws
            << ' ' << c.finishes << ' ' << c.titles << ' ' << c.xp << ' ' << c.strikesThrown
            << ' ' << c.strikesLanded << ' ' << c.knockdowns << ' ' << c.damage << '\n';
    }
    for (const auto& h : history_)
        out << "history=" << h.fighter << ' ' << h.opponent << ' ' << h.outcome << ' '
            << static_cast<int>(h.method) << ' ' << h.round << ' ' << static_cast<int>(h.difficulty)
            << ' ' << (h.championship ? 1 : 0) << ' ' << (h.titleFight ? 1 : 0) << ' ' << h.seconds << '\n';
    out << "championship=" << championship.serialize() << '\n';
    out << "tournament=" << tournament.serialize() << "\ntournament_wins=" << tournamentWins_
        << "\nknockout_wins=" << knockoutWins_ << '\n';
    for (const auto& entry : achievements_) out << "achievement." << entry.first << '=' << entry.second << '\n';
    for (const auto& entry : keyBindings)
        if (safeKey(entry.first)) out << "bind." << entry.first << '=' << entry.second << '\n';
    return out.str();
}

bool PlayerProfile::deserialize(const std::string& text) {
    *this = PlayerProfile{};
    std::istringstream lines(text);
    lines.imbue(std::locale::classic());
    std::string line;
    // Serialized records always end in a newline. Without a checksum, a cut at
    // a complete record boundary is indistinguishable from an older short file.
    bool valid = !text.empty() && text.back() == '\n';
    bool versionSeen = false;
    for (unsigned char c : text)
        if ((c < 32 && c != '\n' && c != '\r' && c != '\t') || c >= 127) valid = false;
    while (std::getline(lines, line)) {
        line = trim(line);
        if (line.empty()) continue;
        const auto equals = line.find('=');
        if (equals == std::string::npos) { valid = false; continue; }
        const auto key = trim(line.substr(0, equals));
        const auto value = trim(line.substr(equals + 1));
        bool ok = true;
        if (key.empty()) ok = false;
        else if (key == "version") {
            versionSeen = true;
            int version = 0;
            ok = parse(value, version) && version == 1;
        } else if (key == "controls") {
            if (value == "simple") controls = ControlScheme::Simple;
            else if (value == "pro") controls = ControlScheme::Pro;
            else ok = false;
        } else if (key == "music_muted") {
            int muted = 0;
            ok = parse(value, muted) && (muted == 0 || muted == 1);
            if (ok) musicMuted = muted != 0;
        } else if (key == "ruleset") {
            if (value == "advanced") ruleset = Ruleset::Advanced;
            else if (value == "legacy") ruleset = Ruleset::Legacy;
            else ok = false;
        } else if (key == "commentary" || key == "highlight") {
            int level = 0;
            ok = parse(value, level) && level >= 0 && level <= 2;
            if (ok) (key == "commentary" ? commentary : highlight) = level;
        } else if (key == "adaptive_ai") {
            int enabled = 0;
            ok = parse(value, enabled) && (enabled == 0 || enabled == 1);
            if (ok) adaptiveAI = enabled != 0;
        } else if (key == "versus") {
            int matches = 0;
            ok = parse(value, matches) && matches >= 0;
            if (ok) versusMatches_ = matches;
        } else if (key.compare(0, 7, "career.") == 0) {
            int index = 0;
            FighterCareer c;
            ok = parse(key.substr(7), index) && validFighter(index) &&
                parse(value, c.fights, c.wins, c.losses, c.draws, c.finishes, c.titles, c.xp,
                      c.strikesThrown, c.strikesLanded, c.knockdowns, c.damage) &&
                c.fights >= 0 && c.wins >= 0 && c.losses >= 0 && c.draws >= 0 && c.finishes >= 0 &&
                c.titles >= 0 && c.xp >= 0 && c.strikesThrown >= 0 && c.strikesLanded >= 0 &&
                c.knockdowns >= 0 && std::isfinite(c.damage) && c.damage >= 0;
            if (ok) careers_[static_cast<std::size_t>(index)] = c;
        } else if (key == "history") {
            FightHistoryEntry h;
            int method = 0, difficulty = 0, ladder = 0, title = 0;
            ok = (parse(value, h.fighter, h.opponent, h.outcome, method, h.round, difficulty, ladder, title, h.seconds) ||
                  parse(value, h.fighter, h.opponent, h.outcome, method, h.round, difficulty, ladder, title)) &&
                std::isfinite(h.seconds) && h.seconds >= 0 &&
                validFighter(h.fighter) && validFighter(h.opponent) && h.outcome >= -1 && h.outcome <= 1 &&
                method >= 0 && method <= static_cast<int>(FinishMethod::Draw) && h.round >= 1 && h.round <= 5 &&
                difficulty >= 0 && difficulty <= 3 && (ladder == 0 || ladder == 1) && (title == 0 || title == 1);
            if (ok && history_.size() < kHistorySize) {
                h.method = static_cast<FinishMethod>(method);
                h.difficulty = static_cast<Difficulty>(difficulty);
                h.championship = ladder != 0;
                h.titleFight = title != 0;
                history_.push_back(h);
            }
        } else if (key == "championship") {
            ChampionshipLadder ladder;
            ok = ladder.deserialize(value);
            if (ok) championship = ladder;
        } else if (key == "tournament") {
            ok = tournament.deserialize(value);
        } else if (key == "tournament_wins" || key == "knockout_wins") {
            int count = 0;
            ok = parse(value, count) && count >= 0;
            if (ok) (key == "tournament_wins" ? tournamentWins_ : knockoutWins_) = count;
        } else if (key.compare(0, 12, "achievement.") == 0) {
            const auto id = key.substr(12);
            ok = safeKey(id) && validDate(value);
            if (ok) achievements_[id] = value;
        } else if (key.compare(0, 5, "bind.") == 0) {
            int code = 0;
            const auto name = key.substr(5);
            ok = safeKey(name) && parse(value, code);
            if (ok) keyBindings[name] = code;
        }
        if (!ok) valid = false;
    }
    return valid && versionSeen;
}

const std::vector<AchievementDef>& achievementList() {
    static const std::vector<AchievementDef> list{
        {"first_win", "FIRST BLOOD", "Win your first fight against the computer"},
        {"ko_artist", "KO ARTIST", "Win 10 fights by KO or TKO"},
        {"flawless", "FLAWLESS", "Win taking less than 10 HP damage"},
        {"comeback", "COMEBACK", "Win after being knocked down"},
        {"combo_master", "COMBO MASTER", "Land a five-hit combo"},
        {"untouchable", "UNTOUCHABLE", "Make three perfect dodges in one fight"},
        {"counter_puncher", "COUNTER PUNCHER", "Land five counter hits in one fight"},
        {"go_the_distance", "GO THE DISTANCE", "Win by decision"},
        {"five_round_war", "FIVE ROUND WAR", "Win a five-round title fight by decision"},
        {"champion", "CHAMPION", "Win the championship"},
        {"tournament_winner", "TOURNAMENT WINNER", "Win an eight-fighter tournament"},
        {"globetrotter", "GLOBETROTTER", "Win with all eight fighters"},
        {"legend", "LEGEND", "Reach mastery level 10 with any fighter"},
        {"giant_killer", "GIANT KILLER", "Beat Champion difficulty"},
        {"outsmart", "OUTSMART", "Beat an adaptive opponent on Hard or Champion"},
        {"rival_night", "RIVAL NIGHT", "Play 10 local versus matches"},
        {"sharpshooter", "SHARPSHOOTER", "Reach 70 percent accuracy with at least 20 attempts"},
        {"leg_kicker", "LEG KICKER", "Land 15 leg strikes in one fight"},
        {"specialist", "SPECIALIST", "Use three specials in one win"},
        {"spectator", "SPECTATOR", "Watch an exhibition to the end"}
    };
    return list;
}
void PlayerProfile::recordTournamentWin(int fighter) {
    if (validFighter(fighter)) tournamentWins_ = addCount(tournamentWins_, 1);
}
std::vector<std::string> PlayerProfile::evaluateAchievements(const AchievementContext& context) {
    const auto* report = context.report;
    const auto* stats = context.own ? context.own : report ? report->stats : nullptr;
    const bool human = !context.spectated;
    const bool win = human && !context.versus && report && validFighter(report->fighter) &&
        validFighter(report->opponent) && report->outcome > 0;
    const bool decision = win && report->method == FinishMethod::Decision;
    bool allFighters = true, legend = false;
    for (int i = 0; i < kRosterSize; ++i) {
        allFighters = allFighters && career(i).wins > 0;
        legend = legend || level(i) == kMaxLevel;
    }
    const bool conditions[]{
        totalWins() > 0 || win, knockoutWins_ >= 10,
        win && stats && stats->damageTaken() < 10, win && context.knockdownsSuffered > 0,
        human && stats && stats->longestCombo() >= 5,
        human && stats && stats->perfectDodges() >= 3,
        human && stats && stats->counterHits() >= 5,
        decision, decision && report->titleFight && report->round == 5,
        context.championshipWon || totalTitles() > 0,
        context.tournamentWon || tournamentWins_ > 0,
        allFighters, legend, win && report->difficulty == Difficulty::Champion,
        win && context.adaptiveOpponent && report->difficulty >= Difficulty::Hard,
        versusMatches_ >= 10,
        human && stats && stats->totalStrikes() >= 20 && stats->accuracy() >= 70,
        human && stats && stats->legStrikes() >= 15,
        win && stats && stats->specialMoves() >= 3, context.spectated
    };
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    std::ostringstream date; date.imbue(std::locale::classic()); date << std::put_time(&local, "%Y-%m-%d");
    std::vector<std::string> unlocked;
    const auto& list = achievementList();
    for (std::size_t i = 0; i < list.size(); ++i) if (conditions[i] && !isUnlocked(list[i].id)) {
        achievements_[list[i].id] = date.str(); unlocked.push_back(list[i].id);
    }
    return unlocked;
}

bool PlayerProfile::save(const std::string& path) const {
    try {
        const auto target = std::filesystem::u8path(path);
        const auto temporary = std::filesystem::u8path(path + ".tmp");
        if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path());
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            if (!out) return false;
            out << serialize();
            out.flush();
            if (!out) return false;
            out.close();
            if (!out) return false;
        }
        std::error_code error;
        const auto backup = std::filesystem::u8path(path + ".bak");
        const bool existed = std::filesystem::exists(target);
        if (existed) {
            std::filesystem::copy_file(target, backup, std::filesystem::copy_options::overwrite_existing, error);
            if (error) return false;
        }
        std::filesystem::rename(temporary, target, error);
        if (error && existed && std::filesystem::is_regular_file(target)) {
            std::filesystem::remove(target, error);
            if (!error) std::filesystem::rename(temporary, target, error);
        }
        return !error;
    } catch (...) { return false; }
}
bool PlayerProfile::load(const std::string& path) {
    loadedFromBackup_ = false;
    quarantined_.clear();
    loadStatus_ = ProfileLoadStatus::NoFile;
    std::vector<std::filesystem::path> damaged;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto file = std::filesystem::u8path(path + (attempt ? ".bak" : ""));
        std::error_code error;
        const bool exists = std::filesystem::exists(file, error);
        if (!exists && !error) continue;
        damaged.push_back(file);
        try {
            PlayerProfile parsed;
            std::ifstream in(file, std::ios::binary);
            if (!in) continue;
            std::ostringstream contents;
            contents << in.rdbuf();
            if (in.bad() || contents.bad() || contents.str().empty() || !parsed.deserialize(contents.str())) continue;
            parsed.loadedFromBackup_ = attempt != 0;
            parsed.loadStatus_ = attempt ? ProfileLoadStatus::RestoredFromBackup : ProfileLoadStatus::Loaded;
            *this = std::move(parsed);
            return true;
        } catch (...) { /* An existing unreadable file is damaged too. */ }
    }
    if (damaged.empty()) return false;
    *this = PlayerProfile{}; // Corruption resets settings as well as records.
    loadStatus_ = ProfileLoadStatus::Corrupt;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    std::ostringstream stamp;
    stamp << std::put_time(&local, "%Y%m%d-%H%M%S");
    for (const auto& file : damaged) {
        try {
            const std::string base = file.u8string() + ".corrupt-" + stamp.str();
            auto destination = std::filesystem::u8path(base);
            std::error_code error;
            for (int suffix = 2; std::filesystem::exists(destination, error) && !error; ++suffix)
                destination = std::filesystem::u8path(base + "-" + std::to_string(suffix));
            if (error) continue;
            std::filesystem::rename(file, destination, error);
            if (!error) quarantined_.push_back(destination.u8string());
        } catch (...) { /* Preserve Corrupt and continue with the other file. */ }
    }
    return false;
}
std::string PlayerProfile::defaultPath() {
#ifdef _WIN32
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4996)
#endif
    const wchar_t* base = _wgetenv(L"APPDATA");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (base && *base) return (std::filesystem::path(base) / L"UFC_Championship" / L"profile.txt").u8string();
#else
    const char* base = std::getenv("XDG_DATA_HOME");
    if (base && *base) return (std::filesystem::u8path(base) / "UFC_Championship" / "profile.txt").u8string();
    base = std::getenv("HOME");
    if (base && *base) return (std::filesystem::u8path(base) / ".local" / "share" / "UFC_Championship" / "profile.txt").u8string();
#endif
    return "profile.txt";
}
