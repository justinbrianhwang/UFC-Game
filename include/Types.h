#pragma once
// Shared value types used by both the game-logic core (ufc_core) and the raylib front-end.
// NOTE: this header must NOT include raylib — the core library and its tests build without it.

#include <string>

// Virtual (design) resolution. The window is resizable; everything is rendered at this
// resolution into an off-screen texture and scaled to the window.
constexpr int kVirtualWidth = 1920;
constexpr int kVirtualHeight = 1080;

// Arena geometry in virtual pixels.
constexpr float kFloorY = 905.0f;          // feet baseline for every fighter
constexpr float kArenaLeft = 250.0f;       // min fighter centre x
constexpr float kArenaRight = 1670.0f;     // max fighter centre x
constexpr float kBodyHalfWidth = 45.0f;    // push-box half width (fighters cannot overlap)
constexpr float kFighterHeight = 330.0f;   // standing height in pixels

enum class AttackType {
    Jab, Cross, Hook, Uppercut, BodyPunch,
    LowKick, MiddleKick, HighKick,
    Takedown,   // T (Phase 3)
    Clinch,     // G - clinch knee (Phase 3)
    Special,    // O - built from Fighter::specialAttack()
    Count
};

enum class Target { Head, Body, Leg };

enum class FighterState {
    Idle, Walking, Attacking, Guarding, Dodging, HitStun, Knockdown, Knockout, Victory
};

enum class AttackPhase { None, Startup, Active, Recovery };

// What kind of dodge is in progress (W = slip/sway, S = duck).
enum class DodgeKind { None, Slip, Duck };

enum class Difficulty { Easy, Normal, Hard, Champion };

enum class FinishMethod { None, KO, TKO, Submission, Decision, Draw };

// Simple = 4 action buttons + directions (SimpleControls), Pro = one key per technique.
enum class ControlScheme { Simple, Pro };

// Which combat rules a match uses. Legacy = the v2.3.0 rules, unchanged and the default everywhere
// (SDK, evaluation, traces). Advanced = stance, feints, clinch, takedowns, ground positions and
// submissions (docs/ADVANCED_COMBAT.md). The selected ruleset is recorded in traces and results.
enum class Ruleset { Legacy, Advanced };

// Advanced rules: which hand and leg lead. Independent of the screen-facing direction.
enum class Stance { Orthodox, Southpaw };

// Advanced rules: grappling intent for one control step (docs/COMBAT_STATE_MACHINE.md has the table
// of where each action is legal). Timed attempts start on the first step they are requested in a
// legal state; held actions act for as long as they are requested every step.
enum class GrappleAction {
    None,
    ClinchEnter,       // standing, close range: timed attempt to tie up
    Disengage,         // clinch: held, break away; standing: held, also resists a clinch entry
    Takedown,          // standing or clinch: timed attempt
    DefendTakedown,    // standing or clinch: held sprawl / underhooks
    Control,           // clinch: held, gain control; ground (top): held, advance position
    Sweep,             // ground (bottom, full or half guard): timed attempt to reverse
    Escape,            // ground (bottom): held, improve position
    StandUp,           // ground (either side in full or half guard): held, return to standing
    GroundStrike,      // ground: timed strike (top: ground-and-pound; bottom in full guard: short shots)
    Choke,             // ground: held submission (back control, mount, or bottom full guard)
    Armbar,            // ground: held submission (mount, side control, or bottom full guard)
    DefendSubmission,  // ground: held, reduce the opponent's submission progress
    Count
};

// Simple axis-aligned box (x,y = top-left) so the core doesn't depend on raylib's Rectangle.
struct Box {
    float x = 0, y = 0, w = 0, h = 0;
    bool overlaps(const Box& o) const {
        return x < o.x + o.w && x + w > o.x && y < o.y + o.h && y + h > o.y;
    }
};

struct RGBA {
    unsigned char r = 255, g = 255, b = 255, a = 255;
};

// A per-frame command for one fighter. Produced by InputManager (player) or AIController (CPU),
// consumed by Match. Using one struct for both is what lets the AI and player share all rules.
struct FighterCommand {
    float moveDir = 0.0f;       // -1 = screen left, +1 = screen right, 0 = none
    bool fastStep = false;      // Shift
    bool guard = false;         // Space (held)
    bool slip = false;          // W (pressed this frame)
    bool duck = false;          // S (pressed this frame)
    bool hasAttack = false;     // an attack key was pressed this frame
    AttackType attack = AttackType::Jab;
    bool special = false;       // O
    // ---- Advanced rules only (ignored by the Legacy ruleset; not part of trace schema 1)
    bool switchStance = false;  // start an Orthodox <-> Southpaw switch
    bool feint = false;         // fake the technique in `attack` (no damage)
    GrappleAction grapple = GrappleAction::None;
};

const char* toString(AttackType t);
const char* toString(Target t);
const char* toString(FighterState s);
const char* toString(Difficulty d);
const char* toString(FinishMethod m);
const char* toString(ControlScheme c);
const char* toString(Ruleset r);
const char* toString(Stance s);
const char* toString(GrappleAction a);
