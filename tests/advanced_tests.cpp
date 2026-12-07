// Advanced-ruleset tests: every mechanic through the real Match / FightEnv path (no mocks), legality,
// shared-state invariants under random inputs, physical-side symmetry, determinism, terminal-once and
// Legacy isolation. Counts are assertion checks, not test cases.
#include "FightEnv.h"
#include "LiveServer.h"
#include "Commentary.h"
#include "PlayerProfile.h"
#include "MiniJson.h"
#include "FighterFactory.h"
#include "Match.h"
#include "ReplayTrace.h"
#include "SimpleControls.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <functional>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace {
int checks = 0, failures = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
    std::cerr << "  FAIL " << __FILE__ << ':' << __LINE__ << " : " #condition "\n"; } } while (false)
void run(const char* name, void (*test)()) {
    const int before = failures;
    try { test(); } catch (const std::exception& e) { ++failures; std::cerr << "  EXCEPTION: " << e.what() << '\n'; }
    std::cout << (failures == before ? "[PASS] " : "[FAIL] ") << name << '\n';
}

constexpr int kTopuria = 0, kMcGregor = 1, kOliveira = 6, kMakhachev = 7;

MatchConfig config(Ruleset ruleset, unsigned seed, int rounds = 3) {
    MatchConfig c; c.ruleset = ruleset; c.seed = seed; c.rounds = rounds; return c;
}
FighterCommand grapple(GrappleAction a) { FighterCommand c; c.grapple = a; return c; }
FighterCommand walk(float dir) { FighterCommand c; c.moveDir = dir; return c; }

struct Sim {
    FightEnv env;
    std::vector<MatchEvent> events;
    Sim(int a, int b, unsigned seed, Ruleset r = Ruleset::Advanced, int rounds = 3) : env(a, b, config(r, seed, rounds)) {
        while (env.match().rounds().phase() != RoundManager::Phase::Fighting) step({}, {});
    }
    StepResult step(const FighterCommand& a, const FighterCommand& b) {
        StepResult r = env.step(a, b);
        events.insert(events.end(), r.events.begin(), r.events.end());
        return r;
    }
    const AdvancedState& st() const { return env.match().advanced(); }
    const Match& m() const { return env.match(); }
    float distance() const { return std::abs(m().fighter(0).getX() - m().fighter(1).getX()); }
    float cageDistance1() const { const float x = m().fighter(1).getX(); return std::min(x - kArenaLeft, kArenaRight - x); }
    int count(MatchEvent::Type t, int side = -1) const {
        int n = 0;
        for (const auto& e : events) if (e.type == t && (side < 0 || e.fighter == side)) ++n;
        return n;
    }
    // Walk both fighters together until they are within `range`.
    void close(float range) {
        for (int i = 0; i < 600 && distance() > range && !m().isOver(); ++i) step(walk(1), walk(-1));
    }
    // Hold commands for up to `steps` control steps, stop early when `until` holds.
    int hold(const FighterCommand& a, const FighterCommand& b, int steps, const std::function<bool()>& until = {}) {
        for (int i = 0; i < steps; ++i) {
            if (m().isOver()) return i;
            if (until && until()) return i;
            step(a, b);
        }
        return steps;
    }
};

// Invariants of the shared grappling relationship and of the physical state.
void invariants(const Match& m) {
    const AdvancedState& s = m.advanced();
    switch (s.position) {
    case CombatPosition::Standing:
        CHECK(s.ground == GroundPosition::None && s.top == -1 && !s.submission.active());
        break;
    case CombatPosition::Clinch:
        CHECK(s.ground == GroundPosition::None && s.top == -1 && !s.submission.active());
        CHECK(std::abs(std::abs(m.fighter(0).getX() - m.fighter(1).getX()) - adv::kClinchGap) < 0.01f);
        break;
    case CombatPosition::Ground:
        CHECK(s.ground != GroundPosition::None && (s.top == 0 || s.top == 1) && s.bottom() == 1 - s.top);
        CHECK(std::abs(std::abs(m.fighter(0).getX() - m.fighter(1).getX()) - adv::kClinchGap) < 0.01f);
        break;
    }
    CHECK(s.clinchControl >= -1.0f && s.clinchControl <= 1.0f);
    if (s.submission.active()) {
        CHECK(s.position == CombatPosition::Ground && (s.submission.attacker == 0 || s.submission.attacker == 1));
        CHECK(s.submission.progress >= 0.0f && s.submission.progress <= 1.0f);
    }
    for (int i = 0; i < 2; ++i) {
        const Fighter& f = m.fighter(i);
        CHECK(f.getX() >= kArenaLeft - 0.001f && f.getX() <= kArenaRight + 0.001f);
        CHECK(f.getHealth() >= 0 && f.getHealth() <= 100 && f.getStamina() >= 0 && f.getStamina() <= 100);
        CHECK(s.progress[i] >= 0.0f && s.progress[i] < 1.0001f);
        CHECK(f.attackPhase() != AttackPhase::Active || !f.isFeinting());
    }
    CHECK(std::abs(m.fighter(0).getX() - m.fighter(1).getX()) >= 2 * kBodyHalfWidth - 0.01f);
}

// ------------------------------------------------------------------------------------------ tests
void legacyIgnoresAdvancedFields() {
    // Legacy ruleset: advanced command fields change nothing (hash per step identical).
    FightEnv plain(kTopuria, kMcGregor, config(Ruleset::Legacy, 4242));
    FightEnv extra(kTopuria, kMcGregor, config(Ruleset::Legacy, 4242));
    std::mt19937 rng(9);
    for (int step = 0; step < 4000 && !plain.match().isOver(); ++step) {
        FighterCommand a, b;
        a.moveDir = std::uniform_real_distribution<float>(-1, 1)(rng);
        b.moveDir = std::uniform_real_distribution<float>(-1, 1)(rng);
        a.hasAttack = rng() % 7 == 0; a.attack = static_cast<AttackType>(rng() % 10);
        b.hasAttack = rng() % 9 == 0; b.attack = static_cast<AttackType>(rng() % 10);
        a.guard = rng() % 5 == 0; b.slip = rng() % 31 == 0;
        FighterCommand a2 = a, b2 = b;
        a2.grapple = static_cast<GrappleAction>(1 + rng() % 12); b2.grapple = static_cast<GrappleAction>(1 + rng() % 12);
        a2.switchStance = b2.feint = true;
        plain.step(a, b); extra.step(a2, b2);
        CHECK(hashObservation(plain.observe()) == hashObservation(extra.observe()));
        CHECK(extra.match().advanced().position == CombatPosition::Standing);
    }
    CHECK(!plain.match().fighter(0).advancedRules() && plain.match().ruleset() == Ruleset::Legacy);
    MatchConfig defaults;
    CHECK(defaults.ruleset == Ruleset::Legacy);
}

