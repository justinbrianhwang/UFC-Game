#include "AttackData.h"
#include <array>
#include <stdexcept>

const AttackData& AttackData::get(AttackType type) {
    static const std::array<AttackData, 10> table{{
        {AttackType::Jab, "Jab", 5, 4, 115, .10f, .09f, .15f, .16f, Target::Head, false, .02f, false},
        {AttackType::Cross, "Cross", 10, 8, 125, .16f, .10f, .25f, .23f, Target::Head, false, .08f, false},
        {AttackType::Hook, "Hook", 13, 10, 90, .20f, .12f, .30f, .28f, Target::Head, true, .20f, false},
        {AttackType::Uppercut, "Uppercut", 15, 12, 75, .23f, .12f, .35f, .32f, Target::Head, true, .25f, false},
        {AttackType::BodyPunch, "Body Punch", 9, 7, 95, .15f, .10f, .20f, .20f, Target::Body, false, 0, false},
        {AttackType::LowKick, "Low Kick", 12, 10, 145, .25f, .13f, .30f, .22f, Target::Leg, false, 0, false},
        {AttackType::MiddleKick, "Middle Kick", 15, 14, 155, .30f, .14f, .40f, .30f, Target::Body, true, 0, false},
        {AttackType::HighKick, "High Kick", 22, 20, 150, .40f, .14f, .55f, .40f, Target::Head, true, .35f, false},
        {AttackType::Takedown, "Takedown", 8, 15, 85, .30f, .13f, .50f, .25f, Target::Body, false, 0, true},
        {AttackType::Clinch, "Clinch Knee", 10, 9, 70, .18f, .12f, .30f, .25f, Target::Body, false, 0, true}
    }};
    const auto i = static_cast<unsigned>(type);
    if (i >= table.size()) throw std::out_of_range("AttackData::get requires a basic technique");
    return table[i];
}

const char* toString(AttackType t) {
    switch (t) {
    case AttackType::Jab: return "Jab";
    case AttackType::Cross: return "Cross";
    case AttackType::Hook: return "Hook";
    case AttackType::Uppercut: return "Uppercut";
    case AttackType::BodyPunch: return "Body Punch";
    case AttackType::LowKick: return "Low Kick";
    case AttackType::MiddleKick: return "Middle Kick";
    case AttackType::HighKick: return "High Kick";
    case AttackType::Takedown: return "Takedown";
    case AttackType::Clinch: return "Clinch";
    case AttackType::Special: return "Special";
    default: return "Unknown";
    }
}
const char* toString(Target t) {
    switch (t) { case Target::Head: return "Head"; case Target::Body: return "Body"; case Target::Leg: return "Leg"; }
    return "Unknown";
}
const char* toString(FighterState s) {
    switch (s) {
    case FighterState::Idle: return "Idle"; case FighterState::Walking: return "Walking";
    case FighterState::Attacking: return "Attacking"; case FighterState::Guarding: return "Guarding";
    case FighterState::Dodging: return "Dodging"; case FighterState::HitStun: return "HitStun";
    case FighterState::Knockdown: return "Knockdown"; case FighterState::Knockout: return "Knockout";
    case FighterState::Victory: return "Victory";
    }
    return "Unknown";
}
const char* toString(Difficulty d) {
    switch (d) { case Difficulty::Easy: return "Easy"; case Difficulty::Normal: return "Normal";
    case Difficulty::Hard: return "Hard"; case Difficulty::Champion: return "Champion"; }
    return "Unknown";
}
const char* toString(FinishMethod m) {
    switch (m) { case FinishMethod::None: return "None"; case FinishMethod::KO: return "KO";
    case FinishMethod::TKO: return "TKO"; case FinishMethod::Submission: return "Submission";
    case FinishMethod::Decision: return "Decision"; case FinishMethod::Draw: return "Draw"; }
    return "Unknown";
}
const char* toString(ControlScheme c) {
    switch (c) { case ControlScheme::Simple: return "SIMPLE"; case ControlScheme::Pro: return "PRO"; }
    return "Unknown";
}
const char* toString(Ruleset r) {
    switch (r) { case Ruleset::Legacy: return "legacy"; case Ruleset::Advanced: return "advanced"; }
    return "unknown";
}
const char* toString(Stance s) {
    switch (s) { case Stance::Orthodox: return "orthodox"; case Stance::Southpaw: return "southpaw"; }
    return "unknown";
}
const char* toString(GrappleAction a) {
    switch (a) {
    case GrappleAction::None: return "none"; case GrappleAction::ClinchEnter: return "clinch_enter";
    case GrappleAction::Disengage: return "disengage"; case GrappleAction::Takedown: return "takedown";
    case GrappleAction::DefendTakedown: return "defend_takedown"; case GrappleAction::Control: return "control";
    case GrappleAction::Sweep: return "sweep"; case GrappleAction::Escape: return "escape";
    case GrappleAction::StandUp: return "stand_up"; case GrappleAction::GroundStrike: return "ground_strike";
    case GrappleAction::Choke: return "choke"; case GrappleAction::Armbar: return "armbar";
    case GrappleAction::DefendSubmission: return "defend_submission"; case GrappleAction::Count: break;
    }
    return "unknown";
}
