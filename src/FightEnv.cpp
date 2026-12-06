#include "FightEnv.h"
#include "FighterFactory.h"
#include <cmath>
#include <stdexcept>

FightEnv::FightEnv(int fighterA, int fighterB, MatchConfig config)
    : fighterA_(fighterA), fighterB_(fighterB), config_(config) {
    config_.versus = true; config_.training = false; config_.spectate = false;
    reset(config.seed);
}
Observation FightEnv::reset(unsigned seed) {
    config_.seed = seed;
    match_ = std::make_unique<Match>(FighterFactory::create(fighterA_), FighterFactory::create(fighterB_), config_);
    return observe();
}
StepResult FightEnv::step(const FighterCommand& a, const FighterCommand& b, float dt) {
    if (!match_->isOver()) match_->update(dt, a, b);
    return {observe(), match_->drainEvents(), match_->isOver()};
}
Observation FightEnv::observe() const { return observe(*match_); }
Observation FightEnv::observe(const Match& match) {
    Observation out;
    for (int i = 0; i < 2; ++i) {
        const auto& f = match.fighter(i); auto& o = out.fighters[i];
        o.x = f.getX(); o.facing = f.getFacing(); o.health = f.getHealth(); o.stamina = f.getStamina();
        o.headDamage = f.getHeadDamage(); o.bodyDamage = f.getBodyDamage(); o.legDamage = f.getLegDamage();
        o.state = f.getState(); o.phase = f.attackPhase(); o.attack = f.currentAttack().type;
        o.phaseProgress = f.attackPhaseProgress(); o.specialCooldown = f.specialCooldownLeft();
        o.knockdowns = f.knockdownsSuffered();
    }
    out.distance = std::abs(out.fighters[0].x - out.fighters[1].x);
    out.round = match.rounds().round(); out.maxRounds = match.rounds().maxRounds();
    out.roundTimeLeft = match.rounds().timeLeft(); out.roundPhase = match.rounds().phase();
    out.over = match.isOver(); out.winner = match.result().winner; out.method = match.result().method;
    out.fightSeconds = match.fightSeconds(); return out;
}
BoutResult simulateBout(int fighterA, int fighterB, Difficulty difficultyA, Difficulty difficultyB,
                        unsigned seed, bool adaptive, int rounds, float maxSimSeconds) {
    if (!std::isfinite(maxSimSeconds) || maxSimSeconds < 0) throw std::invalid_argument("Invalid simulation cap");
    MatchConfig config; config.seed = seed; config.versus = true; config.rounds = rounds;
    Match match(FighterFactory::create(fighterA), FighterFactory::create(fighterB), config);
    // Matches the original balance_sim forward-order streams exactly.
    AIController a(match.fighter(0).profile().style, difficultyA, seed * 2u + 1u);
    const unsigned secondSeed = seed * 2u + 2u;
    AIController b(match.fighter(1).profile().style, difficultyB, secondSeed == 0 ? 2u : secondSeed);
    a.setAdaptive(adaptive); b.setAdaptive(adaptive);
    constexpr float dt = 1.0f / 60.0f;
    const double frames = std::floor(static_cast<double>(maxSimSeconds) * 60.0);
    for (double frame = 0; frame < frames && !match.isOver(); ++frame) {
        FighterCommand ca, cb;
        if (match.rounds().phase() == RoundManager::Phase::Fighting) {
            ca = a.update(match.fighter(0), match.fighter(1), dt);
            cb = b.update(match.fighter(1), match.fighter(0), dt);
        }
        match.update(dt, ca, cb); match.drainEvents();
    }
    return {match.result().winner, match.result().method, match.rounds().round(), match.fightSeconds(),
            {match.stats(0), match.stats(1)}, !match.isOver()};
}
