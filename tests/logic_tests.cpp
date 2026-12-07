#include "ReplayTrace.h"
#include "ReplayStatus.h"
#include "LiveServer.h"
#include "MiniJson.h"
#include "NativeController.h"
#include "AIController.h"
#include "AttackData.h"
#include "CombatSystem.h"
#include "ComboSystem.h"
#include "DamageSystem.h"
#include "FighterFactory.h"
#include "FightStatistics.h"
#include "Match.h"
#include "RoundManager.h"
#include "Championship.h"
#include "PlayerProfile.h"
#include "SimpleControls.h"
#include "FightEnv.h"
#include "CornerAdvisor.h"
#include "Tournament.h"
#include "../tools/ScriptedBots.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <exception>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// True when environment variable `name` is exactly "1" (portable, no MSVC getenv deprecation).
static bool envFlagSet(const char* name) {
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t length = 0;
    const bool on = _dupenv_s(&value, &length, name) == 0 && value && std::string(value) == "1";
    std::free(value);
    return on;
#else
    const char* value = std::getenv(name);
    return value && std::string(value) == "1";
#endif
}

namespace {
int checks = 0;
int failures = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
    std::cerr << "  FAIL " << __FILE__ << ':' << __LINE__ << " : " #condition "\n"; } } while (false)
bool near(float a, float b, float epsilon = .002f) { return std::abs(a - b) <= epsilon; }

struct Pair {
    std::unique_ptr<Fighter> a = FighterFactory::create(0);
    std::unique_ptr<Fighter> b = FighterFactory::create(1);
    ComboSystem combo;
    CombatSystem combat;
    explicit Pair(float distance = 100) { a->resetForMatch(800, 1); b->resetForMatch(800 + distance, -1); }
    HitReport strike(AttackType attack, float roll = .999f) {
        CHECK(a->attack(attack));
        a->update(a->currentAttack().startupTime);
        return combat.resolve(*a, *b, combo, roll);
    }
};
void advance(Match& match, float duration, const FighterCommand& command = {}) {
    const int frames = static_cast<int>(std::ceil(duration * 120));
    for (int i = 0; i < frames; ++i) match.update(1.0f / 120, command);
}
bool hasText(const std::vector<MatchEvent>& events, const std::string& text) {
    for (const auto& e : events) if (e.text == text) return true;
    return false;
}

void dataAndRoster() {
    CHECK(FighterFactory::count() == 8);
    const float damage[]{5, 10, 13, 15, 9, 12, 15, 22, 8, 10};
    const float stamina[]{4, 8, 10, 12, 7, 10, 14, 20, 15, 9};
    for (int i = 0; i < 10; ++i) {
        const auto& data = AttackData::get(static_cast<AttackType>(i));
        CHECK(near(data.damage, damage[i])); CHECK(near(data.staminaCost, stamina[i]));
        CHECK(data.activeTime > 0); CHECK(data.totalTime() > data.startupTime);
        CHECK(std::string(toString(data.type)) != "Unknown");
    }
    std::set<std::string> names;
    std::set<std::string> strategies;
    for (int i = 0; i < 8; ++i) {
        auto fighter = FighterFactory::create(i);
        const SpecialMove special = fighter->specialAttack(); // dispatch through the abstract base
        names.insert(special.name);
        CHECK(special.name == FighterFactory::roster()[i].specialName);
        CHECK(!special.steps.empty());
        CHECK(special.staminaCost >= 25 && special.staminaCost <= 40);
        CHECK(special.cooldown >= 7 && special.cooldown <= 12);
        CHECK(FighterFactory::create(fighter->profile().id)->getName() == fighter->getName());
        strategies.insert(makeStrategy(fighter->profile().style)->name());
    }
    CHECK(names.size() == 8); CHECK(strategies.size() == 8);
    bool threw = false;
    try { FighterFactory::create(-1); } catch (const std::out_of_range&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { AttackData::get(AttackType::Special); } catch (const std::out_of_range&) { threw = true; }
    CHECK(threw);
}
void statistics() {
    FightStatistics stats;
    CHECK(stats.accuracy() == 0.0);
    stats.recordAttempt(); stats.recordAttempt(); stats.recordLanded(Target::Head, 10); stats.recordBlockedDamage(2);
    CHECK(stats.totalStrikes() == 2); CHECK(stats.landedStrikes() == 1); CHECK(stats.accuracy() == 50.0);
    CHECK(stats.headStrikes() == 1); CHECK(near(stats.damageDealt(), 12)); CHECK(near(stats.roundDamage(), 12));
    stats.recordKnockdown(); stats.recordSpecial(); stats.recordCombo(3); stats.recordCombo(2);
    CHECK(stats.longestCombo() == 3); CHECK(stats.knockdowns() == 1); CHECK(stats.specialMoves() == 1);
    stats.resetRound(); CHECK(stats.roundAttempts() == 0); CHECK(stats.roundKnockdowns() == 0);
    CHECK(stats.totalStrikes() == 2); CHECK(stats.knockdowns() == 1);
    stats.reset(); CHECK(stats.accuracy() == 0.0); CHECK(stats.damageDealt() == 0);
}
void resourceClampsAndExhaustion() {
    Pair p;
    p.a->spendStamina(1000); CHECK(p.a->getStamina() == 0);
    CHECK(!p.a->attack(AttackType::Jab));
    p.a->recoverStamina(19); CHECK(!p.a->attack(AttackType::Jab));
    p.a->recoverStamina(1); CHECK(p.a->attack(AttackType::Jab));
    p.a->recoverStamina(1000); CHECK(p.a->getStamina() == 100);
    p.a->spendStamina(-50); CHECK(p.a->getStamina() == 100);
    p.a->takeDamage(-30, Target::Head, 0); CHECK(p.a->getHealth() == 100);
    p.a->takeDamage(1000, Target::Head, 0); CHECK(p.a->getHealth() == 0); CHECK(p.a->getHeadDamage() == 100);
    CHECK(p.a->isKnockedOut()); CHECK(!p.a->attack(AttackType::Jab));
    p.a->resetForMatch(800, 1);
    CHECK(p.a->attack(AttackType::Cross)); CHECK(p.a->getStamina() == 92);
    p.a->update(.7f); CHECK(near(p.a->getStamina(), 92));
    p.a->update(.4f); CHECK(p.a->getStamina() > 92);
    p.a->update(20); CHECK(p.a->getStamina() == 100);
    p.a->spendStamina(81); CHECK(!p.a->attack(AttackType::Hook)); CHECK(p.a->attack(AttackType::Jab));
    p.a->resetForMatch(800, 1); p.a->spendStamina(100); p.a->recoverStamina(6);
    CHECK(!p.a->attack(AttackType::Jab)); CHECK(p.a->dodge(DodgeKind::Slip));
}
void staminaBandsAndBodyParts() {
    Pair p;
    CHECK(near(p.a->staminaDamageFactor(), 1));
    p.a->spendStamina(21); CHECK(near(p.a->staminaDamageFactor(), .92f));
    p.a->spendStamina(30); CHECK(near(p.a->staminaDamageFactor(), .8f));
    p.a->spendStamina(30); CHECK(near(p.a->staminaDamageFactor(), .65f));
    p.a->resetForMatch(800, 1);
    const float speed = p.a->moveSpeed();
    p.a->takeDamage(20, Target::Leg, 0); CHECK(p.a->getLegDamage() == 20); CHECK(p.a->moveSpeed() < speed);
    CHECK(p.a->getHeadDamage() == 0); CHECK(p.a->getBodyDamage() == 0);
    p.a->takeDamage(10, Target::Body, 0); CHECK(p.a->getBodyDamage() == 10); CHECK(p.a->getStamina() < 100);
    p.a->takeDamage(5, Target::Head, 0); CHECK(p.a->getHeadDamage() == 5);
    p.a->spendStamina(50); p.b->spendStamina(52);
    const float beforeA = p.a->getStamina(), beforeB = p.b->getStamina();
    p.a->update(.5f); p.b->update(.5f);
    CHECK(p.a->getStamina() - beforeA < p.b->getStamina() - beforeB);
}
void movementAndGeometry() {
    Pair p;
    p.a->move(-1, 100, false); CHECK(p.a->getX() == kArenaLeft);
    p.a->move(1, 100, false); CHECK(p.a->getX() == kArenaRight);
    p.a->resetForMatch(760, 1); p.b->resetForMatch(1160, -1);
    for (int i = 0; i < 1000; ++i) {
        p.a->move(1, .016f, true); p.b->move(-1, .016f, true); CombatSystem::separate(*p.a, *p.b);
        CHECK(p.b->getX() - p.a->getX() >= 2 * kBodyHalfWidth - .001f);
    }
    p.a->move(1, 10, false); p.b->move(-1, 10, false); CombatSystem::separate(*p.a, *p.b);
    CHECK(p.a->getX() < p.b->getX());
    p.a->setX(kArenaLeft - 100); p.b->setX(kArenaLeft); CombatSystem::separate(*p.a, *p.b);
    CHECK(p.a->getX() == kArenaLeft); CHECK(near(p.b->getX() - p.a->getX(), 90));
    p.a->resetForMatch(800, 1);
    CHECK(near(p.a->hurtbox().w, 80)); CHECK(near(p.a->hurtbox().h, kFighterHeight));
    const float normalSpeed = p.a->moveSpeed(); p.a->guard(true); CHECK(near(p.a->moveSpeed(), normalSpeed * .5f));
    p.a->guard(false); CHECK(p.a->dodge(DodgeKind::Duck)); CHECK(near(p.a->hurtbox().h, kFighterHeight * .65f));
    const float x = p.a->getX(); p.a->move(1, .1f, false); CHECK(p.a->getX() == x);
}
void hitRangeAndOnce() {
    Pair p(140);
    const auto report = p.strike(AttackType::Jab);
    CHECK(report.happened); CHECK(report.result.outcome == HitOutcome::Hit); CHECK(p.b->getHealth() < 100);
    const float health = p.b->getHealth();
    CHECK(!p.combat.resolve(*p.a, *p.b, p.combo, .99f).happened); CHECK(p.b->getHealth() == health);
    Pair far(200); CHECK(!far.strike(AttackType::Jab).happened); CHECK(far.b->getHealth() == 100);
    far.a->update(.1f); CHECK(far.a->popWhiffed()); CHECK(!far.a->popWhiffed());
    Pair edge(155); CHECK(edge.strike(AttackType::Jab).happened);
    Pair behind; behind.a->setFacing(-1); CHECK(!behind.strike(AttackType::Jab).happened);
}
void guardAndCounters() {
    Pair plain; const auto hit = plain.strike(AttackType::Cross);
    Pair guarded; guarded.b->guard(true); const auto block = guarded.strike(AttackType::Cross);
    CHECK(block.result.outcome == HitOutcome::Blocked); CHECK(block.result.hitStun == 0);
    CHECK(near(block.result.hpDamage, hit.result.hpDamage * .25f));
    CHECK(!block.result.knockdown);
    Pair counter; CHECK(counter.b->attack(AttackType::HighKick)); const auto c = counter.strike(AttackType::Cross);
    CHECK(c.result.outcome == HitOutcome::CounterHit); CHECK(near(c.result.hpDamage, hit.result.hpDamage * 1.3f));
    CHECK(counter.b->attackPhase() == AttackPhase::None);
    Pair grapple; grapple.b->guard(true); const auto takedown = grapple.strike(AttackType::Takedown);
    CHECK(takedown.result.outcome == HitOutcome::Hit); CHECK(grapple.b->isDown());
    CHECK(grapple.b->knockdownsSuffered() == 0); CHECK(!takedown.result.knockdown);
    CHECK(grapple.b->getStamina() <= 85);
}
void dodges() {
    Pair p;
    CHECK(p.b->dodge(DodgeKind::Slip)); const auto dodge = p.strike(AttackType::Jab);
    CHECK(dodge.result.outcome == HitOutcome::PerfectDodge); CHECK(p.b->getHealth() == 100);
    p.a->update(.09f + .15f + .1f); CHECK(p.a->attackPhase() == AttackPhase::Recovery);
    p.a->update(.16f); CHECK(p.a->attackPhase() == AttackPhase::None);
    Pair late; CHECK(late.b->dodge(DodgeKind::Duck)); late.b->update(.2f);
    CHECK(late.strike(AttackType::Cross).result.outcome == HitOutcome::Dodged);
    Pair body; CHECK(body.b->dodge(DodgeKind::Duck)); CHECK(body.strike(AttackType::BodyPunch).result.outcome == HitOutcome::Hit);
    Pair leg; CHECK(leg.b->dodge(DodgeKind::Slip)); CHECK(leg.strike(AttackType::LowKick).result.outcome == HitOutcome::Hit);
    Pair grab; CHECK(grab.b->dodge(DodgeKind::Duck)); CHECK(grab.strike(AttackType::Takedown).result.outcome == HitOutcome::PerfectDodge);
}
void bufferingAndSpecials() {
    Pair p;
    CHECK(p.a->attack(AttackType::Jab)); p.a->update(.20f);
    CHECK(p.a->attackPhase() == AttackPhase::Recovery);
    CHECK(p.a->attack(AttackType::Hook)); CHECK(p.a->attack(AttackType::Cross)); // one slot, latest wins
    p.a->update(.15f); CHECK(p.a->currentAttack().type == AttackType::Cross); CHECK(p.a->getState() == FighterState::Attacking);
    p.a->resetForMatch(800, 1); CHECK(p.a->attack(AttackType::HighKick)); p.a->update(.55f);
    CHECK(p.a->attack(AttackType::Jab)); p.a->update(.60f); CHECK(p.a->attackPhase() == AttackPhase::None); // expired
    p.a->resetForMatch(800, 1); CHECK(p.a->useSpecial()); CHECK(!p.a->useSpecial());
    const float spent = p.a->getStamina(); CHECK(near(spent, 68));
    p.a->update(3);
    AttackData data; bool special = false; int count = 0;
    while (p.a->popStartedAttack(data, special)) { CHECK(special); ++count; }
    CHECK(count == 4); CHECK(!p.a->isPerformingSpecial()); CHECK(!p.a->useSpecial());
    p.a->resetForMatch(800, 1); CHECK(p.a->useSpecial()); p.a->takeDamage(1, Target::Body, .2f); p.a->update(3);
    count = 0; while (p.a->popStartedAttack(data, special)) ++count;
    CHECK(count == 1); CHECK(!p.a->isPerformingSpecial());
    auto volk = FighterFactory::create(3); volk->resetForMatch(800, 1); CHECK(volk->useSpecial()); CHECK(volk->isInvulnerable());
    volk->update(.29f); CHECK(volk->isInvulnerable()); CHECK(!volk->isAttackActive());
    volk->update(.02f); CHECK(!volk->isInvulnerable());
}
void combos() {
    ComboSystem combo;
    CHECK(combo.registerInput(ComboKey::J).name.empty()); combo.update(.2f);
    CHECK(combo.registerInput(ComboKey::K).name == "One-Two"); combo.update(.2f);
    CHECK(combo.registerInput(ComboKey::L).name == "One-Two-Hook");
    CHECK(near(combo.consumePendingBonus().damageMult, 1.2f)); CHECK(combo.consumePendingBonus().name.empty());
    for (const auto& def : ComboSystem::definitions()) {
        combo.reset(); ComboBonus bonus;
        for (const auto key : def.keys) { bonus = combo.registerInput(key); combo.update(.8f); }
        CHECK(bonus.name == def.name);
    }
    combo.reset(); combo.registerInput(ComboKey::J); combo.update(1); CHECK(combo.registerInput(ComboKey::K).name.empty());
    CHECK(combo.registerLandedHit() == 1); combo.update(.2f); CHECK(combo.registerLandedHit() == 2);
    combo.breakChain(); CHECK(combo.currentChain() == 0); CHECK(combo.longestChain() == 2);
    combo.registerLandedHit(); combo.update(1.3f); CHECK(combo.currentChain() == 0);
    Pair leg; leg.combo.registerInput(ComboKey::J); leg.combo.registerInput(ComboKey::K); leg.combo.registerInput(ComboKey::N);
    const auto hit = leg.strike(AttackType::LowKick);
    CHECK(near(leg.b->getLegDamage(), hit.result.hpDamage + 6));
}
void knockdownsAndGrapples() {
    Pair p; const auto knockdown = p.strike(AttackType::Hook, 0);
    CHECK(knockdown.result.knockdown); CHECK(p.b->isDown()); CHECK(p.b->knockdownsSuffered() == 1);
    p.a->update(1); CHECK(p.a->attack(AttackType::Jab)); p.a->update(.1f);
    CHECK(!p.combat.resolve(*p.a, *p.b, p.combo, 0).happened);
    p.b->update(2.5f); CHECK(!p.b->isDown()); CHECK(p.b->isInvulnerable());
    CHECK(!p.combat.resolve(*p.a, *p.b, p.combo, 0).happened);
    p.b->update(1); CHECK(!p.b->isInvulnerable());
    for (int roster : {6, 7}) {
        auto fighter = FighterFactory::create(roster); fighter->resetForMatch(800, 1);
        auto defender = FighterFactory::create(0); defender->resetForMatch(900, -1);
        CHECK(fighter->useSpecial()); fighter->update(fighter->currentAttack().startupTime);
        ComboSystem combo; CombatSystem combat;
        const auto report = combat.resolve(*fighter, *defender, combo, .99f);
        CHECK(report.happened); CHECK(!report.result.submission); CHECK(defender->isDown());
        CHECK(defender->knockdownsSuffered() == 0); CHECK(near(report.result.staminaDamage, 25));
        defender->update(roster == 6 ? 1.5f : 2.0f); CHECK(!defender->isDown());
    }
    auto oliveira = FighterFactory::create(6); oliveira->resetForMatch(800, 1);
    auto defender = FighterFactory::create(0); defender->resetForMatch(900, -1); defender->spendStamina(85);
    CHECK(oliveira->useSpecial()); oliveira->update(oliveira->currentAttack().startupTime);
    ComboSystem combo; CombatSystem combat;
    CHECK(combat.resolve(*oliveira, *defender, combo, 0).result.submission);
}
void roundsAndJudging() {
    RoundManager rounds;
    CHECK(rounds.displaySeconds() == 300); CHECK(rounds.update(2) == RoundManager::Event::FightStarted);
    rounds.update(1); CHECK(near(rounds.timeLeft(), 59)); CHECK(rounds.displaySeconds() == 295);
    FightStatistics a, b; a.recordAttempt(); a.recordLanded(Target::Head, 10);
    for (int r = 1; r <= 3; ++r) {
        CHECK(rounds.update(60) == RoundManager::Event::RoundTimeUp); rounds.scoreRound(a, b); rounds.scoreRound(a, b);
        CHECK(rounds.scorecards().size() == static_cast<std::size_t>(r));
        if (r != 3) {
            CHECK(rounds.update(5) == RoundManager::Event::BreakOver); CHECK(rounds.update(1) == RoundManager::Event::None);
            rounds.startNextRound(); CHECK(rounds.update(2) == RoundManager::Event::FightStarted);
        }
    }
    CHECK(rounds.phase() == RoundManager::Phase::Finished); CHECK(rounds.totalScore()[0] == 30); CHECK(rounds.totalScore()[1] == 27);
    RoundManager dominant; a.recordKnockdown(); dominant.scoreRound(a, b); CHECK(dominant.totalScore()[1] == 8);
    RoundManager draw; draw.scoreRound(b, b); CHECK(draw.totalScore()[0] == 10 && draw.totalScore()[1] == 10);
    RoundManager untimed(true); untimed.update(2); untimed.update(10000); CHECK(untimed.phase() == RoundManager::Phase::Fighting);
    CHECK(untimed.timeLeft() == 60);
}
void aiCommands() {
    Pair p(400);
    AIController ai(p.a->profile().style, Difficulty::Hard, 123);
    auto cmd = ai.update(*p.a, *p.b, .1f); CHECK(cmd.moveDir > 0);
    p.a->spendStamina(85); cmd = ai.update(*p.a, *p.b, .1f); CHECK(cmd.guard); CHECK(cmd.moveDir < 0);
    ai.setStationary(true); cmd = ai.update(*p.a, *p.b, 1);
    CHECK(cmd.moveDir == 0 && !cmd.guard && !cmd.slip && !cmd.duck && !cmd.hasAttack && !cmd.special && !cmd.fastStep);
    const auto easy = DifficultyParams::forLevel(Difficulty::Easy), champion = DifficultyParams::forLevel(Difficulty::Champion);
    CHECK(easy.reactionTime > champion.reactionTime); CHECK(easy.defendChance < champion.defendChance);
    CHECK(easy.aggression < champion.aggression); CHECK(easy.smartChoice < champion.smartChoice);
    // The same seed and observations must yield the same commands.
    AIController x(FightStyle::AllRounder, Difficulty::Normal, 7), y(FightStyle::AllRounder, Difficulty::Normal, 7);
    p.a->resetForMatch(800, 1); p.b->resetForMatch(940, -1);
    for (int i = 0; i < 100; ++i) {
        const auto one = x.update(*p.a, *p.b, .02f), two = y.update(*p.a, *p.b, .02f);
        CHECK(one.moveDir == two.moveDir && one.attack == two.attack && one.hasAttack == two.hasAttack && one.special == two.special);
    }
}
void matchKOAndRestart() {
    Match immediate(FighterFactory::create(0), FighterFactory::create(1), Difficulty::Easy, false, 42);
    immediate.fighter(1).takeDamage(1000, Target::Head, 0); immediate.update(.01f, {});
    CHECK(immediate.isOver()); CHECK(immediate.result().method == FinishMethod::KO);
    Match match(FighterFactory::create(0), FighterFactory::create(1), Difficulty::Easy, false, 42);
    FighterCommand jab; jab.hasAttack = true;
    match.update(.1f, jab); CHECK(match.stats(0).totalStrikes() == 0); CHECK(match.fighter(0).getStamina() == 100);
    advance(match, 2); CHECK(match.rounds().phase() == RoundManager::Phase::Fighting);
    CHECK(hasText(match.drainEvents(), "FIGHT!"));
    match.fighter(0).setX(800); match.fighter(1).setX(900); match.fighter(1).takeDamage(99, Target::Body, 2);
    match.update(.01f, jab); advance(match, .15f);
    CHECK(match.isOver()); CHECK(match.result().method == FinishMethod::KO); CHECK(match.result().winner == 0);
    CHECK(match.fighter(0).getState() == FighterState::Victory); CHECK(match.fighter(1).isKnockedOut());
    CHECK(match.stats(0).totalStrikes() == 1); CHECK(match.stats(0).landedStrikes() == 1);
    CHECK(hasText(match.drainEvents(), "KO!"));
    advance(match, .5f); CHECK(match.timeSinceEnd() >= .5f);
    match.restart(); CHECK(!match.isOver()); CHECK(match.result().method == FinishMethod::None);
    CHECK(match.stats(0).totalStrikes() == 0 && match.stats(1).totalStrikes() == 0);
    CHECK(match.fighter(0).getHealth() == 100 && match.fighter(1).getHealth() == 100);
    CHECK(match.fighter(0).getStamina() == 100); CHECK(match.rounds().round() == 1);
    CHECK(match.rounds().phase() == RoundManager::Phase::Intro); CHECK(match.rounds().timeLeft() == 60);
    CHECK(match.fighter(0).getX() == 760 && match.fighter(1).getX() == 1160);
    CHECK(match.timeSinceEnd() == 0); CHECK(match.combo(0).currentChain() == 0);
}
void matchDecision() {
    Match match(FighterFactory::create(0), FighterFactory::create(1), Difficulty::Easy, false, 7);
    // Keep the CPU out of contact while exercising real Match round transitions.
    for (int i = 0; i < 2400 && !match.isOver(); ++i) {
        match.fighter(0).setX(kArenaLeft); match.fighter(1).setX(kArenaRight); match.update(.1f, {});
    }
    CHECK(match.isOver()); CHECK(match.result().method == FinishMethod::Draw); CHECK(match.result().winner == -1);
    CHECK(match.result().score[0] == 30 && match.result().score[1] == 30);
    CHECK(match.rounds().round() == 3); CHECK(match.rounds().scorecards().size() == 3);
    const auto events = match.drainEvents(); CHECK(hasText(events, "ROUND 2")); CHECK(hasText(events, "TIME!")); CHECK(hasText(events, "DRAW"));
    Match decision(FighterFactory::create(0), FighterFactory::create(1), Difficulty::Easy, false, 9);
    advance(decision, 2.1f); decision.fighter(0).setX(800); decision.fighter(1).setX(900);
    decision.fighter(1).takeDamage(0, Target::Head, 1);
    FighterCommand jab; jab.hasAttack = true; decision.update(.2f, jab);
    CHECK(decision.stats(0).landedStrikes() == 1);
    for (int i = 0; i < 2400 && !decision.isOver(); ++i) {
        decision.fighter(0).setX(kArenaLeft); decision.fighter(1).setX(kArenaRight); decision.update(.1f, {});
    }
    CHECK(decision.result().method == FinishMethod::Decision); CHECK(decision.result().winner == 0);
}
void matchSpecialStatsAndTraining() {
    Match match(FighterFactory::create(0), FighterFactory::create(1), Difficulty::Hard, true, 10);
    advance(match, 2.1f);
    FighterCommand special; special.special = true; match.update(.01f, special); advance(match, 2.5f);
    CHECK(match.stats(0).specialMoves() == 1); CHECK(match.stats(0).totalStrikes() == 4);
    CHECK(hasText(match.drainEvents(), "El Matador Combination"));
    CHECK(match.stats(1).totalStrikes() == 0); CHECK(match.fighter(1).getX() == 1160);
    match.fighter(1).takeDamage(95, Target::Head, .1f); match.update(.02f, {}); CHECK(match.fighter(1).getHealth() == 100);
    match.fighter(1).takeDamage(1000, Target::Body, 0); match.update(.02f, {});
    CHECK(match.fighter(1).getHealth() == 100); CHECK(!match.fighter(1).isKnockedOut());
    for (int i = 0; i < 4; ++i) { match.fighter(1).knockDown(.01f); match.update(1.1f, {}); }
    match.update(200, {}); CHECK(!match.isOver()); CHECK(match.rounds().round() == 1); CHECK(match.rounds().timeLeft() == 60);
}
void matchTKOAndSubmission() {
    Match tko(FighterFactory::create(0), FighterFactory::create(1), Difficulty::Easy, false, 3);
    advance(tko, 2.1f);
    for (int i = 0; i < 4; ++i) { tko.fighter(1).knockDown(.01f); tko.fighter(1).update(1.1f); }
    tko.update(.01f, {}); CHECK(tko.isOver()); CHECK(tko.result().method == FinishMethod::TKO); CHECK(tko.result().winner == 0);
    bool submitted = false;
    // Search deterministic seeds, never rely on a probabilistic test assertion.
    for (unsigned seed = 1; seed <= 20 && !submitted; ++seed) {
        Match match(FighterFactory::create(6), FighterFactory::create(0), Difficulty::Easy, false, seed);
        advance(match, 2.1f); match.fighter(0).setX(800); match.fighter(1).setX(900);
        match.fighter(1).spendStamina(90); match.fighter(1).takeDamage(0, Target::Head, 1);
        FighterCommand cmd; cmd.special = true; match.update(.5f, cmd);
        if (match.result().method == FinishMethod::Submission) {
            submitted = true; CHECK(match.result().winner == 0); CHECK(hasText(match.drainEvents(), "SUBMISSION!"));
        }
    }
    CHECK(submitted);
}

void versusCommands() {
    MatchConfig config; config.versus = true; config.seed = 42;
    Match match(FighterFactory::create(0), FighterFactory::create(1), config);
    advance(match, 2.1f);
    for (int i = 0; i < 360; ++i) {
        match.update(1.0f / 120, {}); // The old overload must also leave P2 idle.
        CHECK(match.fighter(1).getX() == 1160);
        CHECK(match.fighter(1).getState() != FighterState::Attacking);
    }
    CHECK(match.stats(1).totalStrikes() == 0);
    FighterCommand p1, p2;
    p1.moveDir = 1; p2.moveDir = -1;
    match.update(.1f, p1, p2);
    CHECK(match.fighter(0).getX() > 760); CHECK(match.fighter(1).getX() < 1160);
    p1 = {}; p2 = {}; p2.hasAttack = true;
    match.fighter(0).setX(800); match.fighter(1).setX(900);
    match.update(.2f, p1, p2);
    CHECK(match.fighter(0).getHealth() < 100); CHECK(match.stats(1).landedStrikes() == 1);
    CHECK(match.stats(1).totalStrikes() == 1);

    // Long frames must submit each human's edge input just once.
    match.restart(); advance(match, 2.1f);
    p1.hasAttack = true;
    match.update(1.0f, p1, p2);
    CHECK(match.stats(0).totalStrikes() == 1); CHECK(match.stats(1).totalStrikes() == 1);
    for (bool slip : {false, true}) {
        match.restart(); advance(match, 2.1f);
        FighterCommand dodge; dodge.slip = slip; dodge.duck = !slip;
        match.update(.7f, dodge, dodge);
        for (int side = 0; side < 2; ++side) {
            CHECK(match.fighter(side).getState() == FighterState::Idle);
            CHECK(near(match.fighter(side).getStamina(), 94));
        }
    }
    match.restart(); advance(match, 2.1f);
    FighterCommand special; special.special = true;
    match.update(25, special, special);
    CHECK(match.stats(0).specialMoves() == 1); CHECK(match.stats(1).specialMoves() == 1);

    config.training = true;
    Match training(FighterFactory::create(0), FighterFactory::create(1), config);
    CHECK(training.isTraining()); CHECK(!training.isVersus()); CHECK(!training.config().versus);
    advance(training, 2.1f);
    p2.moveDir = -1;
    training.update(3, {}, p2);
    CHECK(training.fighter(1).getX() == 1160); CHECK(training.stats(1).totalStrikes() == 0);

    // Outside versus, the explicit P2 command cannot alter the AI's simulation.
    config.training = false; config.versus = false;
    Match ai1(FighterFactory::create(0), FighterFactory::create(1), config);
    Match ai2(FighterFactory::create(0), FighterFactory::create(1), config);
    for (int i = 0; i < 500; ++i) { ai1.update(.02f, {}); ai2.update(.02f, {}, special); }
    CHECK(ai1.stats(1).totalStrikes() == ai2.stats(1).totalStrikes());
    CHECK(near(ai1.fighter(1).getX(), ai2.fighter(1).getX()));
    CHECK(near(ai1.fighter(0).getHealth(), ai2.fighter(0).getHealth()));
}

void configurableRoundsAndRestart() {
    MatchConfig config; config.versus = true; config.rounds = 5; config.seed = 7;
    config.staminaRegenBonus = {.09f, .03f};
    Match match(FighterFactory::create(0), FighterFactory::create(1), config);
    CHECK(match.rounds().maxRounds() == 5);
    for (int i = 0; i < 2200 && match.rounds().scorecards().size() < 3; ++i) match.update(.1f, {}, {});
    CHECK(match.rounds().scorecards().size() == 3);
    CHECK(match.rounds().round() == 3); CHECK(!match.isOver());
    CHECK(match.rounds().phase() == RoundManager::Phase::Break);
    for (int i = 0; i < 1500 && !match.isOver(); ++i) match.update(.1f, {}, {});
    CHECK(match.isOver()); CHECK(match.result().endRound == 5);
    CHECK(match.rounds().scorecards().size() == 5);
    CHECK(match.result().score[0] == 50 && match.result().score[1] == 50);
    match.fighter(0).setStaminaRegenBonus(.5f); match.fighter(1).setStaminaRegenBonus(0);
    match.restart();
    CHECK(match.isVersus()); CHECK(match.config().rounds == 5); CHECK(match.rounds().maxRounds() == 5);
    CHECK(match.config().seed == 7); CHECK(!match.isOver()); CHECK(match.rounds().round() == 1);
    CHECK(near(match.fighter(0).staminaRegenBonus(), .09f)); CHECK(near(match.fighter(1).staminaRegenBonus(), .03f));
    for (int requested : {-5, 0, 1, 3, 5, 10}) {
        config.rounds = requested;
        Match limited(FighterFactory::create(0), FighterFactory::create(1), config);
        CHECK(limited.config().rounds == std::clamp(requested, 1, 5));
        CHECK(limited.rounds().maxRounds() == std::clamp(requested, 1, 5));
        RoundManager rounds(false, requested);
        CHECK(rounds.maxRounds() == std::clamp(requested, 1, 5));
    }
    Match legacy(FighterFactory::create(0), FighterFactory::create(1), Difficulty::Hard, true, 123);
    CHECK(!legacy.isVersus()); CHECK(legacy.config().training); CHECK(legacy.config().rounds == 3);
    CHECK(legacy.config().difficulty == Difficulty::Hard); CHECK(legacy.config().seed == 123);
}

void masteryRegeneration() {
    for (bool guarding : {false, true}) {
        auto a = FighterFactory::create(0), b = FighterFactory::create(0);
        a->resetForMatch(800, 1); b->resetForMatch(800, 1);
        b->setStaminaRegenBonus(.09f);
        a->takeDamage(5, Target::Body, 0); b->takeDamage(5, Target::Body, 0);
        a->spendStamina(70); b->spendStamina(70);
        a->guard(guarding); b->guard(guarding);
        const float before = a->getStamina(); CHECK(before == b->getStamina());
        a->update(1); b->update(1);
        CHECK(b->getStamina() > a->getStamina());
        CHECK(near(b->getStamina() - before, (a->getStamina() - before) * 1.09f));
        b->resetForMatch(800, 1); CHECK(near(b->staminaRegenBonus(), .09f));
        b->setStaminaRegenBonus(-1); CHECK(b->staminaRegenBonus() == 0);
    }
}

void simpleControlMappings() {
    // Directions: neutral, forward, back, up, down.
    const AttackType table[3][5]{
        {AttackType::Jab, AttackType::Cross, AttackType::Hook, AttackType::Uppercut, AttackType::BodyPunch},
        {AttackType::MiddleKick, AttackType::MiddleKick, AttackType::MiddleKick, AttackType::HighKick, AttackType::LowKick},
        {AttackType::Takedown, AttackType::Takedown, AttackType::Clinch, AttackType::Takedown, AttackType::Clinch}
    };
    for (int facing : {-1, 1}) {
        for (int action = 0; action < 3; ++action) {
            for (int direction = 0; direction < 5; ++direction) {
                SimpleControls controls;
                PadState pad;
                pad.punch = action == 0; pad.kick = action == 1; pad.grapple = action == 2;
                pad.up = direction == 3; pad.down = direction == 4;
                if (direction == 1) { pad.right = facing == 1; pad.left = facing == -1; }
                if (direction == 2) { pad.left = facing == 1; pad.right = facing == -1; }
                pad.upPressed = pad.downPressed = true;
                const auto cmd = controls.translate(pad, facing, .01f);
                CHECK(cmd.hasAttack && !cmd.special); CHECK(cmd.attack == table[action][direction]);
                CHECK(!cmd.slip && !cmd.duck);
                CHECK(cmd.moveDir == static_cast<float>((pad.right ? 1 : 0) - (pad.left ? 1 : 0)));
                // Every vertical row overrides either horizontal direction.
                if (direction >= 3) {
                    for (int horizontal : {-1, 1}) {
                        pad.left = horizontal == -1; pad.right = horizontal == 1;
                        CHECK(controls.translate(pad, facing, .01f).attack == table[action][direction]);
                    }
                }
            }
        }
        for (int mask = 1; mask < 16; ++mask) {
            SimpleControls controls;
            PadState pad;
            pad.punch = (mask & 1) != 0; pad.kick = (mask & 2) != 0;
            pad.grapple = (mask & 4) != 0; pad.special = (mask & 8) != 0;
            pad.upPressed = pad.downPressed = true;
            const auto cmd = controls.translate(pad, facing, .01f);
            CHECK(!cmd.slip && !cmd.duck);
            CHECK(cmd.special == pad.special); CHECK(cmd.hasAttack == !pad.special);
            if (!pad.special) CHECK(cmd.attack == (pad.grapple ? AttackType::Takedown : pad.kick ? AttackType::MiddleKick : AttackType::Jab));
        }
        SimpleControls controls;
        PadState pad; pad.guard = pad.dash = true; pad.right = true; pad.upPressed = true;
        auto cmd = controls.translate(pad, facing, .01f);
        CHECK(cmd.guard && cmd.fastStep && cmd.slip && !cmd.duck && !cmd.hasAttack); CHECK(cmd.moveDir == 1);
        pad.upPressed = false; pad.downPressed = true; pad.right = false; pad.left = true;
        cmd = controls.translate(pad, facing, .01f);
        CHECK(cmd.duck && !cmd.slip); CHECK(cmd.moveDir == -1);
        pad.right = true; pad.punch = true;
        cmd = controls.translate(pad, facing, .01f);
        CHECK(cmd.moveDir == 0); CHECK(cmd.attack == AttackType::Jab); CHECK(!cmd.duck);
    }
    CHECK(std::string(toString(ControlScheme::Simple)) == "SIMPLE");
    CHECK(std::string(toString(ControlScheme::Pro)) == "PRO");
}

void simpleControlChains() {
    SimpleControls controls;
    PadState punch; punch.punch = true;
    for (AttackType attack : {AttackType::Jab, AttackType::Cross, AttackType::Hook, AttackType::Jab}) {
        CHECK(controls.translate(punch, 1, .1f).attack == attack);
        CHECK(controls.translate(punch, 1, 0).attack == attack);
        controls.onAttackStarted(attack);
    }
    CHECK(controls.chainStep() == 1);
    CHECK(controls.translate(punch, 1, SimpleControls::kChainWindow).attack == AttackType::Jab);
    controls.translate({}, 1, SimpleControls::kChainWindow);
    CHECK(controls.chainStep() == 0);
    CHECK(controls.translate(punch, 1, 0).attack == AttackType::Jab);
    controls.reset(); CHECK(controls.chainStep() == 0);
    CHECK(controls.translate(punch, -1, 0).attack == AttackType::Jab);
    controls.onAttackStarted(AttackType::Jab);
    for (int action = 0; action < 7; ++action) {
        PadState other;
        other.punch = action < 4;
        other.up = action == 0; other.down = action == 1;
        other.left = action == 2; other.right = action == 3;
        other.kick = action == 4; other.grapple = action == 5; other.special = action == 6;
        controls.translate(other, 1, .01f);
        CHECK(controls.chainStep() == 0);
        CHECK(controls.translate(punch, 1, .01f).attack == AttackType::Jab);
        controls.onAttackStarted(AttackType::Jab);
    }
    controls.translate({}, 1, .2f);
    CHECK(controls.translate(punch, 1, .2f).attack == AttackType::Cross);
    controls.onAttackStarted(AttackType::Cross);
    SimpleControls otherPlayer;
    CHECK(otherPlayer.translate(punch, 1, .01f).attack == AttackType::Jab);
    CHECK(controls.translate(punch, 1, .01f).attack == AttackType::Hook);
    controls.onAttackStarted(AttackType::LowKick);
    CHECK(controls.chainStep() == 0 && !controls.neutralPending());
    controls.onAttackStarted(AttackType::Jab);
    CHECK(controls.chainStep() == 0);
}

// Run both human controllers at the presentation frame rate and feed back every start event.
struct ScriptedMatch {
    static MatchConfig config() { MatchConfig c; c.versus = true; c.seed = 73; return c; }
    Match match{FighterFactory::create(0), FighterFactory::create(0), config()};
    SimpleControls controls[2];
    std::vector<MatchEvent> events;
    ScriptedMatch() {
        while (match.rounds().phase() != RoundManager::Phase::Fighting) frame();
        match.fighter(0).setX(800); match.fighter(1).setX(900);
        events.clear();
    }
    void frame(const PadState& a = {}, const PadState& b = {}) {
        constexpr float dt = 1.0f / 60;
        const auto ca = controls[0].translate(a, match.fighter(0).getFacing(), dt);
        const auto cb = controls[1].translate(b, match.fighter(1).getFacing(), dt);
        match.update(dt, ca, cb);
        for (const auto& e : match.drainEvents()) {
            if (e.type == MatchEvent::Type::AttackStarted) controls[e.fighter].onAttackStarted(e.attack);
            events.push_back(e);
        }
    }
    void wait(int frames) { for (int i = 0; i < frames; ++i) frame(); }
    bool saw(MatchEvent::Type type, int side) const {
        return std::any_of(events.begin(), events.end(), [&](const MatchEvent& e) { return e.type == type && e.fighter == side; });
    }
};

void scriptedChains() {
    for (int interval : {2, 15, 30, 60}) {
        ScriptedMatch s;
        const int duration = interval == 2 ? 120 : 240;
        for (int f = 0; f < duration; ++f) {
            PadState pad; pad.punch = f % interval == 0;
            s.frame(pad);
        }
        int starts = 0;
        constexpr AttackType chain[]{AttackType::Jab, AttackType::Cross, AttackType::Hook};
        for (const auto& e : s.events) if (e.type == MatchEvent::Type::AttackStarted && e.fighter == 0) {
            CHECK(e.attack == (interval == 60 ? AttackType::Jab : chain[starts % 3]));
            ++starts;
        }
        CHECK(starts >= 4);
        if (interval != 60) {
            CHECK(hasText(s.events, "ONE-TWO!")); CHECK(hasText(s.events, "ONE-TWO-HOOK!"));
        }
    }
    for (bool exhausted : {false, true}) {
        ScriptedMatch s;
        if (exhausted) s.match.fighter(0).spendStamina(100);
        else s.match.fighter(0).takeDamage(0, Target::Head, .4f);
        for (int i = 0; i < 12; ++i) {
            PadState punch; punch.punch = i % 2 == 0; s.frame(punch);
            CHECK(s.controls[0].chainStep() == 0);
        }
        CHECK(!s.saw(MatchEvent::Type::AttackStarted, 0));
        s.wait(120);
        PadState punch; punch.punch = true; s.frame(punch);
        CHECK(s.saw(MatchEvent::Type::AttackStarted, 0)); CHECK(s.controls[0].chainStep() == 1);
    }
}

void scriptedRealPlay() {
    PadState cross; cross.punch = cross.left = true;
    {
        // Both active jabs must connect even though Match resolves P1 first.
        ScriptedMatch s;
        PadState jab; jab.punch = true; s.frame(jab, jab); s.wait(8);
        CHECK(s.saw(MatchEvent::Type::CounterHit, 0)); CHECK(s.saw(MatchEvent::Type::CounterHit, 1));
        CHECK(s.match.fighter(0).getHealth() < 100);
        CHECK(near(s.match.fighter(0).getHealth(), s.match.fighter(1).getHealth()));
        s.wait(30);
        CHECK(s.match.fighter(0).canAct() && s.match.fighter(1).canAct());
        CHECK(s.match.fighter(0).attackPhase() == AttackPhase::None);
        CHECK(s.match.fighter(1).attackPhase() == AttackPhase::None);
    }
    {
        ScriptedMatch s;
        s.frame({}, cross); s.wait(5);
        PadState slip; slip.upPressed = true; s.frame(slip); s.wait(20);
        CHECK(s.saw(MatchEvent::Type::PerfectDodge, 1) || s.saw(MatchEvent::Type::Dodged, 1));
        CHECK(near(s.match.fighter(0).getHealth(), 100));
    }
    float unguarded = 0;
    for (bool guarded : {false, true}) {
        ScriptedMatch s;
        PadState guard; guard.guard = guarded;
        s.frame(guard, cross);
        for (int i = 0; i < 30; ++i) s.frame(guard);
        const float damage = 100 - s.match.fighter(0).getHealth();
        if (!guarded) { unguarded = damage; CHECK(damage > 0); }
        else { CHECK(s.saw(MatchEvent::Type::Blocked, 1)); CHECK(near(damage, unguarded * .25f)); }
    }
    {
        ScriptedMatch s;
        PadState highKick; highKick.kick = highKick.up = true;
        s.frame({}, highKick); s.wait(3);
        PadState punch; punch.punch = true; s.frame(punch); s.wait(15);
        CHECK(s.saw(MatchEvent::Type::CounterHit, 0));
        CHECK(near(s.match.fighter(0).getHealth(), 100));
    }
    {
        ScriptedMatch s;
        const float speed = s.match.fighter(1).moveSpeed();
        PadState low; low.kick = low.down = true; s.frame(low); s.wait(25);
        CHECK(s.match.fighter(1).getLegDamage() > 0); CHECK(s.match.fighter(1).moveSpeed() < speed);
    }
    {
        ScriptedMatch s;
        PadState body; body.punch = body.down = true; s.frame(body);
        for (int i = 0; i < 15 && !s.saw(MatchEvent::Type::Hit, 0); ++i) s.frame();
        CHECK(s.match.fighter(1).getBodyDamage() > 0); CHECK(s.match.fighter(1).getStamina() < 100);
    }
    // Push boxes prohibit walking through a fighter. Explicit round-position setup represents
    // the other corner ordering; directions must then follow each fighter's new facing.
    for (bool switched : {false, true}) for (int side = 0; side < 2; ++side) for (bool forward : {false, true}) {
        ScriptedMatch s;
        if (switched) {
            s.match.fighter(0).resetPositionForRound(900, -1);
            s.match.fighter(1).resetPositionForRound(800, 1);
        }
        PadState pad; pad.punch = true;
        const int direction = s.match.fighter(side).getFacing() * (forward ? 1 : -1);
        pad.left = direction < 0; pad.right = direction > 0;
        s.frame(side == 0 ? pad : PadState{}, side == 1 ? pad : PadState{});
        CHECK(s.saw(MatchEvent::Type::AttackStarted, side));
        CHECK(s.match.fighter(side).currentAttack().type == (forward ? AttackType::Cross : AttackType::Hook));
        CHECK(s.controls[side].chainStep() == 0);
    }
}


std::vector<AttackType> startsFor(const ScriptedMatch& s, int side = 0) {
    std::vector<AttackType> result;
    for (const auto& e : s.events)
        if (e.type == MatchEvent::Type::AttackStarted && e.fighter == side) result.push_back(e.attack);
    return result;
}
void recoveryBufferVerification() {
    PadState punch; punch.punch = true;
    for (int direction = 0; direction < 5; ++direction) for (int side = 0; side < 2; ++side) {
        ScriptedMatch s;
        auto frame = [&](const PadState& pad) { s.frame(side ? PadState{} : pad, side ? pad : PadState{}); };
        frame(punch);
        for (int i = 0; i < 30 && s.match.fighter(side).attackPhase() != AttackPhase::Recovery; ++i) frame({});
        CHECK(s.match.fighter(side).attackPhase() == AttackPhase::Recovery);
        PadState pad; pad.punch = direction != 4; pad.kick = direction == 4;
        pad.right = (direction == 1 && side == 0) || (direction == 2 && side == 1);
        pad.left = (direction == 1 && side == 1) || (direction == 2 && side == 0);
        pad.down = direction == 3; pad.up = direction == 4;
        // Repeated presses within this recovery replace one slot, never queue a list.
        for (int i = 0; i < 6; ++i) { const bool press = i % 2 == 0; pad.punch = press && direction != 4; pad.kick = press && direction == 4; frame(pad); }
        s.wait(60);
        const auto starts = startsFor(s, side);
        constexpr AttackType expected[]{AttackType::Cross, AttackType::Cross, AttackType::Hook, AttackType::BodyPunch, AttackType::HighKick};
        CHECK(starts.size() == 2);
        if (starts.size() == 2) { CHECK(starts[0] == AttackType::Jab); CHECK(starts[1] == expected[direction]); }
    }
    {
        ScriptedMatch s; s.frame(punch);
        for (int wait = 0; wait < 60 && s.match.fighter(0).attackPhase() != AttackPhase::Recovery; ++wait) s.frame();
        CHECK(s.match.fighter(0).attackPhase() == AttackPhase::Recovery);
        s.frame(punch);
        // Technique is captured at press time: adding down afterward does not
        // reinterpret the queued neutral Cross as a BodyPunch (even within 0.3 s).
        PadState down; down.down = down.downPressed = true; s.frame(down); s.wait(40);
        const auto starts = startsFor(s); CHECK(starts.size() == 2);
        if (starts.size() == 2) CHECK(starts[1] == AttackType::Cross);
    }
    for (bool reverse : {false, true}) {
        ScriptedMatch s; s.frame(punch);
        for (int wait = 0; wait < 60 && s.match.fighter(0).attackPhase() != AttackPhase::Recovery; ++wait) s.frame();
        CHECK(s.match.fighter(0).attackPhase() == AttackPhase::Recovery);
        PadState body = punch; body.down = true;
        PadState hook = punch; hook.left = true;
        s.frame(reverse ? hook : body); s.frame(); s.frame(reverse ? body : hook); s.wait(50);
        // Latest press wins, in both orders; this was already the Fighter policy.
        const auto starts = startsFor(s); CHECK(starts.size() == 2);
        if (starts.size() == 2) CHECK(starts[1] == (reverse ? AttackType::BodyPunch : AttackType::Hook));
    }
    {
        ScriptedMatch s; s.frame(punch);
        for (int attack = 0; attack < 2; ++attack) {
            for (int wait = 0; wait < 60 && s.match.fighter(0).attackPhase() != AttackPhase::Recovery; ++wait) s.frame();
            CHECK(s.match.fighter(0).attackPhase() == AttackPhase::Recovery);
            for (int i = 0; i < 6; ++i) s.frame(i % 2 == 0 ? punch : PadState{});
            for (int wait = 0; wait < 120 && startsFor(s).size() < static_cast<std::size_t>(attack + 2); ++wait) s.frame();
            CHECK(startsFor(s).size() == static_cast<std::size_t>(attack + 2));
        }
        s.wait(60);
        CHECK((startsFor(s) == std::vector<AttackType>{AttackType::Jab, AttackType::Cross, AttackType::Hook}));
    }
}

PadState mirrorPad(PadState pad) { std::swap(pad.left, pad.right); return pad; }
PadState fairnessScript(int frame, int variant) {
    PadState pad;
    const int cycle = frame % 180;
    pad.right = cycle < 30; pad.left = cycle >= 140 && cycle < 160;
    pad.guard = cycle >= 90 && cycle < 120;
    if (cycle == 35 || cycle == 65) { pad.punch = true; pad.down = variant == 1; }
    if (cycle == 125) { pad.kick = true; pad.up = variant == 0; }
    pad.upPressed = cycle == 15;
    if (frame % 600 == 220) pad.special = true;
    return pad;
}
void exactMirrorVerification() {
    // Identical simultaneous scripts, including stochastic heavy hits, and two
    // unequal scripts exchanged between sides in a separate reflected match.
    for (int roster = 0; roster < 8; ++roster) for (int variant = 0; variant < 2; ++variant) {
        MatchConfig config; config.versus = true; config.seed = 551u + static_cast<unsigned>(roster);
        Match a(FighterFactory::create(roster), FighterFactory::create(roster), config);
        Match b(FighterFactory::create(roster), FighterFactory::create(roster), config);
        while (a.rounds().phase() != RoundManager::Phase::Fighting) { a.update(1.0f / 60, {}, {}); b.update(1.0f / 60, {}, {}); }
        for (auto* match : {&a, &b}) { match->fighter(0).setX(900); match->fighter(1).setX(1020); match->drainEvents(); }
        SimpleControls ac[2], bc[2];
        std::array<std::array<int, 21>, 2> ae{}, be{};
        for (int frame = 0; frame < 60 * 30; ++frame) {
            const PadState p = fairnessScript(frame, 0), q = fairnessScript(frame, variant);
            a.update(1.0f / 60, ac[0].translate(p, 1, 1.0f / 60), ac[1].translate(mirrorPad(q), -1, 1.0f / 60));
            b.update(1.0f / 60, bc[0].translate(q, 1, 1.0f / 60), bc[1].translate(mirrorPad(p), -1, 1.0f / 60));
            auto collect = [](Match& m, SimpleControls* controls, std::array<std::array<int, 21>, 2>& counts) {
                for (const auto& event : m.drainEvents()) {
                    // Global bell/round events are not side-specific combat events.
                    if (event.fighter < 0 || event.type >= MatchEvent::Type::RoundStart) continue;
                    ++counts[event.fighter][static_cast<std::size_t>(event.type)];
                    if (event.type == MatchEvent::Type::AttackStarted) controls[event.fighter].onAttackStarted(event.attack);
                }
            };
            collect(a, ac, ae); collect(b, bc, be);
            for (int side = 0; side < 2; ++side) {
                const auto& x = a.fighter(side); const auto& y = b.fighter(1 - side);
                CHECK(std::abs(x.getHealth() - y.getHealth()) < .001f);
                CHECK(std::abs(x.getStamina() - y.getStamina()) < .001f);
                CHECK(std::abs(x.getX() + y.getX() - 1920) < .001f);
                CHECK(ae[side] == be[1 - side]);
                if (variant == 0) {
                    CHECK(std::abs(a.fighter(0).getHealth() - a.fighter(1).getHealth()) < .001f);
                    CHECK(std::abs(a.fighter(0).getStamina() - a.fighter(1).getStamina()) < .001f);
                    CHECK(std::abs(a.fighter(0).getX() + a.fighter(1).getX() - 1920) < .001f);
                    CHECK(ae[0] == ae[1]);
                }
            }
        }
        CHECK(a.result().over == b.result().over); CHECK(a.result().method == b.result().method);
    }
    // Lethal simultaneous contact must not award the first processed corner a KO.
    ScriptedMatch s;
    for (int side = 0; side < 2; ++side) s.match.fighter(side).takeDamage(99, Target::Body, 0);
    PadState punch; punch.punch = true; s.frame(punch, punch); s.wait(20);
    CHECK(s.match.result().method == FinishMethod::Draw); CHECK(s.match.result().winner == -1);
    CHECK(s.match.stats(0).landedStrikes() == 1 && s.match.stats(1).landedStrikes() == 1);
}

void durationVerification() {
    MatchConfig config; config.versus = true; config.seed = 2;
    Match match(FighterFactory::create(0), FighterFactory::create(0), config);
    CHECK(match.fightSeconds() == 0);
    match.update(1, {}, {}); CHECK(match.fightSeconds() == 0);
    while (match.rounds().phase() != RoundManager::Phase::Fighting) match.update(1.0f / 120, {}, {});
    const float start = match.fightSeconds();
    match.update(1, {}, {}); CHECK(std::abs(match.fightSeconds() - start - 1) < .001f);
    while (match.rounds().phase() == RoundManager::Phase::Fighting) match.update(1.0f / 120, {}, {});
    const float end = match.fightSeconds();
    match.update(1, {}, {}); CHECK(match.fightSeconds() == end);
    while (!match.isOver()) match.update(1.0f / 60, {}, {});
    CHECK(std::abs(match.result().totalSeconds - 180) < .06f);
    CHECK(match.result().totalSeconds == match.fightSeconds());
    match.update(5, {}, {}); CHECK(match.result().totalSeconds == match.fightSeconds());
    match.restart(); CHECK(match.fightSeconds() == 0); CHECK(match.result().totalSeconds == 0);
    while (match.rounds().phase() != RoundManager::Phase::Fighting) match.update(1.0f / 60, {}, {});
    match.update(3, {}, {}); match.fighter(1).takeDamage(100, Target::Head, 0); match.update(1.0f / 60, {}, {});
    CHECK(match.result().totalSeconds > 3 && match.result().totalSeconds < 3.04f);
    PlayerProfile p; CHECK(p.averageFightSeconds() == 0); CHECK(p.decisionsInHistory() == 0);
    FightReport r; r.seconds = 30; r.method = FinishMethod::KO; p.recordFight(r);
    r.seconds = 180; r.method = FinishMethod::Decision; p.recordFight(r);
    r.method = FinishMethod::Draw; p.recordFight(r);
    CHECK(p.averageFightSeconds() == 130); CHECK(p.decisionsInHistory() == 2);
    CHECK(p.history().front().seconds == 180);
    PlayerProfile restored; CHECK(restored.deserialize(p.serialize())); CHECK(restored.serialize() == p.serialize());
    CHECK(restored.deserialize("version=1\nhistory=0 1 1 1 1 1 0 0\n")); CHECK(restored.history().front().seconds == 0);
    for (int i = 0; i < PlayerProfile::kHistorySize; ++i) { r.seconds = 12; r.method = FinishMethod::TKO; p.recordFight(r); }
    CHECK(p.averageFightSeconds() == 12); CHECK(p.decisionsInHistory() == 0);
}

int rosterRating(int index) {
    const auto& s = FighterFactory::roster()[static_cast<std::size_t>(index)].stats;
    return s.power + s.speed + s.stamina + s.defense + s.grappling;
}
void championshipLadders() {
    for (auto style : {FightStyle::PressureBoxer, FightStyle::CounterStriker, FightStyle::PocketBoxer,
                       FightStyle::VolumeStriker, FightStyle::PowerStriker}) CHECK(styleFamily(style) == StyleFamily::Striker);
    CHECK(styleFamily(FightStyle::Grappler) == StyleFamily::Grappler);
    CHECK(styleFamily(FightStyle::Wrestler) == StyleFamily::Grappler);
    CHECK(styleFamily(FightStyle::AllRounder) == StyleFamily::AllRounder);
    const char* billings[]{"PRELIMINARY BOUT", "MAIN CARD", "TITLE ELIMINATOR", "TITLE FIGHT"};
    for (int player = 0; player < FighterFactory::count(); ++player) {
        for (unsigned seed = 0; seed < 50; ++seed) {
            for (int difficulty = 0; difficulty < 4; ++difficulty) {
                ChampionshipLadder ladder(player, static_cast<Difficulty>(difficulty), seed);
                CHECK(ladder.active()); CHECK(ladder.playerIndex() == player); CHECK(ladder.stage() == 0);
                CHECK(ladder.bouts().size() == 4);
                CHECK(ladder.serialize() == ChampionshipLadder(player, static_cast<Difficulty>(difficulty), seed).serialize());
                CHECK(ladder.serialize().find_first_of("\r\n") == std::string::npos);
                std::set<int> opponents;
                for (int i = 0; i < 4; ++i) {
                    const auto& bout = ladder.bouts()[static_cast<std::size_t>(i)];
                    opponents.insert(bout.opponent); CHECK(bout.opponent != player);
                    CHECK(bout.difficulty == static_cast<Difficulty>(std::min(3, difficulty + (i >= 2 ? 1 : 0))));
                    CHECK(bout.titleFight == (i == 3)); CHECK(bout.rounds == (i == 3 ? 5 : 3));
                    CHECK(bout.billing == billings[i]);
                    if (i == 3) {
                        CHECK(bout.opponentRank == 0);
                        for (int opponent = 0; opponent < FighterFactory::count(); ++opponent)
                            if (opponent != player) CHECK(rosterRating(bout.opponent) >= rosterRating(opponent));
                    } else {
                        CHECK(bout.opponentRank >= 8 - i * 3 && bout.opponentRank <= 10 - i * 3);
                    }
                }
                CHECK(opponents.size() == 4);
                bool grappler = false;
                for (int i = 0; i < 4; ++i) {
                    const auto family = styleFamily(FighterFactory::roster()[ladder.bouts()[i].opponent].style);
                    grappler = grappler || family == StyleFamily::Grappler;
                    if (i > 0) CHECK(family != styleFamily(FighterFactory::roster()[ladder.bouts()[i - 1].opponent].style));
                }
                CHECK(grappler); // The eight-fighter roster always permits both constraints.
                const auto family = [](int i) { return styleFamily(FighterFactory::roster()[i].style); };
                const int champion = ladder.bouts().back().opponent;
                int minimumInversions = 4;
                for (int a = 0; a < 8; ++a) for (int b = 0; b < 8; ++b) for (int c = 0; c < 8; ++c) {
                    if (a == player || b == player || c == player || a == champion || b == champion || c == champion ||
                        a == b || a == c || b == c || family(a) == family(b) || family(b) == family(c) || family(c) == family(champion)) continue;
                    if (family(a) != StyleFamily::Grappler && family(b) != StyleFamily::Grappler &&
                        family(c) != StyleFamily::Grappler && family(champion) != StyleFamily::Grappler) continue;
                    minimumInversions = std::min(minimumInversions,
                        static_cast<int>(rosterRating(a) > rosterRating(b)) + static_cast<int>(rosterRating(b) > rosterRating(c)));
                }
                int inversions = 0;
                for (int i = 1; i < 4; ++i)
                    inversions += rosterRating(ladder.bouts()[i - 1].opponent) > rosterRating(ladder.bouts()[i].opponent);
                CHECK(inversions == minimumInversions);
                for (int stage = 0; stage <= 4; ++stage) {
                    CHECK(ladder.stage() == stage); CHECK(ladder.isChampion() == (stage == 4));
                    if (stage < 4) {
                        CHECK(ladder.currentBout().opponent == ladder.bouts()[static_cast<std::size_t>(stage)].opponent);
                        ladder.recordLoss(); CHECK(ladder.losses() == stage + 1); CHECK(ladder.stage() == stage);
                    }
                    ChampionshipLadder restored;
                    CHECK(restored.deserialize(ladder.serialize())); CHECK(restored.serialize() == ladder.serialize());
                    CHECK(restored.bouts().back().rounds == 5); CHECK(restored.bouts().back().titleFight);
                    for (int i = 0; i < 4; ++i) CHECK(restored.bouts()[static_cast<std::size_t>(i)].billing == billings[i]);
                    ladder.recordWin();
                }
                ladder.recordLoss(); ladder.recordWin(); CHECK(ladder.losses() == 4); CHECK(ladder.stage() == 4);
                ladder.abandon(); ladder.recordLoss(); ladder.recordWin();
                CHECK(!ladder.active()); CHECK(ladder.serialize().empty()); CHECK(ladder.stage() == 0); CHECK(ladder.losses() == 0);
            }
        }
    }
    ChampionshipLadder ladder(0, Difficulty::Normal, 42);
    const std::string valid = ladder.serialize();
    for (const auto& bad : {std::string("garbage"), std::string("v2 0 0 0 0"), valid + " extra", valid + "\n"}) {
        CHECK(!ladder.deserialize(bad)); CHECK(!ladder.active()); CHECK(ladder.bouts().empty());
    }
    // Corrupt one field at a time, including duplicate opponents and invalid ranks/difficulties.
    std::istringstream fields(valid); std::vector<std::string> tokens; std::string token;
    while (fields >> token) tokens.push_back(token);
    for (const auto& edit : std::vector<std::pair<int, std::string>>{
            {1, "8"}, {1, "-1"}, {2, "4"}, {3, "5"}, {4, "-1"}, {5, "0"}, {5, "8"},
            {6, "4"}, {7, "0"}, {8, tokens[5]}, {16, "1"}}) {
        auto changed = tokens; changed[static_cast<std::size_t>(edit.first)] = edit.second;
        std::ostringstream bad;
        for (const auto& field : changed) bad << field << ' ';
        CHECK(!ladder.deserialize(bad.str())); CHECK(!ladder.active());
    }
    CHECK(ladder.deserialize("")); CHECK(!ladder.active());
    CHECK(!ChampionshipLadder(-1, Difficulty::Normal, 1).active());
    CHECK(!ChampionshipLadder(8, Difficulty::Normal, 1).active());
}

void profileExperienceAndRecords() {
    FightReport report; report.fighter = 0; report.opponent = 1;
    for (int outcome : {-1, 0, 1}) {
        report.outcome = outcome;
        CHECK(PlayerProfile::xpFor(report) == (outcome == -1 ? 40 : outcome == 0 ? 60 : 100));
    }
    for (auto method : {FinishMethod::KO, FinishMethod::TKO, FinishMethod::Submission}) {
        report.method = method; CHECK(PlayerProfile::xpFor(report) == 150);
    }
    FightStatistics stats;
    for (int i = 0; i < 70; ++i) { stats.recordAttempt(); stats.recordLanded(Target::Head, .125f); }
    stats.recordAttempt(); stats.recordKnockdown(); stats.recordBlockedDamage(.25f);
    report.stats = &stats; CHECK(PlayerProfile::xpFor(report) == 210);
    report.titleFight = true; report.championship = true; CHECK(PlayerProfile::xpFor(report) == 310);
    const int expected[]{233, 310, 388, 465};
    for (int i = 0; i < 4; ++i) {
        report.difficulty = static_cast<Difficulty>(i); CHECK(PlayerProfile::xpFor(report) == expected[i]);
    }
    report.difficulty = Difficulty::Normal;
    report.outcome = -1; CHECK(PlayerProfile::xpFor(report) == 100);
    report.outcome = 0; CHECK(PlayerProfile::xpFor(report) == 120);
    report.outcome = 1;
    PlayerProfile profile;
    const auto gain = profile.recordFight(report);
    CHECK(gain.xp == 310); CHECK(gain.levelBefore == 1); CHECK(gain.levelAfter == 2); CHECK(gain.leveledUp());
    CHECK(profile.career(0).strikesThrown == 71); CHECK(profile.career(0).strikesLanded == 70);
    CHECK(profile.career(0).knockdowns == 1); CHECK(near(profile.career(0).damage, 9));
    report.fighter = 1; report.outcome = -1; profile.recordFight(report);
    report.fighter = 2; report.outcome = 0; profile.recordFight(report);
    profile.recordTitle(0); profile.recordTitle(0); profile.recordTitle(2); profile.recordVersusMatch();
    CHECK(profile.totalFights() == 3); CHECK(profile.totalWins() == 1); CHECK(profile.totalLosses() == 1);
    CHECK(profile.totalDraws() == 1); CHECK(profile.totalFinishes() == 1); CHECK(profile.totalTitles() == 3);
    CHECK(profile.career(0).titles == 2); CHECK(profile.versusMatches() == 1);
    const auto original = profile.serialize();
    report.fighter = -1; CHECK(profile.recordFight(report).xp == 0);
    report.fighter = 8; CHECK(profile.recordFight(report).xp == 0);
    report.fighter = 0; report.opponent = 8; CHECK(profile.recordFight(report).xp == 0);
    profile.recordTitle(-1); profile.recordTitle(8); CHECK(profile.serialize() == original);

    for (int xp : {0, 149, 150, 300, 449, 450, 6749, 6750, std::numeric_limits<int>::max()}) {
        CHECK(profile.deserialize("version=1\ncareer.0=0 0 0 0 0 0 " + std::to_string(xp) + " 0 0 0 0\n"));
        int expectedLevel = 1;
        for (int i = 2; i <= 10; ++i) if (xp >= 75 * i * (i - 1)) expectedLevel = i;
        CHECK(profile.level(0) == expectedLevel);
        CHECK(near(profile.staminaRegenBonus(0), .01f * static_cast<float>(expectedLevel - 1)));
        CHECK(profile.levelProgress(0) >= 0 && profile.levelProgress(0) <= 1);
        if (xp >= 6750) CHECK(profile.levelProgress(0) == 1);
        if (xp == 300) CHECK(near(profile.levelProgress(0), .5f));
        if (xp == std::numeric_limits<int>::max()) {
            report.opponent = 1; profile.recordFight(report);
            CHECK(profile.career(0).xp == std::numeric_limits<int>::max());
        }
    }
    const char* ranks[]{"ROOKIE", "AMATEUR", "PROSPECT", "REGIONAL CHAMP", "CONTENDER", "RANKED",
                        "TOP FIVE", "ELITE", "TITLE CONTENDER", "LEGEND"};
    for (int i = 1; i <= 10; ++i) {
        CHECK(profile.xpForLevel(i) == 75 * i * (i - 1));
        CHECK(std::string(PlayerProfile::rankName(i)) == ranks[i - 1]);
    }
    CHECK(std::string(PlayerProfile::rankName(-1)) == "ROOKIE");
    CHECK(std::string(PlayerProfile::rankName(100)) == "LEGEND");
    CHECK(profile.level(-1) == 1); CHECK(profile.staminaRegenBonus(8) == 0);
}

void profilePersistence() {
    PlayerProfile profile;
    profile.controls = ControlScheme::Pro; profile.musicMuted = true;
    profile.recordVersusMatch(); profile.recordTitle(4);
    profile.championship = ChampionshipLadder(4, Difficulty::Hard, 17);
    profile.championship.recordWin(); profile.championship.recordLoss();
    FightStatistics stats; stats.recordAttempt(); stats.recordLanded(Target::Body, 1.2345678f);
    for (int i = 0; i < 15; ++i) {
        FightReport report; report.fighter = i % 8; report.opponent = (i + 1) % 8; report.outcome = i % 3 - 1;
        report.method = FinishMethod::TKO; report.round = i % 5 + 1; report.difficulty = Difficulty::Hard;
        report.championship = true; report.titleFight = i == 14; report.stats = &stats;
        profile.recordFight(report);
    }
    CHECK(profile.totalFights() == 15); CHECK(profile.totalWins() == 5);
    CHECK(profile.totalLosses() == 5); CHECK(profile.totalDraws() == 5); CHECK(profile.totalFinishes() == 5);
    CHECK(profile.history().size() == 12);
    for (int i = 0; i < 12; ++i) {
        const auto& h = profile.history()[static_cast<std::size_t>(i)];
        CHECK(h.fighter == (14 - i) % 8); CHECK(h.round == (14 - i) % 5 + 1);
    }
    CHECK(profile.history().front().titleFight);
    profile.adaptiveAI = false;
    profile.keyBindings = {{"solo.punch", 74}, {"p2.guard", 32}};
    profile.tournament = Tournament(4, Difficulty::Hard, 2100);
    CHECK(profile.tournament.record(0, profile.tournament.bouts()[0].a, FinishMethod::KO, 1, true));
    profile.recordTournamentWin(4);
    profile.evaluateAchievements({});
    const auto serialized = profile.serialize();
    PlayerProfile restored;
    CHECK(restored.deserialize(serialized)); CHECK(restored.serialize() == serialized);
    CHECK(restored.controls == ControlScheme::Pro && restored.musicMuted);
    CHECK(restored.championship.stage() == 1 && restored.championship.losses() == 1);
    CHECK(restored.career(0).damage == profile.career(0).damage);
    CHECK(!restored.adaptiveAI); CHECK(restored.keyBindings == profile.keyBindings);
    CHECK(restored.tournament.serialize() == profile.tournament.serialize());
    CHECK(restored.isUnlocked("tournament_winner"));

    // A comma decimal separator in the process locale must not affect persisted text.
    struct CommaDecimal : std::numpunct<char> {
        char do_decimal_point() const override { return ','; }
        char do_thousands_sep() const override { return '.'; }
        std::string do_grouping() const override { return "\3"; }
    };
    struct RestoreLocale {
        std::locale old = std::locale();
        ~RestoreLocale() { std::locale::global(old); }
    };
    {
        RestoreLocale restore;
        std::locale::global(std::locale(std::locale::classic(), new CommaDecimal));
        CHECK(profile.serialize() == serialized);
        CHECK(restored.deserialize(serialized)); CHECK(restored.serialize() == serialized);
    }
    CHECK(restored.deserialize(serialized + "future_key=anything\n"));
    CHECK(restored.serialize() == serialized);
    CHECK(!restored.deserialize(serialized + "bad line\nversus=nope\ncareer.8=0\nhistory=broken\ncontrols=wrong\n"));
    CHECK(restored.serialize() == serialized);
    CHECK(!restored.deserialize("bad\ncontrols=pro\nmusic_muted=2\nversus=3\ncareer.0=0 0 0 0 0 0 -1 0 0 0 0\n"));
    CHECK(restored.controls == ControlScheme::Pro); CHECK(!restored.musicMuted); CHECK(restored.versusMatches() == 3);
    CHECK(restored.career(0).xp == 0);
    CHECK(!restored.deserialize("history=0 8 1 1 1 1 0 0\ncareer.0=0 0 0 0 0 0 0 0 0 0 nan\n"));
    CHECK(restored.history().empty()); CHECK(restored.career(0).damage == 0);
    CHECK(restored.deserialize(serialized + serialized)); CHECK(restored.history().size() == 12);

    // Only remove the unique directory that this test itself successfully created.
    const auto directory = std::filesystem::temp_directory_path() /
        std::filesystem::u8path(std::string(u8"\uD504\uB85C\uD544_test_"  /* non-ASCII (Hangul) directory */) +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const bool created = std::filesystem::create_directory(directory);
    CHECK(created);
    if (created) {
        struct Cleanup {
            std::filesystem::path path;
            ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
        } cleanup{directory};
        const auto path = (directory / "nested" / std::filesystem::u8path(u8"\uAE30\uB85D.txt")).u8string();
        CHECK(profile.save(path)); CHECK(restored.load(path)); CHECK(restored.serialize() == serialized);
        profile.recordVersusMatch(); CHECK(profile.save(path)); // Replaces an existing Windows file.
        CHECK(restored.load(path)); CHECK(restored.serialize() == profile.serialize());
        CHECK(!restored.loadedFromBackup());
        { std::ifstream in(std::filesystem::u8path(path + ".bak"), std::ios::binary);
          std::ostringstream content; content << in.rdbuf(); CHECK(content.str() == serialized); }
        { std::ofstream out(std::filesystem::u8path(path), std::ios::binary); out << "corrupt profile"; }
        CHECK(restored.load(path)); CHECK(restored.loadedFromBackup()); CHECK(restored.serialize() == serialized);
        std::filesystem::remove(std::filesystem::u8path(path));
        CHECK(restored.load(path)); CHECK(restored.loadedFromBackup()); CHECK(restored.serialize() == serialized);
        { std::ofstream out(std::filesystem::u8path(path + ".bak")); out << "versus=4\nbad line"; }
        CHECK(!restored.load(path)); CHECK(restored.loadStatus() == ProfileLoadStatus::Corrupt);
        CHECK(restored.serialize() == PlayerProfile{}.serialize()); CHECK(!restored.loadedFromBackup());
        std::filesystem::remove(std::filesystem::u8path(path + ".bak"));
        CHECK(!restored.load(path)); CHECK(restored.loadStatus() == ProfileLoadStatus::NoFile);
        CHECK(profile.save(path));
        // Refuse replacement when the old file cannot be backed up.
        CHECK(std::filesystem::create_directory(std::filesystem::u8path(path + ".bak")));
        CHECK(!profile.save(path));
        CHECK(restored.load(path)); CHECK(!restored.loadedFromBackup());
        CHECK(restored.serialize() == profile.serialize());
        std::filesystem::remove(std::filesystem::u8path(path + ".bak"));
        CHECK(profile.save(path));
        { std::ofstream out(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc); }
        CHECK(restored.load(path)); CHECK(restored.loadedFromBackup());
        CHECK(restored.serialize() == profile.serialize());
        CHECK(!std::filesystem::exists(std::filesystem::u8path(path + ".tmp")));
        const auto beforeMissing = restored.serialize();
        CHECK(!restored.load((directory / "missing.txt").u8string())); CHECK(restored.serialize() == beforeMissing);
        const auto blocker = directory / "file";
        { std::ofstream out(blocker); out << "not a directory"; }
        CHECK(!profile.save((blocker / "profile.txt").u8string()));
    }
    CHECK(!std::filesystem::exists(directory));
    CHECK(!PlayerProfile::defaultPath().empty());
    profile.resetRecords();
    CHECK(profile.controls == ControlScheme::Pro && profile.musicMuted);
    CHECK(profile.totalFights() == 0 && profile.totalTitles() == 0 && profile.versusMatches() == 0);
    CHECK(profile.history().empty()); CHECK(!profile.championship.active()); CHECK(profile.level(0) == 1);
}


void corruptSaveVerification() {
    PlayerProfile profile;
    CHECK(profile.loadStatus() == ProfileLoadStatus::NotLoaded);
    const auto directory = std::filesystem::temp_directory_path() /
        ("ufc_corrupt_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const bool created = std::filesystem::create_directory(directory);
    CHECK(created);
    if (!created) return;
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); } } cleanup{directory};
    const auto path = (directory / std::filesystem::u8path(u8"\uAE30\uB85D.txt")).u8string();
    CHECK(!profile.load(path)); CHECK(profile.loadStatus() == ProfileLoadStatus::NoFile);
    CHECK(profile.quarantinedFiles().empty());
    CHECK(profile.save(path)); CHECK(profile.load(path)); CHECK(profile.loadStatus() == ProfileLoadStatus::Loaded);
    CHECK(profile.save(path));
    auto write = [](const std::string& file, const std::string& bytes) { std::ofstream out(std::filesystem::u8path(file), std::ios::binary); out << bytes; };
    auto read = [](const std::string& file) { std::ifstream in(std::filesystem::u8path(file), std::ios::binary); std::ostringstream out; out << in.rdbuf(); return out.str(); };
    const std::string good = profile.serialize();
    write(path, "bad"); CHECK(profile.load(path)); CHECK(profile.loadStatus() == ProfileLoadStatus::RestoredFromBackup);
    CHECK(profile.loadedFromBackup()); CHECK(profile.quarantinedFiles().empty());
    const std::string noise("\0\xFF\x01", 3);
    write(path, noise); write(path + ".bak", "version=1\ncareer.0=1 0");
    profile.controls = ControlScheme::Pro; profile.musicMuted = true; profile.recordVersusMatch();
    CHECK(!profile.load(path)); CHECK(profile.loadStatus() == ProfileLoadStatus::Corrupt);
    CHECK(!profile.loadedFromBackup()); CHECK(profile.serialize() == PlayerProfile{}.serialize());
    const auto quarantined = profile.quarantinedFiles(); CHECK(quarantined.size() == 2);
    CHECK(!std::filesystem::exists(std::filesystem::u8path(path)));
    CHECK(!std::filesystem::exists(std::filesystem::u8path(path + ".bak")));
    if (quarantined.size() == 2) {
        CHECK(read(quarantined[0]) == noise); CHECK(read(quarantined[1]) == "version=1\ncareer.0=1 0");
        CHECK(quarantined[0].find(path + ".corrupt-") == 0);
        CHECK(quarantined[1].find(path + ".bak.corrupt-") == 0);
        CHECK(profile.save(path)); CHECK(profile.save(path));
        CHECK(read(quarantined[0]) == noise); CHECK(read(quarantined[1]) == "version=1\ncareer.0=1 0");
        // Repeated quarantines in the same second must choose distinct names.
        write(path, noise); write(path + ".bak", noise); CHECK(!profile.load(path));
        CHECK(profile.quarantinedFiles().size() == 2);
        for (const auto& file : profile.quarantinedFiles())
            CHECK(std::find(quarantined.begin(), quarantined.end(), file) == quarantined.end());
        CHECK(read(quarantined[0]) == noise);
    }
    // Directories cannot be read as profile files, but still count as existing damage.
    CHECK(std::filesystem::create_directory(std::filesystem::u8path(path)));
    CHECK(!profile.load(path)); CHECK(profile.loadStatus() == ProfileLoadStatus::Corrupt);
    CHECK(profile.quarantinedFiles().size() == 1);
    CHECK(profile.save(path)); CHECK(profile.load(path)); CHECK(profile.loadStatus() == ProfileLoadStatus::Loaded);
    CHECK(profile.quarantinedFiles().empty());
    // Reserve timestamp names around now, making the collision branch deterministic
    // even if load crosses a second boundary on a busy test runner.
    const auto collisionPath = (directory / "collision.txt").u8string();
    std::vector<std::string> reserved;
    const std::time_t now = std::time(nullptr);
    for (int seconds = -2; seconds <= 10; ++seconds) {
        const std::time_t when = now + seconds;
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &when);
#else
        localtime_r(&when, &local);
#endif
        std::ostringstream stamp; stamp << std::put_time(&local, "%Y%m%d-%H%M%S");
        const auto base = collisionPath + ".corrupt-" + stamp.str();
        for (const auto& suffix : {std::string{}, std::string("-2")}) {
            reserved.push_back(base + suffix); write(reserved.back(), "preserved");
        }
    }
    write(collisionPath, noise); CHECK(!profile.load(collisionPath));
    CHECK(profile.quarantinedFiles().size() == 1);
    if (!profile.quarantinedFiles().empty()) {
        const auto& file = profile.quarantinedFiles().front();
        CHECK(file.substr(file.size() - 2) == "-3"); CHECK(read(file) == noise);
    }
    for (const auto& file : reserved) CHECK(read(file) == "preserved");
    // An existing directory named '.' cannot be renamed into its own child.
    // A failed move must still return Corrupt with no claimed quarantine path.
    CHECK(!profile.load((directory / ".").u8string()));
    CHECK(profile.loadStatus() == ProfileLoadStatus::Corrupt);
    CHECK(profile.quarantinedFiles().empty()); CHECK(std::filesystem::exists(directory));
    for (const auto& bad : {std::string{}, std::string("x=y\n"), std::string("version=1"),
            good.substr(0, good.size() / 2), good + noise, good + "history=0 1 1 1 1 1 0 0 -1\n"})
        CHECK(!profile.deserialize(bad));
    CHECK(profile.deserialize(good));
    // All cuts inside a serialized line are rejected, even if a partial number parses.
    for (std::size_t length = 1; length < good.size(); ++length)
        if (good[length - 1] != '\n') CHECK(!profile.deserialize(good.substr(0, length)));
}

