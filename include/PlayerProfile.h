#pragma once
#include "Championship.h"
#include "Tournament.h"
#include <map>
#include "FightStatistics.h"
#include "Types.h"
#include <array>
#include <deque>
#include <string>
#include <vector>

// Career numbers for one roster fighter (only fights the human plays against the computer).
struct FighterCareer {
    int fights = 0, wins = 0, losses = 0, draws = 0;
    int finishes = 0;          // wins by KO / TKO / submission
    int titles = 0;            // championship runs completed with this fighter
    int xp = 0;                // mastery experience (never decreases)
    int strikesThrown = 0, strikesLanded = 0, knockdowns = 0;
    float damage = 0.0f;
};

// One line of the fight history shown on the records screen.
struct FightHistoryEntry {
    int fighter = 0, opponent = 0;     // roster indices
    int outcome = 0;                   // +1 win, 0 draw, -1 loss
    FinishMethod method = FinishMethod::None;
    int round = 1;
    Difficulty difficulty = Difficulty::Normal;
    bool championship = false;
    bool titleFight = false;
    float seconds = 0.0f;              // fight time actually fought (all rounds, excl. intros/breaks)
};

// Everything the result screen passes in after a fight against the computer.
struct FightReport {
    int fighter = 0, opponent = 0;
    int outcome = 0;                   // +1 win, 0 draw, -1 loss
    FinishMethod method = FinishMethod::None;
    int round = 1;
    Difficulty difficulty = Difficulty::Normal;
    bool championship = false;
    bool titleFight = false;
    float seconds = 0.0f;                     // fight time actually fought (see FightHistoryEntry)
    const FightStatistics* stats = nullptr;   // the human player's statistics (may be null)
};

// Achievements ------------------------------------------------------------------------------
struct AchievementDef {
    const char* id;            // stable key saved in the profile, e.g. "first_win"
    const char* title;         // "FIRST BLOOD"
    const char* description;   // "Win your first fight"
};
// The fixed list (about 20), in display order.
const std::vector<AchievementDef>& achievementList();

// Everything evaluateAchievements() may look at after a fight. Pointers may be null.
struct AchievementContext {
    const FightReport* report = nullptr;        // fights vs the computer (null for versus/spectate)
    const FightStatistics* own = nullptr;       // the human's statistics
    const FightStatistics* opponent = nullptr;
    int knockdownsSuffered = 0;                 // by the human in this fight
    bool versus = false;                        // local 2-player fight
    bool adaptiveOpponent = false;              // the computer used the adaptive layer
    bool championshipWon = false;               // this fight won the title
    bool tournamentWon = false;                 // this fight won a tournament final
    bool spectated = false;                     // an exhibition / spectated bout was watched to the end
};

// Outcome of the last load() call.
enum class ProfileLoadStatus {
    NotLoaded,           // load() not called yet
    NoFile,              // neither the file nor its backup exists: a new profile (normal first start)
    Loaded,              // main file read
    RestoredFromBackup,  // main file missing/damaged, backup used
    Corrupt,             // files exist but none could be read: started fresh, damaged files quarantined
};

// What recordFight() changed (for the result screen's "+120 XP / LEVEL UP" animation).
struct ProgressGain {
    int xp = 0;
    int levelBefore = 1, levelAfter = 1;
    bool leveledUp() const { return levelAfter > levelBefore; }
};

// Player profile: settings, career record, per-fighter mastery, fight history and the
// championship run in progress. Plain text key=value file; unknown keys are ignored so the
// format can grow.
//
// Mastery: XP per fight = base (win 100 / draw 60 / loss 40) + 50 for a KO/TKO/submission win
// + 1 per landed strike (max 60) + 100 for winning a title fight, all multiplied by the difficulty
// factor (Easy 0.75, Normal 1.0, Hard 1.25, Champion 1.5) and rounded. Level L (1..kMaxLevel)
// needs a total of 75 * L * (L - 1) XP (L2 = 150, L3 = 450, ... L10 = 6750).
// Growth: each level above 1 gives +1 % stamina recovery in fights against the computer
// (staminaRegenBonus), never in local versus.
class PlayerProfile {
public:
    static constexpr int kRosterSize = 8;
    static constexpr int kMaxLevel = 10;
    static constexpr int kHistorySize = 12;