void stanceSwitching() {
    Sim s(kTopuria, kMcGregor, 11);
    const Fighter& f = s.m().fighter(0);
    CHECK(f.stance() == Stance::Orthodox && f.advancedRules());
    const float stamina = f.getStamina();
    FighterCommand c; c.switchStance = true;
    s.step(c, {});
    CHECK(f.isSwitchingStance() && f.stance() == Stance::Orthodox && f.getStamina() < stamina);
    // attacks are refused while switching
    FighterCommand jab; jab.hasAttack = true; jab.attack = AttackType::Jab;
    s.step(jab, {});
    CHECK(f.attackPhase() == AttackPhase::None);
    s.hold({}, {}, 20);
    CHECK(!f.isSwitchingStance() && f.stance() == Stance::Southpaw);
    CHECK(s.count(MatchEvent::Type::StanceSwitch, 0) == 1);
    CHECK(s.m().stats(0).grappling().stanceSwitches == 1);
    // stance is independent of facing: walking past changes nothing
    CHECK(s.m().fighter(1).stance() == Stance::Orthodox);
    // open stance (southpaw vs orthodox): rear-side techniques get the open-line bonus
    CHECK(std::abs(f.stanceDamageFactor(AttackType::Cross, s.m().fighter(1)) - adv::kOpenStanceRearBonus) < 1e-6f);
    CHECK(f.stanceDamageFactor(AttackType::Jab, s.m().fighter(1)) == 1.0f);
}

void feints() {
    Sim s(kTopuria, kMcGregor, 12);
    s.close(125);
    const float health = s.m().fighter(1).getHealth();
    FighterCommand f; f.feint = true; f.attack = AttackType::Cross;
    s.step(f, {});
    CHECK(s.m().fighter(0).isFeinting() && s.m().fighter(0).attackPhase() == AttackPhase::Startup);
    for (int i = 0; i < 30; ++i) { s.step({}, {}); CHECK(s.m().fighter(0).attackPhase() != AttackPhase::Active); }
    CHECK(s.m().fighter(1).getHealth() == health);
    CHECK(s.count(MatchEvent::Type::FeintRevealed, 0) == 1);
    CHECK(s.count(MatchEvent::Type::AttackStarted, 0) == 0);
    CHECK(s.m().stats(0).grappling().feints == 1 && s.m().stats(0).totalStrikes() == 0);
    // chained feints cost more stamina
    const float before = s.m().fighter(0).getStamina();
    s.step(f, {});
    const float firstCost = before - s.m().fighter(0).getStamina();
    s.hold({}, {}, 25);
    const float before2 = s.m().fighter(0).getStamina();
    s.step(f, {});
    const float secondCost = before2 - s.m().fighter(0).getStamina();
    CHECK(firstCost > 0 && secondCost > firstCost);
}

void clinchEntryControlAndBreak() {
    Sim s(kTopuria, kMcGregor, 13);
    s.close(135);
    s.step(grapple(GrappleAction::ClinchEnter), {});
    CHECK(s.st().attempt[0].action == GrappleAction::ClinchEnter);
    s.hold({}, {}, 30, [&] { return s.st().position == CombatPosition::Clinch; });
    CHECK(s.st().position == CombatPosition::Clinch && s.st().clinchControl > 0);
    CHECK(s.count(MatchEvent::Type::ClinchEntered, 0) == 1);
    invariants(s.m());
    // control contest: side 1 (weaker grappler) fights for control, side 0 too
    s.hold(grapple(GrappleAction::Control), grapple(GrappleAction::Control), 120);
    CHECK(s.st().clinchControl > 0.3f);   // Topuria (85) beats McGregor (65)
    CHECK(s.m().stats(0).grappling().clinchControlSeconds > 0);
    // kicks are tactically unavailable in the clinch, knees are allowed for the controller
    FighterCommand kick; kick.hasAttack = true; kick.attack = AttackType::HighKick;
    s.step(kick, {});
    CHECK(s.m().fighter(0).attackPhase() == AttackPhase::None);
    CHECK(s.m().stats(0).grappling().rejectedActions >= 1);
    // break away
    s.hold(grapple(GrappleAction::Disengage), {}, 200, [&] { return s.st().position == CombatPosition::Standing; });
    CHECK(s.st().position == CombatPosition::Standing && std::abs(s.distance() - adv::kSeparationGap) < 1.0f);
    CHECK(s.count(MatchEvent::Type::ClinchBroken) == 1);
}

void takedownsAndGroundChain() {
    Sim s(kMakhachev, kMcGregor, 14);
    s.close(160);
    s.step(grapple(GrappleAction::Takedown), {});
    s.hold({}, {}, 40, [&] { return s.st().position == CombatPosition::Ground; });
    CHECK(s.st().position == CombatPosition::Ground && s.st().top == 0);
    CHECK(s.st().ground == GroundPosition::HalfGuard);           // strong takedown (100 vs 65)
    CHECK(s.m().stats(0).grappling().takedownsLanded == 1 && s.m().stats(0).grappling().takedownAttempts == 1);
    std::vector<GroundPosition> seen{s.st().ground};
    for (int i = 0; i < 2400 && s.st().ground != GroundPosition::BackControl && !s.m().isOver(); ++i) {
        s.step(grapple(GrappleAction::Control), {});
        invariants(s.m());
        if (s.st().ground != seen.back()) seen.push_back(s.st().ground);
    }
    const std::vector<GroundPosition> expected{GroundPosition::HalfGuard, GroundPosition::SideControl,
                                               GroundPosition::Mount, GroundPosition::BackControl};
    CHECK(seen == expected);
    CHECK(s.m().stats(0).grappling().advances == 3);
    CHECK(s.m().stats(0).grappling().topSeconds[static_cast<int>(GroundPosition::Mount)] > 0);
    CHECK(s.m().stats(1).grappling().groundBottomSeconds > 0);
    // choke from the back finishes an undefended opponent; the fight ends exactly once
    s.hold(grapple(GrappleAction::Choke), {}, 1200);
    CHECK(s.m().isOver() && s.m().result().method == FinishMethod::Submission && s.m().result().winner == 0);
    CHECK(s.count(MatchEvent::Type::Submission) == 1 && s.m().stats(0).grappling().submissionFinishes == 1);
    s.hold(grapple(GrappleAction::Choke), {}, 30);
    CHECK(s.count(MatchEvent::Type::Submission) == 1);
}

void sprawlDefendsTakedown() {
    // equal grapplers, sprawl: att*roll (max 1.15) never beats 1.7x defence
    for (unsigned seed = 1; seed <= 20; ++seed) {
        Sim s(kMakhachev, kMakhachev, seed);
        s.close(160);
        s.step(grapple(GrappleAction::Takedown), grapple(GrappleAction::DefendTakedown));
        s.hold({}, grapple(GrappleAction::DefendTakedown), 40, [&] { return !s.st().attempt[0].active(); });
        CHECK(s.st().position == CombatPosition::Standing);
        CHECK(s.m().stats(1).grappling().takedownsDefended == 1 && s.m().stats(1).grappling().takedownDefenseAttempts == 1);
        CHECK(s.st().recovery[0] > 0);
    }
}

// Get a takedown for side 0 with equal fighters (about half of the seeds succeed undefended).
bool equalTakedown(Sim& s) {
    s.close(160);
    s.step(grapple(GrappleAction::Takedown), {});
    s.hold({}, {}, 40, [&] { return !s.st().attempt[0].active(); });
    return s.st().position == CombatPosition::Ground && s.st().top == 0;
}

