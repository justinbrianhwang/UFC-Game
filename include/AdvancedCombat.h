#pragma once
// Advanced ruleset: shared grappling state, rule constants and the public advanced observation.
// Only used when MatchConfig::ruleset == Ruleset::Advanced; the Legacy ruleset never touches it.
// The transition table and every formula below are documented in docs/COMBAT_STATE_MACHINE.md.
// NOTE: like Types.h this header must not include raylib.

#include "Types.h"
#include <array>
#include <cstdint>

enum class CombatPosition { Standing, Clinch, Ground };
enum class GroundPosition { None, FullGuard, HalfGuard, SideControl, Mount, BackControl };
enum class SubmissionKind { None, Choke, Armbar };

const char* toString(CombatPosition p);
const char* toString(GroundPosition p);
const char* toString(SubmissionKind k);

// All tunable numbers of the advanced rules in one place (versioned with the ruleset).
namespace adv {
inline constexpr int kRulesetVersion = 1;            // "advanced-1"

// stance
inline constexpr float kStanceSwitchSeconds = 0.30f;
inline constexpr float kStanceSwitchStamina = 4.0f;
inline constexpr float kStanceSwitchDamageTaken = 1.15f;  // damage multiplier while switching
inline constexpr float kOpenStanceRearBonus = 1.08f;      // rear-side technique, opposite stances
inline constexpr float kClosedStanceLeadBonus = 1.06f;    // lead-side technique, same stances

// feints
inline constexpr float kFeintStartup = 0.18f;   // looks like the technique's startup (capped)
inline constexpr float kFeintRecovery = 0.12f;
inline constexpr float kFeintStamina = 2.0f;     // + kFeintChainStamina per recent feint
inline constexpr float kFeintChainStamina = 2.0f;
inline constexpr float kFeintChainWindow = 1.0f; // feints closer than this count as a chain
inline constexpr float kFeintCooldown = 0.35f;

// clinch
inline constexpr float kClinchEntryRange = 150.0f;   // start distance (px between centres)
inline constexpr float kClinchEntrySeconds = 0.25f;
inline constexpr float kClinchFailRecovery = 0.35f;
inline constexpr float kClinchGap = 90.0f;           // distance kept while tied up / on the ground
inline constexpr float kClinchControlRate = 0.5f;    // control change per second at ratio 1
inline constexpr float kClinchDriveSpeed = 60.0f;    // px/s the controller can walk the pair
inline constexpr float kDisengageRate = 0.9f;
inline constexpr float kSeparationGap = 220.0f;      // distance after a break / stand-up
inline constexpr float kClinchStalemate = 12.0f;     // referee break after this many quiet seconds

// takedowns
inline constexpr float kTakedownRange = 170.0f;
inline constexpr float kTakedownSeconds = 0.45f;
inline constexpr float kTakedownFromClinchSeconds = 0.35f;
inline constexpr float kTakedownStamina = 10.0f;
inline constexpr float kTakedownFailStamina = 8.0f;
inline constexpr float kTakedownFailRecovery = 0.5f;
inline constexpr float kSprawlBonus = 1.7f;
inline constexpr float kWallSupportBonus = 1.15f;    // defender's back near the cage
inline constexpr float kStrongTakedownMargin = 1.3f; // attacker/defender score ratio for half guard

// ground
inline constexpr float kAdvanceRate = 0.40f;     // top: full -> half -> side -> mount -> back
inline constexpr float kEscapeRate = 0.38f;      // bottom: back/mount/side -> half -> full
inline constexpr float kBottomStandRate = 0.30f;
inline constexpr float kTopStandRate = 0.80f;
inline constexpr float kWallWalkBonus = 1.6f;    // bottom stand-up near the cage
inline constexpr float kControlResist = 0.35f;   // opponent's held Control reduces progress (per s)
inline constexpr float kPassiveResist = 0.08f;   // resistance without an opposing action
inline constexpr float kHeldStaminaPerSecond = 4.0f;
inline constexpr float kControlStaminaPerSecond = 2.0f;
inline constexpr float kSweepSeconds = 0.50f;
inline constexpr float kSweepFailStamina = 6.0f;
inline constexpr float kSweepFailTopProgress = 0.25f;
inline constexpr float kGroundStrikeSeconds = 0.22f;
inline constexpr float kGroundStrikeStamina = 3.0f;
inline constexpr float kGroundStrikeGuardFactor = 0.45f;  // bottom holding guard
inline constexpr float kGroundStalemate = 18.0f;
inline constexpr int kGroundTkoStrikes = 6;      // unanswered landed ground strikes ...
inline constexpr float kGroundTkoWindow = 5.0f;  // ... within this many seconds ...
inline constexpr float kGroundTkoHealth = 30.0f; // ... while below this health -> referee stoppage
inline constexpr float kCageNear = 70.0f;        // "back to the cage" distance (px from the fence)
inline constexpr float kGroundCageNear = 120.0f;

// submissions
inline constexpr float kSubmissionRate = 0.22f;
inline constexpr float kSubmissionDefendRate = 0.30f;
inline constexpr float kSubmissionPassiveResist = 0.04f;
inline constexpr float kSubmissionMinStamina = 15.0f;
inline constexpr float kSubmissionStaminaPerSecond = 7.0f;
inline constexpr float kSubmissionDefendStaminaPerSecond = 5.0f;
inline constexpr float kSubmissionEscapeAfter = 0.5f;   // progress back to 0 after this -> escaped
inline constexpr float kSubmissionStartStamina = 5.0f;  // paid when an attempt starts
inline constexpr float kSubmissionRetryLockout = 2.0f;  // no new attempt for this long after an escape / release

// takedowns, clinch entries and sweeps use one bounded roll: score * (kRollBase + kRollSpan * u)
inline constexpr float kRollBase = 0.85f;
inline constexpr float kRollSpan = 0.30f;
}