float readStrength(const std::vector<AdaptationRead>& reads, Adaptation kind) {
    for (const auto& read : reads) if (read.kind == kind) return read.strength;
    return 0;
}
void opponentHabits() {
    constexpr float dt = 1.0f / 60;
    for (const auto type : {AttackType::Jab, AttackType::HighKick, AttackType::Takedown}) {
        auto a = FighterFactory::create(0), b = FighterFactory::create(1);
        a->resetForMatch(700, 1); b->resetForMatch(1100, -1);
        OpponentModel model;
        for (int frame = 0; frame < 1200; ++frame) {
            a->recoverStamina(100);
            if (a->canAct()) a->attack(type);
            model.observe(*a, *b, dt); a->update(dt);
        }
        const Adaptation expected = type == AttackType::Jab ? Adaptation::CounterMashing :
            type == AttackType::HighKick ? Adaptation::RangeVsKicks : Adaptation::StuffTakedowns;
        CHECK(readStrength(model.reads(), expected) > .5f);
        for (const auto& read : model.reads()) {
            CHECK(read.text.size() <= 40); CHECK(read.strength >= 0 && read.strength <= 1);
            CHECK(read.text.find_first_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos);
        }
        const float rate = model.habits().attacksPerMinute;
        const float strength = readStrength(model.reads(), expected);
        a->interruptAttack();
        for (int frame = 0; frame < 7200; ++frame) { model.observe(*a, *b, dt); a->update(dt); }
        CHECK(model.habits().attacksPerMinute < rate * .02f);
        CHECK(readStrength(model.reads(), expected) < strength * .1f);
        model.reset(); CHECK(model.habits().observedSeconds == 0); CHECK(model.reads().empty());
    }
    auto a = FighterFactory::create(0), b = FighterFactory::create(1);
    a->resetForMatch(900, 1); b->resetForMatch(1100, -1);
    OpponentModel guard, retreat, dodge;
    for (int frame = 0; frame < 600; ++frame) {
        a->guard(true); guard.observe(*a, *b, dt);
    }
    // Dedicated movement trace avoids resets being interpreted as a new direction.
    retreat.reset(); a->resetForMatch(1500, 1); b->setX(1650);
    for (int frame = 0; frame < 480; ++frame) { a->move(-1, dt, false); retreat.observe(*a, *b, dt); a->update(dt); }
    CHECK(readStrength(guard.reads(), Adaptation::PunishGuard) > .9f);
    CHECK(readStrength(retreat.reads(), Adaptation::PressureRetreat) > .9f);
    a->resetForMatch(900, 1);
    for (int frame = 0; frame < 600; ++frame) {
        a->recoverStamina(100); if (a->canAct()) a->dodge(DodgeKind::Slip);
        dodge.observe(*a, *b, dt); a->update(dt);
    }
    CHECK(readStrength(dodge.reads(), Adaptation::BaitDodges) > .9f);
    // Event mass has exactly a half-life when normalized by time exposure.
    OpponentModel decay; a->resetForMatch(900, 1); a->attack(AttackType::Jab);
    decay.observe(*a, *b, .01f); a->interruptAttack();
    decay.observe(*a, *b, 20);
    const float timeWeight = (1 - std::exp2(-20.01f / 20)) * 20 / std::log(2.0f);
    CHECK(near(decay.habits().attacksPerMinute * timeWeight / 60, .5f, .0001f));
    const float before = decay.habits().observedSeconds;
    decay.observe(*a, *b, -1); decay.observe(*a, *b, std::numeric_limits<float>::quiet_NaN());
    CHECK(decay.habits().observedSeconds == before);
    // Multi-step specials count once, even when each step enters Startup.
    for (int fighter = 0; fighter < 8; ++fighter) {
        a = FighterFactory::create(fighter); a->resetForMatch(900, 1);
        OpponentModel special; CHECK(a->useSpecial());
        for (int frame = 0; frame < 300; ++frame) { special.observe(*a, *b, dt); a->update(dt); }
        CHECK(near(special.habits().specialShare, 1)); CHECK(special.habits().repeatShare == 0);
        CHECK(special.habits().punchShare == 0); CHECK(special.habits().kickShare == 0);
    }
}