void submissionEscapeAndReversal() {
    int tested = 0;
    for (unsigned seed = 1; seed <= 40 && tested < 3; ++seed) {
        Sim s(kMakhachev, kMakhachev, seed);
        if (!equalTakedown(s)) continue;
        s.hold(grapple(GrappleAction::Control), {}, 2400, [&] { return s.st().ground == GroundPosition::Mount; });
        if (s.st().ground != GroundPosition::Mount) continue;
        ++tested;
        // armbar from mount vs an equal, fresh defender who defends: progress falls back -> escape -> reversal
        s.hold(grapple(GrappleAction::Armbar), grapple(GrappleAction::DefendSubmission), 600,
               [&] { return s.st().position != CombatPosition::Ground || s.st().top != 0; });
        CHECK(!s.m().isOver());
        CHECK(s.st().position == CombatPosition::Ground && s.st().top == 1 && s.st().ground == GroundPosition::HalfGuard);
        CHECK(s.m().stats(1).grappling().submissionEscapes == 1 && s.m().stats(1).grappling().reversals == 1);
        CHECK(s.count(MatchEvent::Type::SubmissionEscaped, 1) == 1);
        invariants(s.m());
    }
    CHECK(tested >= 2);
    // abandoning: releasing the action ends the attempt without a finish
    for (unsigned seed = 1; seed <= 40; ++seed) {
        Sim s(kMakhachev, kMcGregor, seed);
        s.close(160);
        s.step(grapple(GrappleAction::Takedown), {});
        s.hold(grapple(GrappleAction::Control), {}, 2400, [&] { return s.st().ground == GroundPosition::Mount; });
        s.hold(grapple(GrappleAction::Choke), {}, 30);
        CHECK(s.st().submission.active());
        s.step({}, {});
        CHECK(!s.st().submission.active() && s.count(MatchEvent::Type::SubmissionAbandoned, 0) == 1);
        break;
    }
}

void escapesSweepsAndStandUps() {
    // bottom escapes step by step against a passive top
    Sim s(kMakhachev, kMcGregor, 15);
    s.close(160);
    s.step(grapple(GrappleAction::Takedown), {});
    s.hold(grapple(GrappleAction::Control), {}, 2400, [&] { return s.st().ground == GroundPosition::Mount; });
    CHECK(s.st().ground == GroundPosition::Mount);
    s.hold({}, grapple(GrappleAction::Escape), 1200, [&] { return s.st().ground == GroundPosition::FullGuard; });
    CHECK(s.st().ground == GroundPosition::FullGuard && s.st().top == 0);
    CHECK(s.m().stats(1).grappling().escapes == 2);   // mount -> half guard -> full guard
    // full guard: no escape action (stand up or sweep instead)
    CHECK(!isLegal(legalGrappleMask(s.st(), 1, adv::kClinchGap), GrappleAction::Escape));
    // weaker bottom fighter fails the sweep against a stronger top: top gains progress
    s.step({}, grapple(GrappleAction::Sweep));
    s.hold({}, {}, 40, [&] { return !s.st().attempt[1].active(); });
    CHECK(s.st().top == 0 && s.count(MatchEvent::Type::SweepDefended, 0) == 1);
    // bottom stands up
    s.hold({}, grapple(GrappleAction::StandUp), 1200, [&] { return s.st().position == CombatPosition::Standing; });
    CHECK(s.st().position == CombatPosition::Standing && s.m().stats(1).grappling().standUps == 1);
    // a sweep succeeds for an equal or better bottom fighter
    int swept = 0;
    for (unsigned seed = 1; seed <= 40 && !swept; ++seed) {
        Sim e(kMakhachev, kMakhachev, seed);
        if (!equalTakedown(e)) continue;
        if (e.st().ground != GroundPosition::FullGuard) continue;
        e.step({}, grapple(GrappleAction::Sweep));
        e.hold({}, {}, 40, [&] { return !e.st().attempt[1].active(); });
        if (e.st().top == 1) {
            swept = 1;
            CHECK(e.st().ground == GroundPosition::FullGuard && e.m().stats(1).grappling().sweeps == 1);
        }
    }
    CHECK(swept == 1);
}

void groundStrikesGuardAndTko() {
    auto damageFor = [](bool guard) {
        Sim s(kMakhachev, kMcGregor, 16);
        s.close(160);
        s.step(grapple(GrappleAction::Takedown), {});
        s.hold({}, {}, 40, [&] { return s.st().position == CombatPosition::Ground; });
        const float before = s.m().fighter(1).getHealth();
        FighterCommand bottom; bottom.guard = guard;
        for (int i = 0; i < 5; ++i) {
            s.step(grapple(GrappleAction::GroundStrike), bottom);
            s.hold({}, bottom, 30, [&] { return !s.st().attempt[0].active(); });
        }
        return before - s.m().fighter(1).getHealth();
    };
    const float open = damageFor(false), guarded = damageFor(true);
    CHECK(open > 0 && guarded > 0 && guarded < open * 0.5f);
    // unanswered ground-and-pound from mount ends in a referee stoppage
    Sim s(kMakhachev, kMcGregor, 17);
    s.close(160);
    s.step(grapple(GrappleAction::Takedown), {});
    s.hold(grapple(GrappleAction::Control), {}, 2400, [&] { return s.st().ground == GroundPosition::Mount; });
    for (int i = 0; i < 2000 && !s.m().isOver(); ++i) {
        s.step(grapple(GrappleAction::GroundStrike), {});
        invariants(s.m());
    }
    CHECK(s.m().isOver() && s.m().result().winner == 0);
    CHECK(s.m().result().method == FinishMethod::TKO || s.m().result().method == FinishMethod::KO);
    CHECK(s.m().stats(0).grappling().groundStrikesLanded >= adv::kGroundTkoStrikes);
}

void cageInteraction() {
    // the controller walks the clinch to the fence; the pair never leaves the arena
    Sim s(kMakhachev, kMcGregor, 18);
    s.close(135);
    s.step(grapple(GrappleAction::ClinchEnter), {});
    s.hold({}, {}, 30, [&] { return s.st().position == CombatPosition::Clinch; });
    FighterCommand drive = grapple(GrappleAction::Control); drive.moveDir = 1;
    s.hold(drive, {}, 60);
    s.hold(drive, grapple(GrappleAction::Control), 900);
    CHECK(s.st().position == CombatPosition::Clinch || s.st().position == CombatPosition::Standing);
    CHECK(s.m().fighter(1).getX() <= kArenaRight + 0.001f);
    CHECK(s.m().stats(1).grappling().cagePinnedSeconds > 0);
    invariants(s.m());
    // wall walk: standing up near the fence is faster than in the centre
    auto standSteps = [](bool nearCage) {
        Sim e(kMakhachev, kMcGregor, 19);
        if (nearCage) {
            for (int i = 0; i < 900 && e.m().fighter(1).getX() < kArenaRight - 60; ++i) e.step(walk(1), walk(1));
            for (int i = 0; i < 900 && e.distance() > 160; ++i) e.step(walk(1), {});   // defender stays on the fence
            if (e.cageDistance1() >= adv::kGroundCageNear) return -2;
        } else e.close(160);
        e.step(grapple(GrappleAction::Takedown), {});
        e.hold({}, {}, 40, [&] { return e.st().position == CombatPosition::Ground; });
        if (e.st().position != CombatPosition::Ground) return -1;
        // bring it to full guard first so stand-up is legal
        e.hold({}, grapple(GrappleAction::Escape), 600, [&] { return e.st().ground == GroundPosition::FullGuard; });
        return e.hold({}, grapple(GrappleAction::StandUp), 2000, [&] { return e.st().position == CombatPosition::Standing; });
    };
    const int centre = standSteps(false), cage = standSteps(true);
    std::cout << "  stand-up steps: centre " << centre << ", near cage " << cage << std::endl;
    CHECK(centre > 0 && cage > 0 && cage < centre);
}