    // ---- settings
    ControlScheme controls = ControlScheme::Simple;
    bool musicMuted = false;
    Ruleset ruleset = Ruleset::Legacy;   // fight rules for every offline mode (saved as ruleset=advanced only when set)
    bool adaptiveAI = true;     // the computer learns the player's habits during a fight (saved as adaptive_ai=0/1)
    int commentary = 1;         // 0 off, 1 normal, 2 frequent (saved only when not 1)
    int highlight = 1;          // finishing replay: 0 off, 1 short (1.8 s of fight), 2 long (3.6 s) (saved only when not 1)

    // ---- records
    ProgressGain recordFight(const FightReport& report);   // updates career, totals and history
    void recordVersusMatch() { ++versusMatches_; }
    void recordTitle(int fighter);                          // championship run completed
    void resetRecords();                                    // keeps settings

    const FighterCareer& career(int fighter) const;
    int totalFights() const;
    int totalWins() const;
    int totalLosses() const;
    int totalDraws() const;
    int totalFinishes() const;
    int totalTitles() const;
    int versusMatches() const { return versusMatches_; }
    const std::deque<FightHistoryEntry>& history() const { return history_; }   // newest first

    // ---- mastery
    int level(int fighter) const;
    float levelProgress(int fighter) const;    // 0..1 toward the next level (1 at max level)
    int xpForLevel(int level) const;           // total XP needed to reach `level`
    float staminaRegenBonus(int fighter) const; // 0.0 .. 0.09
    static const char* rankName(int level);    // "ROOKIE" .. "LEGEND"
    static int xpFor(const FightReport& report);

    // ---- championship run in progress (saved with the profile)
    ChampionshipLadder championship;
    // ---- tournament in progress (saved with the profile)
    Tournament tournament;
    void recordTournamentWin(int fighter);      // ++tournamentWins (total)
    int tournamentWins() const { return tournamentWins_; }

    // ---- achievements
    // Unlocks every achievement whose condition holds now (context + accumulated profile data) and
    // returns the ids unlocked by THIS call (for the result-screen toast).
    std::vector<std::string> evaluateAchievements(const AchievementContext& context);
    bool isUnlocked(const std::string& id) const { return achievements_.count(id) != 0; }
    int unlockedCount() const { return static_cast<int>(achievements_.size()); }
    const std::map<std::string, std::string>& unlockedAchievements() const { return achievements_; }  // id -> date "YYYY-MM-DD"

    // ---- key bindings (front-end action name -> key code; empty = defaults). Saved as bind.<name>=<code>.
    std::map<std::string, int> keyBindings;

    // ---- persistence
    std::string serialize() const;
    bool deserialize(const std::string& text);  // false on garbage; keeps whatever parsed
    // Crash-safe save: writes `path.tmp`, keeps the previous good file as `path.bak`, then moves the
    // new file into place. Creates parent directories. At every moment either `path` or `path.bak`
    // holds a complete profile.
    bool save(const std::string& path) const;
    // Loads `path`; if it is missing, unreadable or corrupt, falls back to `path.bak`.
    // Returns false (profile unchanged) only when neither can be read.
    // When files exist but none can be read (status Corrupt), every damaged file is first moved to
    // `<file>.corrupt-YYYYMMDD-HHMMSS` so a later save() can never overwrite the only copy;
    // quarantinedFiles() lists the new names (UTF-8) for the user-facing notice.
    bool load(const std::string& path);
    bool loadedFromBackup() const { return loadedFromBackup_; }
    ProfileLoadStatus loadStatus() const { return loadStatus_; }
    const std::vector<std::string>& quarantinedFiles() const { return quarantined_; }

    // Aggregates over the stored history (newest kHistorySize fights), for the records screen.
    float averageFightSeconds() const;          // 0 when no history
    int decisionsInHistory() const;             // fights in history that went the distance (Decision/Draw)
    // %APPDATA%/UFC_Championship/profile.txt on Windows,
    // $XDG_DATA_HOME (or ~/.local/share)/UFC_Championship/profile.txt elsewhere,
    // "profile.txt" if neither can be determined.
    static std::string defaultPath();

private:
    std::array<FighterCareer, kRosterSize> careers_{};
    std::deque<FightHistoryEntry> history_;
    int versusMatches_ = 0;
    int tournamentWins_ = 0;
    int knockoutWins_ = 0; // Lifetime KO/TKO wins; submissions remain in career.finishes.
    std::map<std::string, std::string> achievements_;
    bool loadedFromBackup_ = false;
    ProfileLoadStatus loadStatus_ = ProfileLoadStatus::NotLoaded;
    std::vector<std::string> quarantined_;
};