std::string observationKey(const Observation& o) {
    std::ostringstream s; s << std::setprecision(std::numeric_limits<float>::max_digits10);
    for (const auto& f : o.fighters)
        s << f.x << ' ' << f.facing << ' ' << f.health << ' ' << f.stamina << ' ' << f.headDamage << ' '
          << f.bodyDamage << ' ' << f.legDamage << ' ' << static_cast<int>(f.state) << ' '
          << static_cast<int>(f.phase) << ' ' << static_cast<int>(f.attack) << ' ' << f.phaseProgress << ' '
          << f.specialCooldown << ' ' << f.knockdowns << ' ';
    s << o.distance << ' ' << o.round << ' ' << o.maxRounds << ' ' << o.roundTimeLeft << ' '
      << static_cast<int>(o.roundPhase) << ' ' << o.over << ' ' << o.winner << ' ' << static_cast<int>(o.method) << ' ' << o.fightSeconds;
    return s.str();
}
bool sameCommand(const FighterCommand& a, const FighterCommand& b) {
    return a.moveDir == b.moveDir && a.fastStep == b.fastStep && a.guard == b.guard && a.slip == b.slip &&
        a.duck == b.duck && a.hasAttack == b.hasAttack && a.attack == b.attack && a.special == b.special;
}
void adaptiveControllers() {
    auto a = FighterFactory::create(0), b = FighterFactory::create(1);
    a->resetForMatch(700, 1); b->resetForMatch(1100, -1);
    std::vector<AIController> ais;
    for (int d = 0; d < 4; ++d) { ais.emplace_back(a->profile().style, static_cast<Difficulty>(d), 101); ais.back().setAdaptive(true); }
    AIController fixed(a->profile().style, Difficulty::Hard, 101);
    for (int frame = 0; frame < 1200; ++frame) {
        b->recoverStamina(100); if (b->canAct()) b->attack(AttackType::Jab);
        for (auto& ai : ais) ai.update(*a, *b, 1.0f / 60);
        fixed.update(*a, *b, 1.0f / 60); b->update(1.0f / 60);
    }
    CHECK(fixed.activeReads().empty()); CHECK(fixed.opponentModel().habits().attacksPerMinute > 15);
    constexpr float expected[]{.25f, .55f, .8f, 1};
    for (int d = 0; d < 4; ++d) CHECK(near(readStrength(ais[d].activeReads(), Adaptation::CounterMashing), expected[d]));
    ais[3].setAdaptive(false); CHECK(ais[3].activeReads().empty());
    AIController one(a->profile().style, Difficulty::Hard, 123), two(a->profile().style, Difficulty::Hard, 123);
    one.setAdaptive(true); two.setAdaptive(true);
    for (int frame = 0; frame < 1500; ++frame) {
        b->recoverStamina(100); if (b->canAct()) b->attack(AttackType::Jab);
        CHECK(sameCommand(one.update(*a, *b, 1.0f / 60), two.update(*a, *b, 1.0f / 60))); b->update(1.0f / 60);
    }
    int counters[2]{};
    for (int seed = 1; seed <= 16; ++seed) for (int adaptive = 0; adaptive < 2; ++adaptive) {
        MatchConfig config; config.seed = static_cast<unsigned>(seed); config.versus = true;
        FightEnv env(0, 0, config);
        AIController ai(env.match().fighter(1).profile().style, Difficulty::Hard, static_cast<unsigned>(seed * 2 + 2));
        ai.setAdaptive(adaptive != 0);
        for (int frame = 0; frame < 240 * 60 && !env.observe().over; ++frame) {
            FighterCommand ca, cb;
            if (env.observe().roundPhase == RoundManager::Phase::Fighting) {
                ca = habitCommand(HabitBot::Masher, env.match().fighter(0), env.match().fighter(1), frame);
                cb = ai.update(env.match().fighter(1), env.match().fighter(0), 1.0f / 60);
            }
            env.step(ca, cb);
        }
        counters[adaptive] += env.match().stats(1).counterHits();
    }
    std::cout << "  Masher counters fixed=" << counters[0] << " adaptive=" << counters[1] << '\n';
    CHECK(counters[1] > counters[0] + 16);
}