void roundEndAndRefereeBreak() {
    // a quiet clinch is broken by the referee
    Sim s(kTopuria, kMcGregor, 20);
    s.close(135);
    s.step(grapple(GrappleAction::ClinchEnter), {});
    s.hold({}, {}, 30, [&] { return s.st().position == CombatPosition::Clinch; });
    CHECK(s.st().position == CombatPosition::Clinch);
    s.hold({}, {}, 60 * 13, [&] { return s.st().position == CombatPosition::Standing; });
    CHECK(s.st().position == CombatPosition::Standing && s.count(MatchEvent::Type::RefereeBreak) == 1);
    // the bell stands a ground fight up; the scorecard includes grappling
    Sim g(kMakhachev, kMcGregor, 21);
    g.close(160);
    g.step(grapple(GrappleAction::Takedown), {});
    for (int i = 0; i < 60 * 70 && g.m().rounds().round() == 1 && !g.m().isOver(); ++i) {
        const bool ground = g.st().position == CombatPosition::Ground;
        g.step(ground ? grapple(GrappleAction::Control) : grapple(GrappleAction::Takedown), {});
        if (g.m().rounds().phase() == RoundManager::Phase::Break) {
            CHECK(g.st().position == CombatPosition::Standing && !g.st().submission.active());
            break;
        }
    }
    std::cout << "  round-1 loop: over=" << g.m().isOver() << " method=" << toString(g.m().result().method) << " round=" << g.m().rounds().round() << " pos=" << toString(g.st().position) << std::endl;
    CHECK(!g.m().rounds().scorecards().empty());
    if (!g.m().rounds().scorecards().empty()) CHECK(g.m().rounds().scorecards()[0][0] == 10);
    CHECK(RoundManager::grapplingScore(GrapplingStats{}) == 0.0f);
    GrapplingStats control; control.groundTopSeconds = 500;   // control alone is capped
    CHECK(RoundManager::grapplingScore(control) <= 7.5f);
}

// Random inputs for both sides (all actions, legal or not): invariants hold every step, terminal once.
void randomInvariants() {
    for (unsigned seed = 1; seed <= 24; ++seed) {
        const int a = static_cast<int>(seed % 8), b = static_cast<int>((seed * 3 + 1) % 8);
        FightEnv env(a, b, config(Ruleset::Advanced, seed, 1 + seed % 3));
        std::mt19937 rng(seed * 77);
        int terminal = 0;
        MatchResult first{};
        for (int step = 0; step < 60 * 400; ++step) {
            FighterCommand c[2];
            for (auto& x : c) {
                x.moveDir = std::uniform_real_distribution<float>(-1, 1)(rng);
                x.guard = rng() % 4 == 0;
                x.hasAttack = rng() % 6 == 0; x.attack = static_cast<AttackType>(rng() % 11);
                x.special = rng() % 97 == 0; x.slip = rng() % 40 == 0; x.duck = rng() % 50 == 0;
                x.switchStance = rng() % 200 == 0; x.feint = rng() % 60 == 0;
                x.grapple = static_cast<GrappleAction>(rng() % static_cast<unsigned>(GrappleAction::Count));
            }
            const StepResult r = env.step(c[0], c[1]);
            for (const auto& e : r.events)
                if (e.type == MatchEvent::Type::KO || e.type == MatchEvent::Type::TKO || e.type == MatchEvent::Type::Submission ||
                    e.type == MatchEvent::Type::Decision) ++terminal;
            invariants(env.match());
            if (env.match().isOver()) {
                if (first.over) CHECK(first.winner == env.match().result().winner && first.method == env.match().result().method);
                else first = env.match().result();
            }
        }
        CHECK(terminal <= 1);
    }
}

// Same fighter on both sides, mirrored scripts: the mirrored run is the reflection (no side advantage).
void physicalSideSymmetry() {
    auto script = [](int step, int who) {
        FighterCommand c;
        const int phase = (step / 90 + who) % 6;
        c.moveDir = phase < 2 ? 1.0f : -0.4f;
        if (step % 45 == 0) { c.hasAttack = true; c.attack = static_cast<AttackType>((step / 45 + who) % 8); }
        if (step % 300 == 150 + who * 20) c.grapple = GrappleAction::Takedown;
        if (step % 200 == 100) c.grapple = GrappleAction::ClinchEnter;
        if (step % 7 == 3) c.grapple = c.grapple == GrappleAction::None ? GrappleAction::Control : c.grapple;
        if (step % 500 == 250) c.switchStance = true;
        if (step % 333 == 111) { c.feint = true; c.attack = AttackType::Jab; }
        if (step % 11 == 5 && who == 1) c.grapple = GrappleAction::Escape;
        if (step % 13 == 2) c.grapple = GrappleAction::GroundStrike;
        if (step % 17 == 9 && who == 0) c.grapple = GrappleAction::Choke;
        if (step % 19 == 4 && who == 1) c.grapple = GrappleAction::DefendSubmission;
        return c;
    };
    auto mirror = [](FighterCommand c) { c.moveDir = -c.moveDir; return c; };
    FightEnv left(kOliveira, kOliveira, config(Ruleset::Advanced, 99));
    FightEnv right(kOliveira, kOliveira, config(Ruleset::Advanced, 99));
    const float centre = (kArenaLeft + kArenaRight);
    int mismatches = 0, grappled = 0;
    for (int step = 0; step < 60 * 200 && !left.match().isOver(); ++step) {
        const FighterCommand a = script(step, 0), b = script(step, 1);
        left.step(a, mirror(b));
        right.step(b, mirror(a));
        const Match& l = left.match(); const Match& r = right.match();
        // side 0 of `left` corresponds to side 1 of `right`, reflected
        const bool same = std::abs(l.fighter(0).getX() - (centre - r.fighter(1).getX())) < 0.01f &&
                          std::abs(l.fighter(1).getX() - (centre - r.fighter(0).getX())) < 0.01f &&
                          l.fighter(0).getHealth() == r.fighter(1).getHealth() &&
                          l.fighter(1).getStamina() == r.fighter(0).getStamina() &&
                          l.advanced().position == r.advanced().position &&
                          l.advanced().ground == r.advanced().ground &&
                          (l.advanced().top < 0 ? r.advanced().top < 0 : l.advanced().top == 1 - r.advanced().top) &&
                          std::abs(l.advanced().clinchControl + r.advanced().clinchControl) < 1e-5f &&
                          l.fighter(0).stance() == r.fighter(1).stance();
        if (!same) ++mismatches;
        if (l.advanced().position != CombatPosition::Standing) ++grappled;
    }
    CHECK(mismatches == 0);
    CHECK(grappled > 0);
    CHECK(left.match().isOver() == right.match().isOver());
    if (left.match().isOver()) {
        const int lw = left.match().result().winner, rw = right.match().result().winner;
        CHECK(lw < 0 ? rw < 0 : lw == 1 - rw);
    }
}

