#include "AIController.h"
#include "AttackData.h"
#include "CombatSystem.h"
#include "ComboSystem.h"
#include "DamageSystem.h"
#include "FighterFactory.h"
#include "FightStatistics.h"
#include "Match.h"
#include "RoundManager.h"
#include <cmath>
#include <exception>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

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

void run(const char* name, void (*test)()) {
    const int before = failures;
    try { test(); } catch (const std::exception& e) { ++failures; std::cerr << "  EXCEPTION: " << e.what() << '\n'; }
    std::cout << (failures == before ? "[PASS] " : "[FAIL] ") << name << '\n';
}
}
int main() {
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
    std::cout << "Checks: " << checks << ", failures: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}