void researchEnvironment() {
    MatchConfig config; config.seed = 2100; config.spectate = true; config.training = true;
    FightEnv env(0, 1, config), other(0, 1, config);
    CHECK(env.match().isVersus()); CHECK(!env.match().isSpectate()); CHECK(!env.match().isTraining());
    const auto initial = observationKey(env.observe());
    for (int frame = 0; frame < 2500; ++frame) {
        const auto ca = habitCommand(HabitBot::Masher, env.match().fighter(0), env.match().fighter(1), frame);
        const auto cb = habitCommand(HabitBot::HighKicker, env.match().fighter(1), env.match().fighter(0), frame);
        const auto x = env.step(ca, cb), y = other.step(ca, cb);
        CHECK(observationKey(x.observation) == observationKey(y.observation)); CHECK(x.done == y.done);
        CHECK(x.events.size() == y.events.size());
        for (std::size_t i = 0; i < x.events.size(); ++i) {
            CHECK(x.events[i].type == y.events[i].type); CHECK(x.events[i].fighter == y.events[i].fighter);
            CHECK(x.events[i].text == y.events[i].text); CHECK(x.events[i].magnitude == y.events[i].magnitude);
        }
    }
    CHECK(observationKey(env.reset(2100)) == initial); CHECK(!env.observe().over);
    const auto first = env.step({}, {}); CHECK(!first.events.empty());
    CHECK(first.events.front().type == MatchEvent::Type::RoundStart); CHECK(env.step({}, {}).events.empty());
    env.reset(2100);
    StepResult last;
    for (int frame = 0; frame < 240 * 60 && !env.observe().over; ++frame) last = env.step({}, {});
    CHECK(last.done); CHECK(last.observation.over); CHECK(last.observation.method == FinishMethod::Draw);
    const auto frozen = env.step({}, {}); CHECK(frozen.done); CHECK(frozen.events.empty());
    CHECK(observationKey(frozen.observation) == observationKey(last.observation));
    for (bool adaptive : {false, true}) {
        const unsigned seed = 512;
        MatchConfig cfg; cfg.versus = true; cfg.seed = seed;
        Match manual(FighterFactory::create(3), FighterFactory::create(6), cfg);
        AIController a(manual.fighter(0).profile().style, Difficulty::Normal, seed * 2 + 1);
        AIController b(manual.fighter(1).profile().style, Difficulty::Hard, seed * 2 + 2);
        a.setAdaptive(adaptive); b.setAdaptive(adaptive);
        for (int frame = 0; frame < 240 * 60 && !manual.isOver(); ++frame) {
            FighterCommand ca, cb;
            if (manual.rounds().phase() == RoundManager::Phase::Fighting) {
                ca = a.update(manual.fighter(0), manual.fighter(1), 1.0f / 60);
                cb = b.update(manual.fighter(1), manual.fighter(0), 1.0f / 60);
            }
            manual.update(1.0f / 60, ca, cb); manual.drainEvents();
        }
        const auto result = simulateBout(3, 6, Difficulty::Normal, Difficulty::Hard, seed, adaptive, 3, 240);
        CHECK(!result.capped); CHECK(result.winnerSide == manual.result().winner); CHECK(result.method == manual.result().method);
        CHECK(result.round == manual.result().endRound); CHECK(result.seconds == manual.fightSeconds());
        for (int side = 0; side < 2; ++side) {
            CHECK(result.stats[side].totalStrikes() == manual.stats(side).totalStrikes());
            CHECK(result.stats[side].damageDealt() == manual.stats(side).damageDealt());
            CHECK(result.stats[side].counterHits() == manual.stats(side).counterHits());
            CHECK(result.stats[side].damageTaken() == manual.stats(side).damageTaken());
        }
    }
    const auto capped = simulateBout(0, 1, Difficulty::Hard, Difficulty::Hard, 4, false, 3, .5f);
    CHECK(capped.capped); CHECK(capped.winnerSide == -1); CHECK(capped.method == FinishMethod::None);
    CHECK(capped.seconds == 0);
}