void determinismAndSeeds() {
    auto runOnce = [](unsigned seed) {
        Match m(FighterFactory::create(kOliveira), FighterFactory::create(kMakhachev), [&] {
            MatchConfig c = config(Ruleset::Advanced, seed); c.spectate = true; c.adaptiveAI = true; return c; }());
        std::vector<std::uint64_t> hashes;
        for (int i = 0; i < 60 * 240 && !m.isOver(); ++i) {
            m.update(1.0f / 60.0f, FighterCommand{}, FighterCommand{});
            if (i % 30 == 0) {
                Observation o = FightEnv::observe(m);
                std::uint64_t h = hashObservation(o);
                h ^= static_cast<std::uint64_t>(m.advanced().position) * 0x9e3779b97f4a7c15ull;
                h ^= static_cast<std::uint64_t>(m.advanced().ground) << 7;
                hashes.push_back(h);
            }
        }
        return hashes;
    };
    CHECK(runOnce(5) == runOnce(5));
    CHECK(runOnce(5) != runOnce(6));
}

// Built-in AI with the advanced rules: fights finish, both grapplers grapple, no stalled loops.
// Regression: two elite grapplers must not loop on instantly escaped submissions (seen before the
// submission start cost and retry lockout: 119 attempts, 118 escapes in one decision).
void noSubmissionLoops() {
    int attempts = 0;
    double minutes = 0;
    for (unsigned seed = 1; seed <= 6; ++seed) {
        MatchConfig c = config(Ruleset::Advanced, seed);
        c.spectate = true; c.spectatorDifficulty = Difficulty::Hard; c.difficulty = Difficulty::Hard;
        Match m(FighterFactory::create(kOliveira), FighterFactory::create(kMakhachev), c);
        for (int i = 0; i < 60 * 600 && !m.isOver(); ++i) m.update(1.0f / 60.0f, FighterCommand{}, FighterCommand{});
        attempts += m.stats(0).grappling().submissionAttempts + m.stats(1).grappling().submissionAttempts;
        minutes += m.fightSeconds() / 60.0;
        // the lockout is enforced: a submission never starts within the lockout window
        CHECK(m.advanced().submissionLockout[0] <= adv::kSubmissionRetryLockout);
    }
    std::cout << "  grappler mirror: " << attempts << " submission attempts in " << minutes << " fight minutes" << std::endl;
    CHECK(minutes > 0 && attempts / minutes < 6.0);
    // rule level: after an escape the attacker is locked out and the mask shows it
    AdvancedState s; s.position = CombatPosition::Ground; s.top = 0; s.ground = GroundPosition::Mount;
    s.submissionLockout[0] = 1.0f;
    CHECK(!isLegal(legalGrappleMask(s, 0, 90), GrappleAction::Choke) && !isLegal(legalGrappleMask(s, 0, 90), GrappleAction::Armbar));
    s.submissionLockout[0] = 0.0f;
    CHECK(isLegal(legalGrappleMask(s, 0, 90), GrappleAction::Choke));
}

void nativeAdvancedBouts() {
    int grappling = 0, finished = 0, submissions = 0, takedowns = 0;
    for (unsigned seed = 1; seed <= 16; ++seed) {
        MatchConfig c = config(Ruleset::Advanced, seed);
        c.spectate = true; c.spectatorDifficulty = Difficulty::Hard; c.difficulty = Difficulty::Hard;
        const int a = seed % 2 ? kOliveira : kMakhachev, b = static_cast<int>(seed % 8);
        Match m(FighterFactory::create(a), FighterFactory::create(b), c);
        for (int i = 0; i < 60 * 600 && !m.isOver(); ++i) {
            m.update(1.0f / 60.0f, FighterCommand{}, FighterCommand{});
            if (i % 10 == 0) invariants(m);
        }
        finished += m.isOver();
        const auto& g0 = m.stats(0).grappling();
        grappling += g0.takedownAttempts + g0.clinchAttempts > 0;
        takedowns += g0.takedownsLanded;
        submissions += m.result().method == FinishMethod::Submission;
    }
    CHECK(finished == 16);
    CHECK(grappling >= 12);
    CHECK(takedowns > 0);
    std::cout << "  native advanced bouts: finished " << finished << "/16, takedowns " << takedowns
              << ", submission finishes " << submissions << '\n';
}