// One timed attempt (clinch entry, takedown, sweep, ground strike) of one side.
struct GrappleAttempt {
    GrappleAction action = GrappleAction::None;
    float elapsed = 0.0f;
    float duration = 0.0f;
    float bonus = 1.0f;          // e.g. a grappling special turned into a takedown
    bool active() const { return action != GrappleAction::None; }
};

struct SubmissionState {
    SubmissionKind kind = SubmissionKind::None;
    int attacker = -1;
    float progress = 0.0f;       // 0..1, finish at 1
    float elapsed = 0.0f;
    bool active() const { return kind != SubmissionKind::None; }
};

// The single shared relationship between the two fighters (never two copies that could disagree).
struct AdvancedState {
    CombatPosition position = CombatPosition::Standing;
    float clinchControl = 0.0f;              // -1..1, positive = side 0 controls the clinch
    GroundPosition ground = GroundPosition::None;
    int top = -1;                            // ground: side on top (the other side is bottom)
    std::array<float, 2> progress{0.0f, 0.0f};                  // held-transition progress 0..1
    std::array<GrappleAction, 2> progressAction{GrappleAction::None, GrappleAction::None};
    std::array<GrappleAttempt, 2> attempt;
    std::array<float, 2> recovery{0.0f, 0.0f};                  // lockout after a failed attempt
    std::array<float, 2> submissionLockout{0.0f, 0.0f};         // no new submission after a failed one
    std::array<GrappleAction, 2> held{GrappleAction::None, GrappleAction::None};  // this step's intent
    std::array<bool, 2> guardHeld{false, false};
    SubmissionState submission;
    float quiet = 0.0f;                      // seconds without a significant event (stalemate)
    std::array<int, 2> unanswered{0, 0};     // landed ground strikes received without answer
    std::array<float, 2> unansweredTimer{0.0f, 0.0f};

    int bottom() const { return top < 0 ? -1 : 1 - top; }
    void reset() { *this = AdvancedState{}; }
};

// What the advanced observation (schema 2) exposes beyond schema 1. Public information only:
// no pending opponent intent, no RNG state. A feint looks like an attack startup until it ends.
struct AdvancedFighterObservation {
    Stance stance = Stance::Orthodox;
    float stanceSwitchProgress = 0.0f;       // 0 = not switching, else 0..1
    float cageDistance = 0.0f;               // px from the nearest fence
    bool backToCage = false;
    float attemptProgress = 0.0f;            // own visible timed attempt 0..1 (0 if none)
    GrappleAction attempt = GrappleAction::None;  // visible: a shot / clinch entry / sweep is seen
    float heldProgress = 0.0f;               // own held-transition progress 0..1
    GrappleAction heldAction = GrappleAction::None;
    float recovery = 0.0f;                   // seconds of lockout after a failed attempt
};

struct AdvancedObservation {
    Ruleset ruleset = Ruleset::Legacy;
    CombatPosition position = CombatPosition::Standing;
    float clinchControl = 0.0f;
    GroundPosition ground = GroundPosition::None;
    int top = -1;
    SubmissionKind submission = SubmissionKind::None;
    int submissionAttacker = -1;
    float submissionProgress = 0.0f;
    std::array<AdvancedFighterObservation, 2> fighters;
};

// Which ground actions are legal for `side` in `state` (bitmask over GrappleAction). Pure function of
// public state; used for both the rules and the public action mask.
std::uint32_t legalGrappleMask(const AdvancedState& state, int side, float distance);
inline bool isLegal(std::uint32_t mask, GrappleAction a) { return (mask >> static_cast<int>(a)) & 1u; }