void spectatorAndStats() {
    MatchConfig config; config.seed = 42; config.spectate = true; config.versus = true; config.adaptiveAI = true;
    config.spectatorDifficulty = Difficulty::Easy; config.difficulty = Difficulty::Champion;
    Match one(FighterFactory::create(0), FighterFactory::create(1), config);
    Match two(FighterFactory::create(0), FighterFactory::create(1), config);
    CHECK(one.isSpectate()); CHECK(!one.isVersus()); CHECK(one.ai(0)); CHECK(one.ai(1)); CHECK(!one.ai(-1)); CHECK(!one.ai(2));
    CHECK(one.ai(0)->difficulty() == Difficulty::Easy); CHECK(one.ai(1)->difficulty() == Difficulty::Champion);
    CHECK(one.ai(0)->adaptive()); CHECK(one.ai(1)->adaptive());
    FighterCommand ignored; ignored.hasAttack = ignored.special = ignored.slip = ignored.guard = true; ignored.moveDir = -1;
    int counter[2]{}, perfect[2]{};
    for (int frame = 0; frame < 240 * 60 && !one.isOver(); ++frame) {
        one.update(1.0f / 60, ignored, ignored); two.update(1.0f / 60, {}, {});
        CHECK(observationKey(FightEnv::observe(one)) == observationKey(FightEnv::observe(two)));
        for (const auto& event : one.drainEvents()) {
            if (event.type == MatchEvent::Type::CounterHit) ++counter[event.fighter];
            if (event.type == MatchEvent::Type::PerfectDodge) ++perfect[1 - event.fighter];
        }
        two.drainEvents();
    }
    CHECK(one.isOver());
    for (int side = 0; side < 2; ++side) {
        CHECK(one.stats(side).counterHits() == counter[side]); CHECK(one.stats(side).perfectDodges() == perfect[side]);
        CHECK(one.habits(side).habits().observedSeconds > 0);
    }
    one.restart(); two.restart(); CHECK(!one.isOver()); CHECK(one.habits(0).habits().observedSeconds == 0);
    CHECK(one.ai(0)->opponentModel().habits().observedSeconds == 0); CHECK(one.stats(1).damageTaken() == 0);
    for (int frame = 0; frame < 600; ++frame) {
        one.update(1.0f / 60, {}, {}); two.update(1.0f / 60, ignored, ignored);
        CHECK(observationKey(FightEnv::observe(one)) == observationKey(FightEnv::observe(two)));
    }
    config.training = true;
    Match training(FighterFactory::create(0), FighterFactory::create(1), config);
    CHECK(training.isTraining()); CHECK(!training.isSpectate()); CHECK(!training.isVersus()); CHECK(!training.ai(0)); CHECK(training.ai(1));
    config.training = false; config.spectate = false;
    Match versus(FighterFactory::create(0), FighterFactory::create(1), config);
    CHECK(!versus.ai(0)); CHECK(!versus.ai(1));
    advance(versus, 2.1f); versus.fighter(0).setX(900); versus.fighter(1).setX(1000);
    FighterCommand jab, guard; jab.hasAttack = true; guard.guard = true;
    versus.update(1.0f / 120, jab, guard);
    for (int i = 0; i < 30; ++i) versus.update(1.0f / 120, {}, guard);
    CHECK(versus.stats(1).damageTaken() > 0);
    CHECK(near(versus.stats(1).damageTaken(), 100 - versus.fighter(1).getHealth()));
    versus.fighter(1).guard(false); versus.fighter(1).takeDamage(versus.fighter(1).getHealth() - 1, Target::Head, 0);
    const float hp = versus.fighter(1).getHealth();
    const float prior = versus.stats(1).damageTaken();
    for (int frame = 0; frame < 120 && !versus.isOver(); ++frame) versus.update(1.0f / 60, jab, {});
    CHECK(near(versus.stats(1).damageTaken() - prior, hp));
    FightStatistics stats; stats.recordCounterHit(); stats.recordPerfectDodge(); stats.recordDamageTaken(12); stats.recordDamageTaken(-5);
    stats.resetRound(); CHECK(stats.counterHits() == 1); CHECK(stats.perfectDodges() == 1); CHECK(stats.damageTaken() == 12);
    stats.reset(); CHECK(stats.counterHits() == 0); CHECK(stats.perfectDodges() == 0); CHECK(stats.damageTaken() == 0);
    Match contact(FighterFactory::create(0), FighterFactory::create(1), config);
    advance(contact, 2.1f); contact.fighter(0).setX(900); contact.fighter(1).setX(1000);
    FighterCommand slip; slip.slip = true;
    contact.update(1.0f / 120, slip, jab);
    for (int frame = 0; frame < 18; ++frame) contact.update(1.0f / 120, {}, {});
    CHECK(contact.stats(0).perfectDodges() == 1); CHECK(contact.stats(1).perfectDodges() == 0);
    CHECK(contact.stats(0).damageTaken() == 0);
    contact.restart(); advance(contact, 2.1f); contact.fighter(0).setX(900); contact.fighter(1).setX(1000);
    FighterCommand cross = jab; cross.attack = AttackType::Cross;
    contact.update(1.0f / 120, jab, cross);
    for (int frame = 0; frame < 18; ++frame) contact.update(1.0f / 120, {}, {});
    CHECK(contact.stats(0).counterHits() == 1); CHECK(contact.stats(1).counterHits() == 0);
}