void legalityTable() {
    AdvancedState s;
    std::uint32_t m = legalGrappleMask(s, 0, 300);
    CHECK(!isLegal(m, GrappleAction::ClinchEnter) && !isLegal(m, GrappleAction::Takedown) && isLegal(m, GrappleAction::DefendTakedown));
    m = legalGrappleMask(s, 0, 140);
    CHECK(isLegal(m, GrappleAction::ClinchEnter) && isLegal(m, GrappleAction::Takedown) && !isLegal(m, GrappleAction::Choke));
    s.position = CombatPosition::Ground; s.top = 0;
    for (GroundPosition p : {GroundPosition::FullGuard, GroundPosition::HalfGuard, GroundPosition::SideControl,
                             GroundPosition::Mount, GroundPosition::BackControl}) {
        s.ground = p;
        const auto top = legalGrappleMask(s, 0, 90), bottom = legalGrappleMask(s, 1, 90);
        CHECK(isLegal(top, GrappleAction::GroundStrike) && isLegal(top, GrappleAction::Control));
        CHECK(isLegal(top, GrappleAction::Choke) == (p == GroundPosition::BackControl || p == GroundPosition::Mount));
        CHECK(isLegal(top, GrappleAction::Armbar) == (p == GroundPosition::Mount || p == GroundPosition::SideControl));
        CHECK(isLegal(bottom, GrappleAction::Sweep) == (p == GroundPosition::FullGuard || p == GroundPosition::HalfGuard));
        CHECK(isLegal(bottom, GrappleAction::Escape) == (p != GroundPosition::FullGuard));
        CHECK(!isLegal(bottom, GrappleAction::Control) && !isLegal(top, GrappleAction::Escape));
        const bool guard = p == GroundPosition::FullGuard || p == GroundPosition::HalfGuard;
        CHECK(isLegal(top, GrappleAction::StandUp) == guard && isLegal(bottom, GrappleAction::StandUp) == guard);
        CHECK(isLegal(bottom, GrappleAction::GroundStrike) == (p == GroundPosition::FullGuard));
    }
    s.submission.kind = SubmissionKind::Choke; s.submission.attacker = 0;
    CHECK(legalGrappleMask(s, 0, 90) == ((1u << 0) | (1u << static_cast<int>(GrappleAction::Choke))));
    CHECK(legalGrappleMask(s, 1, 90) == ((1u << 0) | (1u << static_cast<int>(GrappleAction::DefendSubmission))));
}
void contextControls() {
    // SIMPLE buttons -> advanced actions, by position (facing right: forward = right).
    auto map = [](PadState p, AdvancedControlContext ctx) {
        SimpleControls s; return s.translateAdvanced(p, 1, 1.0f / 60.0f, ctx);
    };
    AdvancedControlContext standing, clinch, top, bottom, defending;
    clinch.position = CombatPosition::Clinch;
    top.position = bottom.position = defending.position = CombatPosition::Ground;
    top.top = true; top.ground = bottom.ground = GroundPosition::Mount;
    defending.opponentSubmission = true;
    PadState p;
    p.guard = true; p.grapple = true;
    CHECK(map(p, standing).switchStance && !map(p, standing).hasAttack);
    p = {}; p.dash = true; p.punch = true;
    FighterCommand c = map(p, standing);
    CHECK(c.feint && !c.hasAttack && c.attack == AttackType::Jab);
    p = {}; p.grapple = true;
    c = map(p, standing);
    CHECK(c.hasAttack && c.attack == AttackType::Takedown);   // engine turns it into a takedown attempt
    p.left = true;
    CHECK(map(p, standing).attack == AttackType::Clinch);    // back + grapple: clinch entry
    p = {}; p.guard = true; p.down = true;
    CHECK(map(p, standing).grapple == GrappleAction::DefendTakedown);
    p = {}; p.grappleHeld = true;
    CHECK(map(p, clinch).grapple == GrappleAction::Control);
    p.left = true;
    CHECK(map(p, clinch).grapple == GrappleAction::Disengage);
    p = {}; p.grapple = true; p.right = true;
    CHECK(map(p, clinch).grapple == GrappleAction::Takedown);
    p = {}; p.kick = true;
    c = map(p, clinch);
    CHECK(c.hasAttack && c.attack == AttackType::Clinch);
    p = {}; p.grappleHeld = true;
    CHECK(map(p, top).grapple == GrappleAction::Control && map(p, bottom).grapple == GrappleAction::Escape);
    p.up = true;
    CHECK(map(p, top).grapple == GrappleAction::Choke);
    p.up = false; p.down = true;
    CHECK(map(p, top).grapple == GrappleAction::Armbar);
    p.down = false; p.left = true;
    CHECK(map(p, bottom).grapple == GrappleAction::StandUp);
    p = {}; p.punch = true;
    CHECK(map(p, top).grapple == GrappleAction::GroundStrike && !map(p, top).hasAttack);
    p = {}; p.grapple = true; p.right = true;
    CHECK(map(p, bottom).grapple == GrappleAction::Sweep);
    p = {}; p.guard = true;
    CHECK(map(p, defending).grapple == GrappleAction::DefendSubmission);
    // PRO-style explicit keys
    p = {}; p.stanceSwitch = true;
    CHECK(map(p, standing).switchStance);
    // the context comes from the shared state
    AdvancedState s; s.position = CombatPosition::Ground; s.top = 1; s.ground = GroundPosition::SideControl;
    s.submission.kind = SubmissionKind::Armbar; s.submission.attacker = 1;
    const auto c0 = AdvancedControlContext::from(s, 0), c1 = AdvancedControlContext::from(s, 1);
    CHECK(!c0.top && c1.top && c0.opponentSubmission && c1.ownSubmission && c1.ownKind == SubmissionKind::Armbar);
}
void traceSchema2() {
    MatchConfig c = config(Ruleset::Advanced, 31337);
    FightEnv env(kMakhachev, kOliveira, c);
    env.startRecording("advanced trace", "{}");
    std::mt19937 rng(5);
    for (int i = 0; i < 60 * 90 && !env.match().isOver(); ++i) {
        FighterCommand a, b;
        a.moveDir = i % 200 < 120 ? 1.0f : -0.5f; b.moveDir = -0.6f;
        a.grapple = static_cast<GrappleAction>(rng() % static_cast<unsigned>(GrappleAction::Count));
        b.grapple = static_cast<GrappleAction>(rng() % static_cast<unsigned>(GrappleAction::Count));
        a.hasAttack = rng() % 9 == 0; a.attack = AttackType::Cross; b.guard = rng() % 3 == 0;
        a.switchStance = rng() % 300 == 0; b.feint = rng() % 120 == 0; b.attack = AttackType::Jab;
        env.step(a, b);
    }
    const FightTrace& t = env.trace();
    CHECK(t.header.schemaVersion == 2 && t.header.ruleset == Ruleset::Advanced && !t.steps.empty());
    const auto path = std::filesystem::temp_directory_path() / "ufc_advanced_trace.ufctrace";
    std::string error;
    CHECK(t.save(path.u8string(), &error));
    FightTrace loaded;
    CHECK(FightTrace::load(path.u8string(), loaded, &error));
    CHECK(loaded.steps.size() == t.steps.size() && loaded.header.ruleset == Ruleset::Advanced);
    bool sameCommands = loaded.steps.size() == t.steps.size();
    for (std::size_t i = 0; sameCommands && i < t.steps.size(); ++i)
        sameCommands = loaded.steps[i].a.grapple == t.steps[i].a.grapple && loaded.steps[i].b.feint == t.steps[i].b.feint &&
                       loaded.steps[i].a.switchStance == t.steps[i].a.switchStance && loaded.steps[i].stateHash == t.steps[i].stateHash;
    CHECK(sameCommands);
    TracePlayer player(loaded);
    while (!player.done()) player.stepOnce();
    CHECK(player.verified() && player.stepIndex() == player.stepCount());
    // Removing an effective takedown is detected at exactly that step (the attempt is hashed state).
    // (Removing an illegal request changes nothing - a tactical no-op - and correctly still verifies.)
    {
        FightEnv shot(kMakhachev, kMcGregor, config(Ruleset::Advanced, 4242));
        shot.startRecording("shot", "{}");
        int at = -1;
        for (int i = 0; i < 600 && !shot.match().isOver(); ++i) {
            const float d = std::abs(shot.match().fighter(0).getX() - shot.match().fighter(1).getX());
            const bool fighting = shot.match().rounds().phase() == RoundManager::Phase::Fighting;
            FighterCommand a = walk(1);
            if (at < 0 && fighting && d <= 160) { a = grapple(GrappleAction::Takedown); at = i; }
            shot.step(a, walk(-1));
        }
        CHECK(at >= 0);
        FightTrace removed = shot.trace();
        removed.steps[static_cast<std::size_t>(at)].a.grapple = GrappleAction::None;
        TracePlayer bad(removed);
        while (!bad.done()) bad.stepOnce();
        CHECK(!bad.verified() && bad.mismatchAt() == at);
    }
    // schema-2 text with an invalid grapple value or a Legacy ruleset header is rejected
    std::ifstream in(path, std::ios::binary); std::string text((std::istreambuf_iterator<char>(in)), {});
    in.close();
    auto rejects = [&](const std::string& body) {
        const auto p2 = std::filesystem::temp_directory_path() / "ufc_advanced_bad.ufctrace";
        { std::ofstream out(p2, std::ios::binary); out << body; }
        FightTrace x; return !FightTrace::load(p2.u8string(), x, &error);
    };
    std::string legacyHeader = text; legacyHeader.replace(legacyHeader.find("ruleset=advanced"), 16, "ruleset=legacy");
    CHECK(rejects(legacyHeader));
    std::string schema1 = text; schema1.replace(0, 10, "UFCTRACE 1");
    CHECK(rejects(schema1));
    const auto bodyStart = text.find("---\n") + 4;
    const auto lineEnd = text.find('\n', bodyStart);
    std::string line = text.substr(bodyStart, lineEnd - bodyStart);
    std::istringstream fields(line); std::vector<std::string> tokens; for (std::string tok; fields >> tok;) tokens.push_back(tok);
    CHECK(tokens.size() == 23);   // 2 x (8 legacy + 3 advanced) + hash
    tokens[10] = "99";            // grapple of side 0
    std::string rebuilt; for (const auto& tok : tokens) rebuilt += tok + ' ';
    rebuilt.pop_back();
    CHECK(rejects(text.substr(0, bodyStart) + rebuilt + text.substr(lineEnd)));
    // Legacy matches still record schema 1 with v1 hashes
    FightEnv legacy(kMakhachev, kOliveira, config(Ruleset::Legacy, 31337));
    legacy.startRecording("legacy", "{}");
    for (int i = 0; i < 200; ++i) legacy.step(walk(1), walk(-1));
    CHECK(legacy.trace().header.schemaVersion == 1 && legacy.trace().steps.back().stateHash == hashObservation(legacy.observe()));
}
// Live protocol 2 through LiveProtocol directly (no sockets): negotiation, ruleset selection, strict
// advanced commands, protocol-1 isolation, schema-2 hashes equal to a local FightEnv.
void liveProtocol2() {
    LiveProtocol proto;
    double now = 0;
    auto send = [&](int conn, const std::string& line) {
        std::vector<LiveOutgoing> out; proto.handle(conn, line, now, out);
        json::Value v; std::string e;
        for (const auto& o : out) if (o.conn == conn) { json::parse(o.text, v, &e); return v; }
        return v;
    };
    auto ok = [](const json::Value& v) { return v.isObject() && v.find("ok") && v.at("ok").asBool(); };
    auto code = [](const json::Value& v) {
        return v.isObject() && v.find("error") ? v.at("error").at("code").asString() : std::string();
    };
    json::Value r = send(1, R"({"id":1,"op":"hello","protocol":2,"client":"t"})");
    CHECK(ok(r) && r.at("protocol").asInt() == 2 && r.find("rulesets"));
    CHECK(ok(send(2, R"({"id":1,"op":"hello","protocol":1,"client":"old"})")));
    // protocol 1 cannot select a ruleset
    CHECK(code(send(2, R"({"id":2,"op":"create","ruleset":"advanced"})")) == "protocol_required");
    r = send(1, R"({"id":2,"op":"create","fighter_a":7,"fighter_b":1,"ruleset":"advanced","controllers":["external","external"]})");
    CHECK(ok(r));
    const std::string sid = r.at("session").asString();
    const std::string token = r.at("owner_token").asString();
    CHECK(code(send(1, R"({"id":3,"op":"create","ruleset":"expert"})")) == "bad_request");
    // a protocol-1 connection may not touch the advanced session (no reinterpretation)
    CHECK(code(send(2, R"({"id":3,"op":"observe","session":")" + sid + R"("})")) == "protocol_required");
    r = send(1, R"({"id":4,"op":"reset","session":")" + sid + R"(","seed":77})");
    CHECK(ok(r) && r.at("observation").find("advanced"));
    // the server's schema-2 hash equals a local FightEnv driven with the same commands
    FightEnv local(7, 1, config(Ruleset::Advanced, FightEnv::nativeSeedFor(77)));
    auto cmdJson = [](const FighterCommand& c) { return LiveProtocol::commandJson(c, true).dump(); };
    bool hashesMatch = true;
    for (int step = 0; step < 900; ++step) {
        FighterCommand a = walk(1), b = walk(-1);
        if (step > 150 && step % 40 == 0) a.grapple = GrappleAction::Takedown;
        if (step % 7 == 0) a.grapple = a.grapple == GrappleAction::None ? GrappleAction::Control : a.grapple;
        if (step % 50 == 25) b.grapple = GrappleAction::DefendTakedown;
        r = send(1, R"({"id":)" + std::to_string(10 + step) + R"(,"op":"step","session":")" + sid + R"(","step":)" +
                    std::to_string(step) + R"(,"actions":{"0":)" + cmdJson(a) + R"(,"1":)" + cmdJson(b) + "}}");
        if (!ok(r)) { hashesMatch = false; break; }
        local.step(a, b);
        std::ostringstream hex; hex << std::hex << hashObservationV2(local.observe(), &local.match().advanced());
        std::string expected = hex.str(); expected = std::string(16 - expected.size(), '0') + expected;
        hashesMatch &= r.at("transition").at("hash").asString() == expected;
        if (local.match().isOver()) break;
    }
    CHECK(hashesMatch);
    CHECK(local.match().advanced().position != CombatPosition::Standing ||
          local.match().stats(0).grappling().takedownAttempts > 0);
    // advanced commands must carry all three advanced fields; Legacy sessions refuse them
    const std::string missing = R"({"moveDir":0,"fastStep":false,"guard":false,"slip":false,"duck":false,"hasAttack":false,"attack":0,"special":false})";
    r = send(1, R"({"id":2000,"op":"step","session":")" + sid + R"(","step":)" +
                std::to_string(local.match().isOver() ? 0 : 900) + R"(,"actions":{"0":)" + missing + R"(,"1":)" + missing + "}}");
    CHECK(code(r) == "invalid_action" || code(r) == "episode_over" || code(r) == "stale_step");
    r = send(1, R"({"id":2001,"op":"create","fighter_a":0,"fighter_b":1})");
    CHECK(ok(r));
    const std::string legacy = r.at("session").asString();
    CHECK(ok(send(1, R"({"id":2002,"op":"reset","session":")" + legacy + R"(","seed":5})")));
    FighterCommand extra; extra.grapple = GrappleAction::Takedown;
    r = send(1, R"({"id":2003,"op":"step","session":")" + legacy + R"(","step":0,"actions":{"0":)" + cmdJson(extra) +
                R"(,"1":)" + missing + "}}");
    CHECK(code(r) == "invalid_action");
    (void)token;
}
// The game's finishing highlight re-simulates the recorded (dt, command, command) stream of a match in a new Match.
void highlightResimulation() {
    for (Ruleset r : {Ruleset::Legacy, Ruleset::Advanced}) {
        for (unsigned seed : {11u, 12u, 13u}) {
            MatchConfig c = config(r, seed);                   // single player vs the built-in AI (side 1)
            c.difficulty = Difficulty::Hard; c.adaptiveAI = true;
            Match real(FighterFactory::create(kMakhachev), FighterFactory::create(kOliveira), c);
            std::mt19937 rng(seed);
            struct Step { float dt; FighterCommand a; };
            std::vector<Step> log;
            for (int i = 0; i < 60 * 240 && !real.isOver(); ++i) {
                const float dt = std::uniform_real_distribution<float>(0.008f, 0.034f)(rng);   // irregular frames
                FighterCommand a; a.moveDir = (i / 50) % 3 == 0 ? 1.0f : -0.3f;
                a.hasAttack = rng() % 9 == 0; a.attack = static_cast<AttackType>(rng() % 8);
                if (r == Ruleset::Advanced && rng() % 13 == 0) a.grapple = static_cast<GrappleAction>(1 + rng() % 12);
                log.push_back({dt, a});
                real.update(dt, a, FighterCommand{}); real.drainEvents();
            }
            Match again(FighterFactory::create(kMakhachev), FighterFactory::create(kOliveira), c);
            for (const auto& s : log) { again.update(s.dt, s.a, FighterCommand{}); again.drainEvents(); }
            CHECK(hashObservationV2(FightEnv::observe(real), &real.advanced()) ==
                  hashObservationV2(FightEnv::observe(again), &again.advanced()));
            CHECK(real.result().method == again.result().method && real.result().winner == again.result().winner);
        }
    }
}

