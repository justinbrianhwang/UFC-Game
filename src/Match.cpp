#include "Match.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace {
FightStyle cpuStyle(const std::unique_ptr<Fighter>& fighter) {
    if (!fighter) throw std::invalid_argument("Match requires two fighters");
    return fighter->profile().style;
}
std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}
}

Match::Match(std::unique_ptr<Fighter> player, std::unique_ptr<Fighter> cpu,
             Difficulty difficulty, bool trainingMode, unsigned seed)
    : Match(std::move(player), std::move(cpu),
            MatchConfig{difficulty, trainingMode, false, 3, seed, {0.0f, 0.0f}}) {}

Match::Match(std::unique_ptr<Fighter> p1, std::unique_ptr<Fighter> p2, const MatchConfig& config)
    : fighters_{std::move(p1), std::move(p2)}, rounds_(config.training, config.rounds),
      ai_(cpuStyle(fighters_[1]), config.difficulty, config.seed), config_(config),
      difficulty_(config.difficulty), training_(config.training),
      rng_(config.seed == 0 ? std::random_device{}() : config.seed) {
    if (!fighters_[0]) throw std::invalid_argument("Match requires two fighters");
    config_.rounds = rounds_.maxRounds();
    if (training_) config_.versus = false;
    restart();
}
float Match::rand01() { return std::uniform_real_distribution<float>(0, 1)(rng_); }
void Match::restart() {
    for (int i = 0; i < 2; ++i) {
        fighters_[i]->resetForMatch(i == 0 ? 760.0f : 1160.0f, i == 0 ? 1 : -1);
        fighters_[i]->setStaminaRegenBonus(config_.staminaRegenBonus[i]);
        stats_[i].reset(); combos_[i].reset();
    }
    rounds_.reset(); result_ = {}; endTimer_ = 0; roundKnockdowns_ = {0, 0}; events_.clear();
    if (!isVersus()) {
        ai_ = AIController(fighters_[1]->profile().style, difficulty_, rng_());
        ai_.setStationary(training_);
    }
    push({MatchEvent::Type::RoundStart, 0, "ROUND 1", 960, 400});
}
std::vector<MatchEvent> Match::drainEvents() {
    std::vector<MatchEvent> result;
    result.swap(events_); return result;
}
void Match::applyCommand(int i, const FighterCommand& cmd, float dt) {
    Fighter& f = *fighters_[i];
    f.guard(cmd.guard);
    f.move(cmd.moveDir, dt, cmd.fastStep);
    if (cmd.slip && f.dodge(DodgeKind::Slip)) combos_[i].registerInput(ComboKey::Slip);
    else if (cmd.duck) f.dodge(DodgeKind::Duck);
    if (cmd.special) f.useSpecial();
    else if (cmd.hasAttack) f.attack(cmd.attack);
}
void Match::processStartedAttacks(int i) {
    Fighter& f = *fighters_[i];
    if (f.popWhiffed()) {
        combos_[i].consumePendingBonus(); combos_[i].breakChain();
        push({MatchEvent::Type::Missed, i, "MISS", f.getX(), kFloorY - kFighterHeight,
              0, f.currentAttack().type, f.currentAttack().heavy});
    }
    while (!f.startedQueue_.empty()) {
        const bool firstSpecial = f.startedQueue_.front().firstSpecialStep;
        AttackData attack;
        bool special = false;
        f.popStartedAttack(attack, special);
        stats_[i].recordAttempt();
        if (ComboSystem::isComboKey(attack.type)) combos_[i].registerInput(ComboSystem::keyFor(attack.type));
        else combos_[i].consumePendingBonus();
        push({MatchEvent::Type::AttackStarted, i, "", f.getX(), kFloorY - kFighterHeight * .6f,
              0, attack.type, attack.heavy});
        if (special && firstSpecial) {
            stats_[i].recordSpecial();
            push({MatchEvent::Type::Special, i, f.profile().specialName, f.getX(), kFloorY - kFighterHeight - 40,
                  0, AttackType::Special, attack.heavy});
        }
    }
}
void Match::handleHit(int attacker, const HitReport& report) {
    if (!report.happened) return;
    const int defender = 1 - attacker;
    const auto& hit = report.result;
    MatchEvent event{MatchEvent::Type::Hit, attacker, "", report.x, report.y,
                     hit.hpDamage, report.attack.type, report.attack.heavy};
    switch (hit.outcome) {
    case HitOutcome::Miss: event.type = MatchEvent::Type::Missed; event.text = "MISS"; break;
    case HitOutcome::Dodged: event.type = MatchEvent::Type::Dodged; event.text = "DODGE"; break;
    case HitOutcome::PerfectDodge: event.type = MatchEvent::Type::PerfectDodge; event.text = "PERFECT DODGE"; break;
    case HitOutcome::Blocked:
        event.type = MatchEvent::Type::Blocked; event.text = "BLOCKED";
        stats_[attacker].recordBlockedDamage(hit.hpDamage);
        break;
    case HitOutcome::CounterHit: event.type = MatchEvent::Type::CounterHit; event.text = "COUNTER HIT"; break;
    case HitOutcome::Hit: break;
    }
    push(event);
    if (hit.outcome == HitOutcome::Hit || hit.outcome == HitOutcome::CounterHit) {
        stats_[attacker].recordLanded(report.attack.target, hit.hpDamage);
        combos_[defender].breakChain();
        const int chain = combos_[attacker].registerLandedHit();
        stats_[attacker].recordCombo(chain);
        if (chain >= 2) {
            event.type = MatchEvent::Type::Combo; event.text = std::to_string(chain) + " HIT COMBO"; push(event);
        }
        if (!report.comboName.empty()) {
            event.type = MatchEvent::Type::Combo; event.text = upper(report.comboName) + "!"; push(event);
        }
        if (hit.knockdown) {
            stats_[attacker].recordKnockdown(); ++roundKnockdowns_[defender];
            event.type = MatchEvent::Type::Knockdown; event.text = "KNOCKDOWN!"; push(event);
        }
    }
}
void Match::endFight(int winner, FinishMethod method) {
    if (result_.over || training_) return;
    result_.over = true; result_.winner = winner; result_.method = method;
    result_.endRound = rounds_.round(); result_.endTime = RoundManager::kRoundSeconds - rounds_.timeLeft();
    result_.score = rounds_.totalScore(); endTimer_ = 0;
    rounds_.finish();
    if (winner >= 0) {
        fighters_[winner]->setVictory();
        Fighter& loser = *fighters_[1 - winner];
        if (method == FinishMethod::KO) loser.knockOut();
        else {
            const int count = loser.knockdownsSuffered();
            loser.knockDown(3600); loser.knockdownCount_ = count;
        }
    } else {
        for (auto& f : fighters_) { f->interruptAttack(); f->guard(false); f->move(0, 0, false); }
    }
    MatchEvent::Type type = MatchEvent::Type::Decision;
    if (method == FinishMethod::KO) type = MatchEvent::Type::KO;
    if (method == FinishMethod::TKO) type = MatchEvent::Type::TKO;
    if (method == FinishMethod::Submission) type = MatchEvent::Type::Submission;
    const std::string label = upper(toString(method)) +
        (method == FinishMethod::KO || method == FinishMethod::TKO || method == FinishMethod::Submission ? "!" : "");
    push({type, winner, label, 960, 380});
    if (method != FinishMethod::Decision && method != FinishMethod::Draw) push({MatchEvent::Type::Bell, winner, "", 960, 400});
}
void Match::decideOnPoints() {
    const auto score = rounds_.totalScore();
    const int winner = score[0] == score[1] ? -1 : score[0] > score[1] ? 0 : 1;
    endFight(winner, winner < 0 ? FinishMethod::Draw : FinishMethod::Decision);
}
void Match::startRoundPositions() {
    fighters_[0]->resetPositionForRound(760, 1);
    fighters_[1]->resetPositionForRound(1160, -1);
    roundKnockdowns_ = {0, 0};
    for (int i = 0; i < 2; ++i) { stats_[i].resetRound(); combos_[i].reset(); }
}
void Match::update(float dt, const FighterCommand& playerCommand) {
    update(dt, playerCommand, FighterCommand{});
}
void Match::update(float dt, const FighterCommand& playerCommand, const FighterCommand& p2Command) {
    if (!std::isfinite(dt) || dt <= 0) return;
    // Substeps keep short active windows and push-box collisions reliable on slow frames.
    double remaining = dt;
    bool first = true;
    while (remaining > 0.0000001) {
        const float step = static_cast<float>(std::min(remaining, 1.0 / 120.0));
        remaining -= step;
        const bool fighting = rounds_.phase() == RoundManager::Phase::Fighting && !isOver();
        if (isOver()) endTimer_ += step;
        for (auto& combo : combos_) combo.update(step);
        if (fighting) {
            FighterCommand cmd = playerCommand;
            if (!first) { cmd.slip = cmd.duck = cmd.hasAttack = cmd.special = false; }
            applyCommand(0, cmd, step);
            if (isVersus()) {
                FighterCommand other = p2Command;
                if (!first) { other.slip = other.duck = other.hasAttack = other.special = false; }
                applyCommand(1, other, step);
            } else {
                applyCommand(1, ai_.update(*fighters_[1], *fighters_[0], step), step);
            }
        }
        first = false;
        for (auto& f : fighters_) f->update(step);
        processStartedAttacks(0); processStartedAttacks(1);
        HitReport hits[2];
        if (fighting) {
            hits[0] = combat_.resolve(*fighters_[0], *fighters_[1], combos_[0], rand01());
            handleHit(0, hits[0]);
            hits[1] = combat_.resolve(*fighters_[1], *fighters_[0], combos_[1], rand01());
            handleHit(1, hits[1]);
        }
        CombatSystem::separate(*fighters_[0], *fighters_[1]);
        CombatSystem::updateFacing(*fighters_[0], *fighters_[1]);
        if (training_) {
            Fighter& dummy = *fighters_[1];
            if (dummy.health_ < 10 || dummy.isKnockedOut()) {
                dummy.health_ = 100;
                if (dummy.isKnockedOut()) dummy.resetPositionForRound(dummy.getX(), dummy.getFacing());
            }
        } else if (!isOver()) {
            if (fighters_[0]->isKnockedOut() || fighters_[1]->isKnockedOut()) {
                if (fighters_[0]->isKnockedOut() && fighters_[1]->isKnockedOut()) endFight(-1, FinishMethod::Draw);
                else endFight(fighters_[0]->isKnockedOut() ? 1 : 0, FinishMethod::KO);
            } else if (hits[0].result.submission || hits[1].result.submission) endFight(hits[0].result.submission ? 0 : 1, FinishMethod::Submission);
            else {
                for (int i = 0; i < 2 && !isOver(); ++i)
                    if (roundKnockdowns_[i] >= 3 || fighters_[i]->knockdownsSuffered() >= 4) endFight(1 - i, FinishMethod::TKO);
            }
        }
        if (isOver()) continue;
        const auto transition = rounds_.update(step);
        if (transition == RoundManager::Event::FightStarted) {
            push({MatchEvent::Type::Fight, 0, "FIGHT!", 960, 400});
            push({MatchEvent::Type::Bell, 0, "", 960, 400});
        } else if (transition == RoundManager::Event::RoundTimeUp) {
            rounds_.scoreRound(stats_[0], stats_[1]);
            for (auto& f : fighters_) { f->interruptAttack(); f->guard(false); }
            push({MatchEvent::Type::RoundEnd, 0, "TIME!", 960, 400});
            push({MatchEvent::Type::Bell, 0, "", 960, 400});
            if (rounds_.isLastRound()) decideOnPoints();
        } else if (transition == RoundManager::Event::BreakOver) {
            for (auto& f : fighters_) f->recoverBetweenRounds();
            startRoundPositions(); rounds_.startNextRound();
            push({MatchEvent::Type::RoundStart, 0, "ROUND " + std::to_string(rounds_.round()), 960, 400});
        }
    }
}