void tournamentBrackets() {
    Tournament inactive; CHECK(!inactive.active()); CHECK(inactive.currentBout() == -1); CHECK(inactive.champion() == -1);
    CHECK(!Tournament(8, Difficulty::Hard, 4).active()); CHECK(!Tournament(0, static_cast<Difficulty>(9), 4).active());
    std::mt19937 rng(7654);
    for (int player = -1; player < 8; ++player) for (unsigned seed = 0; seed < 12; ++seed) {
        Tournament t(player, Difficulty::Hard, seed), duplicate(player, Difficulty::Hard, seed);
        CHECK(t.serialize() == duplicate.serialize()); CHECK(t.spectator() == (player < 0)); CHECK(t.bouts().size() == 7);
        std::set<int> entrants;
        for (int i = 0; i < 4; ++i) { entrants.insert(t.bouts()[i].a); entrants.insert(t.bouts()[i].b); }
        CHECK(entrants.size() == 8);
        for (int bout = 0; bout < 7; ++bout) {
            CHECK(t.currentBout() == bout); CHECK(!t.finished());
            const auto b = t.bouts()[bout]; CHECK(b.a >= 0 && b.b >= 0 && b.a != b.b);
            const auto before = t.serialize();
            CHECK(!t.record(bout + 1, b.a, FinishMethod::KO, 1, true));
            CHECK(!t.record(bout, -1, FinishMethod::KO, 1, true));
            CHECK(!t.record(bout, b.a, FinishMethod::Draw, 1, true));
            CHECK(!t.record(bout, b.a, FinishMethod::None, 1, true));
            CHECK(!t.record(bout, b.a, FinishMethod::KO, 0, true));
            CHECK(!t.record(bout, b.a, FinishMethod::KO, 6, true));
            CHECK(t.serialize() == before);
            const int winner = rng() % 2 ? b.a : b.b;
            CHECK(t.record(bout, winner, FinishMethod::Decision, 3, !t.playerInBout(bout)));
            if (t.playerInBout(bout) && winner != player) CHECK(t.playerEliminated());
            CHECK(duplicate.deserialize(t.serialize())); CHECK(duplicate.serialize() == t.serialize());
            CHECK(duplicate.bouts().back().a == t.bouts().back().a);
        }
        CHECK(t.finished()); CHECK(t.champion() >= 0); CHECK(t.currentBout() == -1);
        CHECK(!t.record(6, t.champion(), FinishMethod::KO, 1, false));
        CHECK(t.playerEliminated() == (player >= 0 && t.champion() != player));
        for (const auto& bad : {std::string("garbage"), t.serialize() + " extra", t.serialize() + "\n",
                std::string("v1 0 1 -1"), t.serialize().substr(0, 20)}) {
            CHECK(!duplicate.deserialize(bad)); CHECK(!duplicate.active()); CHECK(duplicate.bouts().empty());
        }
    }
    CHECK(inactive.deserialize("")); CHECK(!inactive.active());
    CHECK(std::string(Tournament::stageName(0)) == "QUARTER-FINAL");
    CHECK(std::string(Tournament::stageName(4)) == "SEMI-FINAL"); CHECK(std::string(Tournament::stageName(6)) == "FINAL");
}

void cornerRules() {
    MatchConfig config; config.versus = true; config.seed = 42;
    Match match(FighterFactory::create(0), FighterFactory::create(1), config);
    CHECK(cornerAdvice(match, 0, 0).empty()); CHECK(cornerAdvice(match, -1).empty()); CHECK(cornerAdvice(match, 2).empty());
    CHECK(cornerAdvice(match, 0) == cornerAdvice(match, 0));
    match.fighter(0).takeDamage(46, Target::Head, 0); match.fighter(0).takeDamage(31, Target::Leg, 0);
    match.fighter(0).spendStamina(80);
    const auto lines = cornerAdvice(match, 0, 20);
    CHECK(lines.front() == "You are hurt - protect yourself and reset");
    CHECK(std::find(lines.begin(), lines.end(), "Your lead leg is hurt - stop eating low kicks") != lines.end());
    CHECK(std::find(lines.begin(), lines.end(), "Stamina is low - guard up and breathe") != lines.end());
    CHECK(cornerAdvice(match, 0, 1).size() == 1);
    CHECK(std::set<std::string>(lines.begin(), lines.end()).size() == lines.size());
    for (const auto& line : lines) CHECK(line.size() <= 60);
    match.restart(); FighterCommand guard; guard.guard = true;
    for (int frame = 0; frame < 600; ++frame) match.update(1.0f / 60, {}, guard);
    const auto turtle = cornerAdvice(match, 0, 20);
    CHECK(std::find(turtle.begin(), turtle.end(), "He holds his guard - work the body or clinch") != turtle.end());
    match.restart();
    for (int frame = 0; frame < 900; ++frame) {
        FighterCommand jab; jab.hasAttack = frame % 25 == 0;
        match.update(1.0f / 60, jab, {});
    }
    const auto misses = cornerAdvice(match, 0, 20);
    CHECK(std::any_of(misses.begin(), misses.end(), [](const std::string& s) { return s.find("Accuracy ") == 0; }));
    CHECK(std::find(misses.begin(), misses.end(), "You are predictable - mix your targets and timing") != misses.end());
}