void commentaryRules() {
    std::vector<MatchEvent> ev;
    auto e = [](MatchEvent::Type t, int f) { MatchEvent m{t, f, "", 0, 0, 0, AttackType::Jab, false}; return m; };
    ev = {e(MatchEvent::Type::Hit, 0), e(MatchEvent::Type::ClinchEntered, 1), e(MatchEvent::Type::KO, 0), e(MatchEvent::Type::Knockdown, 0)};
    Commentary a(7), b(7);
    const std::array<std::string, 2> names{"Alpha", "Bravo"};
    const auto la = a.onEvents(ev, 10.0f, names), lb = b.onEvents(ev, 10.0f, names);
    CHECK(la.size() == 2 && la[0].source == MatchEvent::Type::KO && la[1].source == MatchEvent::Type::Knockdown);
    CHECK(la[0].text == lb[0].text && la[1].text == lb[1].text);          // deterministic per seed
    bool sourced = true;
    for (const auto& l : la) sourced &= std::any_of(ev.begin(), ev.end(), [&](const MatchEvent& m) { return m.type == l.source; });
    CHECK(sourced && la[0].text.find("Alpha") != std::string::npos);
    // rate limit for low-priority lines, none for important ones
    Commentary c(1);
    CHECK(c.onEvents({e(MatchEvent::Type::ClinchEntered, 0)}, 1.0f, names).size() == 1);
    CHECK(c.onEvents({e(MatchEvent::Type::ClinchEntered, 0)}, 1.5f, names).empty());
    CHECK(c.onEvents({e(MatchEvent::Type::TakedownLanded, 1)}, 1.6f, names).size() == 1);
    CHECK(c.onEvents({e(MatchEvent::Type::Hit, 0), e(MatchEvent::Type::Blocked, 1)}, 9.0f, names).empty());   // no template, no line
    Commentary off(1); off.setEnabled(false);
    CHECK(off.onEvents(ev, 1.0f, names).empty());
    // frequent commentary halves the gap; important lines are never held back
    Commentary often(1); often.setMinGap(Commentary::kMinGap * 0.5f);
    CHECK(often.onEvents({e(MatchEvent::Type::ClinchEntered, 0)}, 1.0f, names).size() == 1);
    CHECK(often.onEvents({e(MatchEvent::Type::CounterHit, 0)}, 1.9f, names).size() == 1);
    CHECK(often.onEvents({e(MatchEvent::Type::CounterHit, 0)}, 2.2f, names).empty());
    // simultaneous events: at most two lines, the most important first, each naming its own fighter
    Commentary many(2);
    const auto lm = many.onEvents({e(MatchEvent::Type::ClinchEntered, 0), e(MatchEvent::Type::TakedownLanded, 1),
                                   e(MatchEvent::Type::SubmissionAttempt, 0), e(MatchEvent::Type::TKO, 1)}, 30.0f, names);
    CHECK(lm.size() == 2 && lm[0].source == MatchEvent::Type::TKO && lm[0].fighter == 1 && lm[1].priority == 3);
    // reset restores the template stream
    Commentary r1(9), r2(9);
    r1.onEvents(ev, 1.0f, names); r1.reset(9);
    CHECK(r1.onEvents(ev, 1.0f, names)[0].text == r2.onEvents(ev, 1.0f, names)[0].text);
    // profile settings: absent keys keep 2.3.0 files unchanged; values round-trip; bad values are rejected
    PlayerProfile p;
    CHECK(p.serialize().find("commentary=") == std::string::npos && p.serialize().find("highlight=") == std::string::npos);
    p.commentary = 0; p.highlight = 2;
    PlayerProfile q; CHECK(q.deserialize(p.serialize()) && q.commentary == 0 && q.highlight == 2);
    std::string bad = p.serialize(); bad.replace(bad.find("commentary=0"), 12, "commentary=7");
    PlayerProfile z; CHECK(!z.deserialize(bad));
    // commentary never consumes simulation random numbers: a match with commentary equals one without
    MatchConfig cfg = config(Ruleset::Advanced, 5); cfg.spectate = true;
    Match m1(FighterFactory::create(kOliveira), FighterFactory::create(kMakhachev), cfg);
    Match m2(FighterFactory::create(kOliveira), FighterFactory::create(kMakhachev), cfg);
    Commentary talk(3);
    for (int i = 0; i < 3000 && !m1.isOver(); ++i) {
        m1.update(1.0f / 60.0f, FighterCommand{}, FighterCommand{}); talk.onEvents(m1.drainEvents(), m1.fightSeconds(), names);
        m2.update(1.0f / 60.0f, FighterCommand{}, FighterCommand{}); m2.drainEvents();
    }
    CHECK(hashObservationV2(FightEnv::observe(m1), &m1.advanced()) == hashObservationV2(FightEnv::observe(m2), &m2.advanced()));
}
}  // namespace