void achievementConditions() {
    CHECK(achievementList().size() == 20);
    std::set<std::string> ids;
    for (const auto& def : achievementList()) {
        CHECK(ids.insert(def.id).second);
        CHECK(std::string(def.id).find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == std::string::npos);
        CHECK(std::string(def.title).find_first_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos);
        PlayerProfile empty; CHECK(empty.evaluateAchievements({}).empty()); CHECK(!empty.isUnlocked(def.id));
    }
    // Each row isolates a boundary; evaluation is idempotent and never mutates records.
    for (const auto& def : achievementList()) for (bool pass : {false, true}) {
        PlayerProfile p; FightStatistics stats; FightReport report;
        report.fighter = 0; report.opponent = 1; report.outcome = -1; report.stats = &stats;
        AchievementContext c; c.report = &report; c.own = &stats;
        const std::string id = def.id;
        if (id == "first_win") report.outcome = pass ? 1 : 0;
        else if (id == "ko_artist") {
            FightReport r = report; r.outcome = 1; r.method = FinishMethod::KO;
            for (int i = 0; i < (pass ? 10 : 9); ++i) p.recordFight(r);
            r.method = FinishMethod::Submission; for (int i = 0; i < 15; ++i) p.recordFight(r);
        } else if (id == "flawless") { report.outcome = 1; stats.recordDamageTaken(pass ? 9.99f : 10); }
        else if (id == "comeback") { report.outcome = 1; c.knockdownsSuffered = pass ? 1 : 0; }
        else if (id == "combo_master") stats.recordCombo(pass ? 5 : 4);
        else if (id == "untouchable") for (int i = 0; i < (pass ? 3 : 2); ++i) stats.recordPerfectDodge();
        else if (id == "counter_puncher") for (int i = 0; i < (pass ? 5 : 4); ++i) stats.recordCounterHit();
        else if (id == "go_the_distance") { report.outcome = 1; report.method = pass ? FinishMethod::Decision : FinishMethod::KO; }
        else if (id == "five_round_war") {
            report.outcome = 1; report.method = FinishMethod::Decision; report.titleFight = true; report.round = pass ? 5 : 3;
        } else if (id == "champion") c.championshipWon = pass;
        else if (id == "tournament_winner") c.tournamentWon = pass;
        else if (id == "globetrotter") {
            FightReport r = report; r.outcome = 1;
            for (int i = 0; i < (pass ? 8 : 7); ++i) { r.fighter = i; r.opponent = (i + 1) % 8; p.recordFight(r); }
        } else if (id == "legend") {
            CHECK(p.deserialize("version=1\ncareer.0=0 0 0 0 0 0 " + std::to_string(pass ? 6750 : 6749) + " 0 0 0 0\n"));
        } else if (id == "giant_killer") { report.outcome = 1; report.difficulty = pass ? Difficulty::Champion : Difficulty::Hard; }
        else if (id == "outsmart") { report.outcome = 1; report.difficulty = Difficulty::Hard; c.adaptiveOpponent = pass; }
        else if (id == "rival_night") for (int i = 0; i < (pass ? 10 : 9); ++i) p.recordVersusMatch();
        else if (id == "sharpshooter") {
            for (int i = 0; i < 20; ++i) { stats.recordAttempt(); if (i < (pass ? 14 : 13)) stats.recordLanded(Target::Head, 1); }
        } else if (id == "leg_kicker") for (int i = 0; i < (pass ? 15 : 14); ++i) stats.recordLanded(Target::Leg, 1);
        else if (id == "specialist") { report.outcome = 1; for (int i = 0; i < (pass ? 3 : 2); ++i) stats.recordSpecial(); }
        else if (id == "spectator") { c.spectated = pass; c.report = nullptr; c.own = nullptr; }
        const int fights = p.totalFights();
        p.evaluateAchievements(c); CHECK(p.isUnlocked(id) == pass); CHECK(p.totalFights() == fights);
        CHECK(p.evaluateAchievements(c).empty());
        if (pass) {
            const auto date = p.unlockedAchievements().at(id); CHECK(date.size() == 10); CHECK(date[4] == '-' && date[7] == '-');
            PlayerProfile restored; CHECK(restored.deserialize(p.serialize())); CHECK(restored.isUnlocked(id));
            CHECK(restored.serialize() == p.serialize());
        }
    }
    // Additional necessary predicates, independent of the numerical boundary above.
    for (int variant = 0; variant < 5; ++variant) {
        PlayerProfile p; FightStatistics s; FightReport r; r.opponent = 1; r.outcome = 1;
        r.method = FinishMethod::Decision; r.titleFight = true; r.round = 5; r.difficulty = Difficulty::Champion;
        for (int i = 0; i < 3; ++i) s.recordSpecial();
        AchievementContext c; c.report = &r; c.own = &s; c.knockdownsSuffered = 1; c.adaptiveOpponent = true;
        if (variant == 0) r.outcome = -1;
        if (variant == 1) c.spectated = true;
        if (variant == 2) c.versus = true;
        if (variant == 3) c.report = nullptr;
        if (variant == 4) r.outcome = 0;
        p.evaluateAchievements(c);
        for (const char* id : {"flawless", "comeback", "specialist", "go_the_distance", "five_round_war", "giant_killer", "outsmart"})
            CHECK(!p.isUnlocked(id));
    }
    PlayerProfile lowVolume; FightStatistics s;
    for (int i = 0; i < 19; ++i) { s.recordAttempt(); s.recordLanded(Target::Head, 1); }
    AchievementContext c; c.own = &s; lowVolume.evaluateAchievements(c); CHECK(!lowVolume.isUnlocked("sharpshooter"));
    PlayerProfile noStats; FightReport r; r.opponent = 1; r.outcome = 1; c = {}; c.report = &r;
    noStats.evaluateAchievements(c); CHECK(!noStats.isUnlocked("flawless"));
    r.difficulty = Difficulty::Normal; c.adaptiveOpponent = true;
    noStats.evaluateAchievements(c); CHECK(!noStats.isUnlocked("outsmart"));
    r.method = FinishMethod::Decision; r.round = 5; r.titleFight = false;
    noStats.evaluateAchievements(c); CHECK(!noStats.isUnlocked("five_round_war"));
}

void contentPersistence() {
    PlayerProfile p; p.controls = ControlScheme::Pro; p.adaptiveAI = false;
    p.keyBindings = {{"p1.jab", 74}, {"p2_guard", -1}};
    p.tournament = Tournament(0, Difficulty::Champion, 2100);
    const auto first = p.tournament.bouts()[0]; CHECK(p.tournament.record(0, first.a, FinishMethod::KO, 1, true));
    p.recordTournamentWin(-1); p.recordTournamentWin(8); CHECK(p.tournamentWins() == 0);
    p.recordTournamentWin(0); p.recordTitle(0); p.evaluateAchievements({});
    CHECK(p.isUnlocked("tournament_winner")); CHECK(p.isUnlocked("champion"));
    PlayerProfile copy; CHECK(copy.deserialize(p.serialize())); CHECK(copy.serialize() == p.serialize());
    CHECK(copy.tournament.serialize() == p.tournament.serialize()); CHECK(copy.keyBindings == p.keyBindings); CHECK(copy.tournamentWins() == 1);
    CHECK(!copy.adaptiveAI);
    p.resetRecords(); CHECK(p.controls == ControlScheme::Pro); CHECK(!p.adaptiveAI); CHECK(p.keyBindings == copy.keyBindings);
    CHECK(p.unlockedCount() == 0); CHECK(p.tournamentWins() == 0); CHECK(!p.tournament.active());
    CHECK(p.deserialize("version=1\ncontrols=pro\nversus=9\n")); CHECK(p.keyBindings.empty()); CHECK(p.tournamentWins() == 0);
    CHECK(p.adaptiveAI);
    for (const auto& bad : {"tournament=garbage", "tournament_wins=-1", "knockout_wins=-1", "adaptive_ai=2", "bind.=4", "bind.jab=abc",
                            "achievement.first_win=2026-02-30", "achievement.first_win=2026-1-01", "achievement.=2026-01-01"})
        CHECK(!p.deserialize(std::string("version=1\n") + bad + "\n"));
    FightReport report; report.opponent = 1; report.outcome = 1; report.method = FinishMethod::TKO;
    p = PlayerProfile{}; for (int i = 0; i < 9; ++i) p.recordFight(report);
    CHECK(copy.deserialize(p.serialize())); copy.recordFight(report); copy.evaluateAchievements({}); CHECK(copy.isUnlocked("ko_artist"));
    CHECK(!p.isUnlocked("ko_artist"));
    // A forged later result cannot bypass bracket propagation or ordered play.
    Tournament t(0, Difficulty::Hard, 4); auto text = t.serialize();
    text.replace(text.size() - 10, 10, "0 1 1 1 1"); CHECK(!t.deserialize(text)); CHECK(!t.active());
}


void sdkNative() {
    const auto seed = FightEnv::nativeSeedFor(0);
    CHECK(seed != 0); CHECK(seed == FightEnv::nativeSeedFor(0));
    FightEnv env(0, 1), isolated(0, 1);
    env.reset(seed); isolated.reset(seed); env.startRecording("native fixture", "{}");
    std::mt19937 rng(2022);
    for (int i = 0; i < 2000; ++i) {
        FighterCommand a, b;
        a.moveDir = float(int(rng() % 2001) - 1000) / 1000.0f; b.moveDir = float(int(rng() % 2001) - 1000) / 1000.0f;
        a.hasAttack = rng() % 5 == 0; b.hasAttack = rng() % 5 == 0;
        a.attack = static_cast<AttackType>(rng() % int(AttackType::Count));
        b.attack = static_cast<AttackType>(rng() % int(AttackType::Count));
        a.guard = rng() % 7 == 0; b.slip = rng() % 11 == 0;
        env.step(a,b);
        CHECK(hashObservation(env.observe()) == hashObservation(isolated.step(a,b).observation));
    }
    auto path = std::filesystem::temp_directory_path() / std::filesystem::u8path(u8"ufc_\u03b1_\ud55c.ufctrace");
    std::string error; CHECK(env.trace().save(path.u8string(), &error));
    FightTrace loaded; CHECK(FightTrace::load(path.u8string(), loaded, &error));
    CHECK(loaded.steps.size() == 2000);
    for (std::size_t i = 0; i < loaded.steps.size(); ++i) {
        CHECK(sameCommand(loaded.steps[i].a, env.trace().steps[i].a));
        CHECK(sameCommand(loaded.steps[i].b, env.trace().steps[i].b));
    }
    auto invalid = loaded; invalid.steps[0].a.moveDir = std::numeric_limits<float>::infinity();
    CHECK(!invalid.save(path.u8string(), &error));
    CHECK(env.trace().save(path.u8string(), &error));
    TracePlayer player(loaded); while (!player.done()) CHECK(player.stepOnce()); CHECK(player.verified());
    loaded.steps[23].stateHash ^= 1;
    TracePlayer corrupt(loaded); while (!corrupt.done()) corrupt.stepOnce();
    CHECK(!corrupt.verified()); CHECK(corrupt.mismatchAt() == 23);
    { std::ofstream truncated(path); truncated << "UFCTRACE 1\n"; }
    CHECK(!FightTrace::load(path.u8string(), loaded, &error)); std::filesystem::remove(path);
    {   // regenerates the Python fixture only when asked (UFC_WRITE_FIXTURE=1); never litters the working directory
        const bool want = envFlagSet("UFC_WRITE_FIXTURE");
        const auto fixture = want
                                 ? std::filesystem::path("python/tests/data/native_fixture.ufctrace")
                                 : std::filesystem::temp_directory_path() / "ufc_native_fixture.ufctrace";
        CHECK(env.trace().save(fixture.u8string(), &error));
        if (!want) std::filesystem::remove(fixture);
    }
    const auto before = hashObservation(isolated.observe()); env.reset(seed);
    CHECK(hashObservation(isolated.observe()) == before); CHECK(env.trace().steps.empty());
    env.stopRecording();
    NativeController ai(0, Difficulty::Hard, true, 14);
    std::vector<FighterCommand> commands;
    for (int pass = 0; pass < 2; ++pass) {
        env.reset(seed); ai.reset(14);
        for (int i = 0; i < 1200; ++i) {
            auto cmd = ai.act(env, 0);
            if (pass == 0) commands.push_back(cmd);
            else {
                const auto& c = commands[i];
                CHECK(cmd.moveDir == c.moveDir && cmd.fastStep == c.fastStep && cmd.guard == c.guard &&
                      cmd.slip == c.slip && cmd.duck == c.duck && cmd.hasAttack == c.hasAttack &&
                      cmd.attack == c.attack && cmd.special == c.special);
            }
            env.step(cmd, {});
        }
    }
    env.reset(seed); env.step({}, {}, 2.1f);
    const auto advanced = hashObservation(env.observe());
    CHECK(advanced != hashObservation(env.reset(seed)));
    FightEnv moved(std::move(env)); CHECK(hashObservation(moved.observe()) == hashObservation(isolated.reset(seed)));
}

void run(const char* name, void (*test)()) {
    const int before = failures;
    try { test(); } catch (const std::exception& e) { ++failures; std::cerr << "  EXCEPTION: " << e.what() << '\n'; }
    std::cout << (failures == before ? "[PASS] " : "[FAIL] ") << name << '\n';
}
}
// --replay exit status: verified, mismatch, load failure, interruption, ordinary exit (v2.2.1).
// Trace command floats: exact round trip of edge values, rejection of invalid text, and a checked-in
// fixture that every C++ standard library must write byte-identically and read back bit-exactly
// (the fixture was written by one standard library and is read by the others in CI/tests).
static std::uint32_t floatBits(float v) { std::uint32_t b; std::memcpy(&b, &v, 4); return b; }
static float bitsFloat(std::uint32_t b) { float v; std::memcpy(&v, &b, 4); return v; }
static void traceFloatSerialization() {
    const std::uint32_t edges[] = {
        0x00000000u, 0x80000000u,              // +0, -0
        0x00000001u, 0x80000001u,              // smallest subnormals
        0x007FFFFFu, 0x00400000u,              // largest and a mid subnormal
        0x00800000u, 0x80800000u,              // FLT_MIN
        0x7F7FFFFFu, 0xFF7FFFFFu, 0x7F7FFFFEu, // FLT_MAX, -FLT_MAX, just below
        0x3DCCCCCDu, 0x3EAAAAABu, 0x3F800001u, // 0.1f, 1/3, nextafter(1)
        0xBF800000u, 0x3F7FFFFFu, 0x34000000u};// -1, nextbefore(1), 2^-23
    FightTrace trace;
    trace.header.engineVersion = "test"; trace.header.buildId = "float-edges"; trace.header.nativeSeed = 7;
    trace.header.label = "float edge cases"; trace.header.metadataJson = "{}";
    const int n = static_cast<int>(sizeof(edges) / sizeof(edges[0]));
    for (int i = 0; i < n; ++i) {
        TraceStep s; s.a.moveDir = bitsFloat(edges[i]); s.b.moveDir = bitsFloat(edges[n - 1 - i]);
        s.a.attack = AttackType::Jab; s.b.guard = true; s.stateHash = UINT64_C(0x0123456789abcdef) + i;
        trace.steps.push_back(s);
    }
    std::string error;
    const auto temp = std::filesystem::temp_directory_path() / "ufc_float_edges.ufctrace";
    CHECK(trace.save(temp.u8string(), &error));
    FightTrace loaded;
    CHECK(FightTrace::load(temp.u8string(), loaded, &error));
    CHECK(loaded.steps.size() == trace.steps.size());
    for (int i = 0; i < n && i < static_cast<int>(loaded.steps.size()); ++i) {
        CHECK(floatBits(loaded.steps[i].a.moveDir) == edges[i]);           // bit-exact, keeps the sign of zero
        CHECK(floatBits(loaded.steps[i].b.moveDir) == edges[n - 1 - i]);
        CHECK(loaded.steps[i].stateHash == trace.steps[i].stateHash);
    }
    const auto readAll = [](const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary); std::ostringstream ss; ss << in.rdbuf(); return ss.str(); };
    const std::string written = readAll(temp);

    // checked-in fixture: identical bytes from this standard library, identical bits when read
    const auto fixture = std::filesystem::u8path(UFC_SOURCE_DIR) / "tests" / "data" / "float_edge_cases.ufctrace";
    if (envFlagSet("UFC_WRITE_FIXTURE")) {
        std::filesystem::create_directories(fixture.parent_path());
        CHECK(trace.save(fixture.u8string(), &error));
    }
    CHECK(std::filesystem::exists(fixture));
    if (std::filesystem::exists(fixture)) {
        CHECK(readAll(fixture) == written);
        FightTrace fromFixture;
        CHECK(FightTrace::load(fixture.u8string(), fromFixture, &error));
        for (int i = 0; i < n && i < static_cast<int>(fromFixture.steps.size()); ++i)
            CHECK(floatBits(fromFixture.steps[i].a.moveDir) == edges[i]);
    }

    // invalid numeric text in a command field is rejected (never parsed as some other value)
    const auto body = written.find("---\n") + 4;
    const auto tokenEnd = written.find(' ', body);
    for (const char* bad : {"nan", "NaN", "inf", "-inf", "infinity", "1e39", "-1e39", "3.5e38", "abc", "0x1p-3",
                            "1.0.0", "--1", "1e", "+", "0.5f"}) {
        const std::string text = written.substr(0, body) + bad + written.substr(tokenEnd);
        const auto badPath = std::filesystem::temp_directory_path() / "ufc_float_bad.ufctrace";
        { std::ofstream out(badPath, std::ios::binary); out << text; }
        FightTrace rejected;
        const bool ok = FightTrace::load(badPath.u8string(), rejected, &error);
        if (ok) std::cout << "  accepted invalid float text: " << bad << '\n';
        CHECK(!ok);
        std::filesystem::remove(badPath);
    }
    // non-finite commands are never written
    for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                      -std::numeric_limits<float>::infinity()}) {
        FightTrace invalid = trace; invalid.steps[0].a.moveDir = bad;
        CHECK(!invalid.save(temp.u8string(), &error));
    }
    std::filesystem::remove(temp);
}

// ------------------------------------------------------------------------ live protocol (no sockets)
// LCHECK: like CHECK but without stringizing (MSVC cannot stringize raw string literals in macros)
#define LCHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
    std::cout << "  FAIL " << __FILE__ << ":" << __LINE__ << '\n'; } } while (0)
namespace livetest {
struct Peer {
    LiveProtocol& p; int conn; double* clock; std::vector<LiveOutgoing> outbox;
    // sends one line and returns every response addressed to this connection
    std::vector<json::Value> send(const std::string& line) {
        std::vector<LiveOutgoing> out; p.handle(conn, line, *clock, out);
        std::vector<json::Value> mine;
        for (auto& o : out) {
            json::Value v; std::string e;
            if (o.conn == conn) { json::parse(o.text, v, &e); mine.push_back(v); }
            else outbox.push_back(o);
        }
        return mine;
    }
    json::Value one(const std::string& line) {
        auto r = send(line);
        return r.size() == 1 ? r[0] : json::Value::object();
    }
};
bool ok(const json::Value& v) { const auto* o = v.find("ok"); return o && o->isBool() && o->asBool(); }
std::string code(const json::Value& v) {
    const auto* e = v.find("error"); return e && e->find("code") ? e->at("code").asString() : std::string();
}
std::string cmd(float move, bool attack = false, int type = 0, bool guard = false) {
    char buf[200];
    std::snprintf(buf, sizeof buf, "{\"moveDir\":%.9g,\"fastStep\":false,\"guard\":%s,\"slip\":false,\"duck\":false,"
                  "\"hasAttack\":%s,\"attack\":%d,\"special\":false}", move, guard ? "true" : "false", attack ? "true" : "false", type);
    return buf;
}
FighterCommand native(float move, bool attack = false, int type = 0, bool guard = false) {
    FighterCommand c; c.moveDir = move; c.hasAttack = attack; c.attack = static_cast<AttackType>(type); c.guard = guard; return c;
}
}  // namespace livetest