int main() {
    run("finishing highlight: recorded update stream re-simulates exactly", highlightResimulation);
    run("commentary: priority, determinism, sourced lines, rate limit, neutrality", commentaryRules);
    run("live protocol 2: negotiation, ruleset, strict commands, hash equality", liveProtocol2);
    run("trace schema 2: round trip, verification, tamper detection, strict parsing", traceSchema2);
    run("context-sensitive SIMPLE / PRO controls by position", contextControls);
    run("legacy ruleset ignores advanced command fields (hash per step)", legacyIgnoresAdvancedFields);
    run("legality table per position and role", legalityTable);
    run("stance switching: timing, cost, lockout, stance relation", stanceSwitching);
    run("feints: no damage, no active window, reveal, chain cost", feints);
    run("clinch: entry, control contest, strike limits, break", clinchEntryControlAndBreak);
    run("takedown, ground position chain, back choke finish, terminal once", takedownsAndGroundChain);
    run("sprawl defends takedowns, failed-shot recovery", sprawlDefendsTakedown);
    run("submission escape, reversal and abandonment", submissionEscapeAndReversal);
    run("escapes, sweeps (fail and success), stand-up", escapesSweepsAndStandUps);
    run("ground strikes, guard, referee stoppage", groundStrikesGuardAndTko);
    run("cage: clinch drive, pinned time, wall walk", cageInteraction);
    run("referee break, bell stand-up, grappling score cap", roundEndAndRefereeBreak);
    run("random inputs: shared-state invariants, terminal once", randomInvariants);
    run("physical-side symmetry (mirrored scripts)", physicalSideSymmetry);
    run("determinism per seed (native advanced AI)", determinismAndSeeds);
    run("native advanced AI bouts finish and grapple", nativeAdvancedBouts);
    run("no instant-escape submission loops (start cost, retry lockout)", noSubmissionLoops);
    std::cout << "Checks: " << checks << ", failures: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}