static void liveProtocol() {
    using namespace livetest;
    double now = 0.0;
    LiveOptions options; options.reattachTimeout = 30.0;
    LiveProtocol proto(options);
    Peer a{proto, 1, &now}, b{proto, 2, &now}, c{proto, 3, &now};

    // handshake rules
    auto r = a.one(R"({"id":1,"op":"create"})");
    LCHECK(!ok(r) && code(r) == "not_hello");
    // 2.4.0: protocols 1 and 2 are supported (2 adds rulesets); anything else is refused
    r = b.one(R"({"id":1,"op":"hello","protocol":3})");
    LCHECK(!ok(r) && code(r) == "protocol_mismatch");
    r = b.one(R"({"id":1,"op":"hello","protocol":0})");
    LCHECK(!ok(r) && code(r) == "protocol_mismatch");
    for (Peer* p : {&a, &b, &c}) LCHECK(ok(p->one(R"({"id":1,"op":"hello","protocol":1,"client":"test"})")));
    LCHECK(code(a.one("{not json")) == "bad_json");
    LCHECK(code(a.one(R"({"id":2,"op":"teleport"})")) == "unknown_op");

    // external side 0 vs server-side native Hard AI on side 1, explicit policy seeds
    r = a.one(R"({"id":3,"op":"create","fighter_a":2,"fighter_b":5,"controllers":["external","native:Hard"],"max_steps":100000})");
    LCHECK(ok(r));
    const std::string sid = r.at("session").asString();
    LCHECK(code(a.one(R"({"id":4,"op":"step","session":")" + sid + R"(","step":0,"actions":{"0":)" + cmd(0) + "}}")) == "not_reset");
    LCHECK(code(b.one(R"({"id":5,"op":"reset","session":")" + sid + R"(","seed":0})")) == "unauthorized");
    LCHECK(code(a.one(R"({"id":5,"op":"reset","session":")" + sid + R"(","seed":null})")) == "bad_request");
    r = a.one(R"({"id":6,"op":"reset","session":")" + sid + R"(","seed":0,"policy_seeds":[11,18446744073709551615]})");
    LCHECK(ok(r) && r.at("seeds").at("native").asInt() == FightEnv::nativeSeedFor(0));
    LCHECK(r.at("seeds").at("policies").items()[1].asUInt() == UINT64_C(18446744073709551615));

    // the same game played directly through FightEnv + NativeController must hash identically
    MatchConfig config; config.rounds = 3; config.seed = 1;
    FightEnv direct(2, 5, config);
    direct.reset(FightEnv::nativeSeedFor(0));
    NativeController nativeAI(5, Difficulty::Hard, false, FightEnv::nativeSeedFor(UINT64_C(18446744073709551615)));
    int steps = 0; bool sameAll = true; std::string lastHash;
    for (; steps < 3000; ++steps) {
        const float move = (steps / 40) % 3 == 0 ? 1.0f : (steps / 40) % 3 == 1 ? 0.0f : -1.0f;
        const bool attack = steps % 23 == 0; const int type = (steps / 23) % 8;
        const FighterCommand ext = native(move, attack, type, steps % 97 < 10);
        const FighterCommand ai = nativeAI.act(direct, 1);
        const StepResult d = direct.step(ext, ai, 1.0f / 60.0f);
        r = a.one(R"({"id":7,"op":"step","session":")" + sid + R"(","step":)" + std::to_string(steps) +
                  R"(,"actions":{"0":)" + cmd(move, attack, type, steps % 97 < 10) + "}}");
        if (!ok(r)) { sameAll = false; break; }
        const auto& t = r.at("transition");
        char hex[17]; std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(hashObservation(d.observation)));
        sameAll &= t.at("hash").asString() == hex && t.at("step").asInt() == steps + 1;
        lastHash = hex;
        if (d.done) { LCHECK(t.at("terminated").asBool() && t.at("category").asString() == "natural"); ++steps; break; }
    }
    LCHECK(sameAll);
    LCHECK(steps > 100);

    // the final step: a network retry returns the cached transition, anything else is rejected
    const std::string last = std::to_string(steps - 1);
    r = a.one(R"({"id":8,"op":"observe","session":")" + sid + "\"}");
    const std::string hashBefore = r.at("hash").asString();
    const long long stepBefore = r.at("step").asInt();
    if (r.at("category").asString() == "natural") {
        const float move = ((steps - 1) / 40) % 3 == 0 ? 1.0f : ((steps - 1) / 40) % 3 == 1 ? 0.0f : -1.0f;
        const bool attack = (steps - 1) % 23 == 0; const int type = ((steps - 1) / 23) % 8;
        r = a.one(R"({"id":9,"op":"step","session":")" + sid + R"(","step":)" + last + R"(,"actions":{"0":)" +
                  cmd(move, attack, type, (steps - 1) % 97 < 10) + "}}");
        LCHECK(ok(r) && r.at("replayed").asBool());
        LCHECK(code(a.one(R"({"id":10,"op":"step","session":")" + sid + R"(","step":)" + std::to_string(steps) +
                         R"(,"actions":{"0":)" + cmd(0) + "}}")) == "episode_over");
    }
    r = a.one(R"({"id":11,"op":"observe","session":")" + sid + "\"}");
    LCHECK(r.at("hash").asString() == hashBefore && r.at("step").asInt() == stepBefore);
    LCHECK(ok(a.one(R"({"id":12,"op":"close","session":")" + sid + "\"}")));

    // two clients, one side each
    r = a.one(R"({"id":20,"op":"create","controllers":["external","external"],"claim":[true,false],"names":["left","right"]})");
    const std::string s2 = r.at("session").asString();
    const std::string tok1 = r.at("side_tokens").items()[1].asString();
    LCHECK(code(b.one(R"({"id":21,"op":"attach","session":")" + s2 + R"(","token":"wrong"})")) == "unauthorized");
    LCHECK(ok(b.one(R"({"id":22,"op":"attach","session":")" + s2 + R"(","token":")" + tok1 + "\"}")));
    LCHECK(code(c.one(R"({"id":23,"op":"attach","session":")" + s2 + R"(","token":")" + tok1 + "\"}")) == "side_in_use");
    LCHECK(ok(a.one(R"({"id":24,"op":"reset","session":")" + s2 + R"(","seed":42})")));
    const std::string step0 = R"(","step":0,"actions":{)";
    LCHECK(code(b.one(R"({"id":25,"op":"step","session":")" + s2 + step0 + R"("0":)" + cmd(1) + "}}")) == "unauthorized");
    LCHECK(code(a.one(R"({"id":26,"op":"step","session":")" + s2 + step0 + R"("0":{"moveDir":2,"fastStep":false,"guard":false,"slip":false,"duck":false,"hasAttack":false,"attack":0,"special":false}}})")) == "invalid_action");
    LCHECK(code(a.one(R"({"id":26,"op":"step","session":")" + s2 + step0 + R"("0":{"moveDir":0,"fastStep":1,"guard":false,"slip":false,"duck":false,"hasAttack":false,"attack":0,"special":false}}})")) == "invalid_action");
    LCHECK(code(a.one(R"({"id":26,"op":"step","session":")" + s2 + step0 + R"("0":{"moveDir":0}}})")) == "invalid_action");
    LCHECK(a.send(R"({"id":27,"op":"step","session":")" + s2 + step0 + R"("0":)" + cmd(1) + "}}").empty());   // waits for side 1
    LCHECK(a.send(R"({"id":28,"op":"step","session":")" + s2 + step0 + R"("0":)" + cmd(1) + "}}").empty());   // duplicate: waits too
    LCHECK(code(a.one(R"({"id":29,"op":"step","session":")" + s2 + step0 + R"("0":)" + cmd(-1) + "}}")) == "conflict");
    r = a.one(R"({"id":30,"op":"observe","session":")" + s2 + "\"}");
    LCHECK(r.at("step").asInt() == 0);                                       // nothing advanced while waiting
    // side 1's client disconnects: the step stays pending, nothing is substituted
    std::vector<LiveOutgoing> sink;
    proto.connectionClosed(2, now, sink);
    now += 5.0; proto.tick(now, sink);
    LCHECK(a.one(R"({"id":31,"op":"observe","session":")" + s2 + "\"}").at("step").asInt() == 0);
    LCHECK(ok(c.one(R"({"id":32,"op":"attach","session":")" + s2 + R"(","token":")" + tok1 + "\"}")));
    auto done = c.send(R"({"id":33,"op":"step","session":")" + s2 + step0 + R"("1":)" + cmd(-1) + "}}");
    LCHECK(done.size() == 1 && ok(done[0]) && done[0].at("transition").at("step").asInt() == 1);
    int answeredA = 0;
    for (auto& o : c.outbox) if (o.conn == 1) ++answeredA;               // both of a's waiting requests answered
    LCHECK(answeredA == 2);
    LCHECK(code(a.one(R"({"id":34,"op":"step","session":")" + s2 + R"(","step":5,"actions":{"0":)" + cmd(0) + "}}")) == "future_step");
    LCHECK(ok(a.one(R"({"id":35,"op":"pause","session":")" + s2 + "\"}")));
    LCHECK(code(a.one(R"({"id":36,"op":"step","session":")" + s2 + R"(","step":1,"actions":{"0":)" + cmd(0) + "}}")) == "paused");
    LCHECK(ok(a.one(R"({"id":37,"op":"resume","session":")" + s2 + "\"}")));
    LCHECK(code(c.one(R"({"id":38,"op":"close","session":")" + s2 + "\"}")) == "unauthorized");

    // truncation, then the session fails when its controller never comes back
    r = a.one(R"({"id":40,"op":"create","controllers":["external","native:Easy"],"max_steps":3})");
    const std::string s3 = r.at("session").asString();
    LCHECK(ok(a.one(R"({"id":41,"op":"reset","session":")" + s3 + R"(","seed":7})")));
    for (int i = 0; i < 3; ++i) {
        r = a.one(R"({"id":42,"op":"step","session":")" + s3 + R"(","step":)" + std::to_string(i) + R"(,"actions":{"0":)" + cmd(0) + "}}");
        LCHECK(ok(r));
    }
    LCHECK(r.at("transition").at("truncated").asBool() && r.at("transition").at("category").asString() == "truncated");
    LCHECK(code(a.one(R"({"id":43,"op":"step","session":")" + s3 + R"(","step":3,"actions":{"0":)" + cmd(0) + "}}")) == "episode_over");
    LCHECK(code(a.one(R"({"id":44,"op":"step","session":")" + s3 + R"(","step":0,"actions":{"0":)" + cmd(0) + "}}")) == "episode_over");
    proto.connectionClosed(1, now, sink);
    now += 31.0; proto.tick(now, sink);
    LCHECK(code(c.one(R"({"id":45,"op":"observe","session":")" + s3 + "\"}")) == "unknown_session");
    LCHECK(!LiveServer::monotonicSeconds() == false);

    // a too long line is refused and the connection is closed
    std::vector<LiveOutgoing> big;
    proto.handle(3, std::string(kLiveMaxMessageBytes + 10, ' '), now, big);
    LCHECK(big.size() == 1 && big[0].close);

    // JSON details used by the protocol
    json::Value v;
    LCHECK(json::parse(R"({"a":18446744073709551615,"b":-0.0,"c":"\ud55c\u00e9"})", v));
    LCHECK(v.at("a").asUInt() == UINT64_C(18446744073709551615));
    LCHECK(!json::parse(R"({"a":1,"a":2})", v) && !json::parse("[1,]", v) && !json::parse("01", v) &&
          !json::parse("NaN", v) && !json::parse("\"\\ud800\"", v) && !json::parse("[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]", v));
    LCHECK(json::Value::number32(-0.0f).dump() == "-0.0" && json::Value::string("\xed\x95\x9c").dump() == "\"\\ud55c\"");
}

static void replayExitStatus() {
    {   // no --replay: the ordinary exit code passes through unchanged
        ReplayCompletion c;
        CHECK(c.exitCode(0) == 0);
        CHECK(c.exitCode(7) == 7);
    }
    {   // every step consumed, all hashes matched
        ReplayCompletion c; c.request(); c.started(); c.finished(100, 100, true);
        CHECK(c.exitCode(0) == static_cast<int>(ReplayExit::Verified));
        CHECK(c.exitCode(5) == 0);
    }
    {   // a mismatch stops the replay: 3, also if the window is closed afterwards
        ReplayCompletion c; c.request(); c.started(); c.finished(24, 100, false);
        CHECK(c.exitCode(0) == static_cast<int>(ReplayExit::Mismatch));
    }
    {   // trace could not be loaded
        ReplayCompletion c; c.request(); c.loadFailed();
        CHECK(c.exitCode(0) == static_cast<int>(ReplayExit::LoadFailed));
    }
    {   // replay requested but the window was closed / the replay left before the end
        ReplayCompletion c; c.request(); c.started();
        CHECK(!c.completed());
        CHECK(c.exitCode(0) == static_cast<int>(ReplayExit::Interrupted));
        ReplayCompletion notStarted; notStarted.request();   // closed during the start-up fade
        CHECK(notStarted.exitCode(0) == static_cast<int>(ReplayExit::Interrupted));
    }
    {   // a finished run that is restarted and then interrupted reports the new run
        ReplayCompletion c; c.request(); c.started(); c.finished(10, 10, true);
        CHECK(c.exitCode(0) == 0);
        c.started();
        CHECK(c.exitCode(0) == static_cast<int>(ReplayExit::Interrupted));
        c.finished(10, 10, true);
        CHECK(c.exitCode(0) == 0);
    }
    {   // all steps consumed is required for 0 even when no mismatch was seen
        ReplayCompletion c; c.request(); c.started(); c.finished(9, 10, true);
        CHECK(c.exitCode(0) != 0);
    }
    {   // end-to-end with the real TracePlayer: verified run and a corrupted hash
        FightEnv env(0, 1); env.reset(FightEnv::nativeSeedFor(5)); env.startRecording("status test");
        for (int i = 0; i < 300; ++i) {
            FighterCommand a, b; a.moveDir = 1.0f; b.moveDir = -1.0f;
            if (i % 30 == 0) { a.hasAttack = true; a.attack = AttackType::Jab; }
            env.step(a, b);
        }
        FightTrace trace = env.trace();
        ReplayCompletion ok; ok.request();
        TracePlayer good(trace); ok.started();
        while (!good.done()) good.stepOnce();
        ok.finished(good.stepIndex(), good.stepCount(), good.verified());
        CHECK(ok.exitCode(0) == 0);
        trace.steps[150].stateHash ^= 1;
        ReplayCompletion bad; bad.request();
        TracePlayer broken(trace); bad.started();
        while (!broken.done()) broken.stepOnce();
        bad.finished(broken.stepIndex(), broken.stepCount(), broken.verified());
        CHECK(bad.exitCode(0) == static_cast<int>(ReplayExit::Mismatch));
        ReplayCompletion early; early.request();
        TracePlayer partial(trace); early.started();
        for (int i = 0; i < 50; ++i) partial.stepOnce();   // left after 50 of 300 steps
        CHECK(early.exitCode(0) == static_cast<int>(ReplayExit::Interrupted));
    }
}

int main() {
    run("replay exit status: verified, mismatch, load failure, interruption", replayExitStatus);
    run("trace floats: edge round trip, invalid text, cross-library fixture", traceFloatSerialization);
    run("live protocol: handshake, sync steps, retries, ownership, consistency", liveProtocol);
    run("SDK trace, isolation, seed mapping and controller reset", sdkNative);
    run("opponent habits, half-life, passive reads and special chains", opponentHabits);
    run("adaptive scaling, deterministic commands and masher counters", adaptiveControllers);
    run("research observations, reset, terminal state and manual simulation", researchEnvironment);
    run("spectator precedence, restart and event statistics", spectatorAndStats);
    run("tournament brackets, validation and serialization", tournamentBrackets);
    run("corner advice priorities, habits and limits", cornerRules);
    run("all achievement conditions and boundaries", achievementConditions);
    run("content profile persistence and legacy loading", contentPersistence);
    run("attack data and polymorphic roster", dataAndRoster);
    run("statistics and zero-attempt accuracy", statistics);
    run("resource clamps, regen and exhaustion", resourceClampsAndExhaustion);
    run("stamina bands and body-part damage", staminaBandsAndBodyParts);
    run("movement, arena and no pass-through", movementAndGeometry);
    run("hit range, whiffs and once-per-attack", hitRangeAndOnce);
    run("guard, counters and guard-breaking grapples", guardAndCounters);
    run("slip, duck and perfect-dodge recovery", dodges);
    run("input buffer and special lifecycle", bufferingAndSpecials);
    run("named combos and hit chains", combos);
    run("knockdowns, invulnerability and grapples", knockdownsAndGrapples);
    run("round clock and judging", roundsAndJudging);
    run("AI movement, recovery and deterministic commands", aiCommands);
    run("match KO, events and full restart", matchKOAndRestart);
    run("three-round draw and decision", matchDecision);
    run("special statistics and untimed training", matchSpecialStatsAndTraining);
    run("TKO and submission finishes", matchTKOAndSubmission);
    run("versus commands, P2 hits and substep edges", versusCommands);
    run("five rounds, config clamps and restart bonuses", configurableRoundsAndRestart);
    run("mastery stamina regeneration", masteryRegeneration);
    run("simple controls mapping, facing and priority", simpleControlMappings);
    run("simple neutral punch chains and resets", simpleControlChains);
    run("scripted SIMPLE chains through real match events", scriptedChains);
    run("scripted human dodge, guard, counter, body parts and facing", scriptedRealPlay);
    run("recovery buffer: directions, late direction, latest press", recoveryBufferVerification);
    run("exact reflection, exchanged scripts and double KO", exactMirrorVerification);
    run("fight duration and history aggregates", durationVerification);
    run("championship generation, progress and persistence", championshipLadders);
    run("profile experience, mastery and records", profileExperienceAndRecords);
    run("load statuses, corrupt quarantine and fresh save", corruptSaveVerification);
    run("profile history, parsing and UTF-8 file persistence", profilePersistence);
    std::cout << "Checks: " << checks << ", failures: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}
