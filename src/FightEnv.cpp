#include "FightEnv.h"
#include "CustomFighter.h"
#include "FighterFactory.h"
#include "ReplayTrace.h"
#include <algorithm>
#include "Version.h"
#include <cmath>
#include <stdexcept>

FightEnv::FightEnv(int fighterA, int fighterB, MatchConfig config)
    : fighterA_(fighterA), fighterB_(fighterB), config_(config) {
    config_.versus = true; config_.training = false; config_.spectate = false;
    reset(config.seed);
}
Observation FightEnv::reset(unsigned seed) {
    if (recording_ && seed == 0) throw std::invalid_argument("Recording requires a nonzero native seed");
    config_.seed = seed;
    match_ = std::make_unique<Match>(FighterFactory::create(fighterA_), FighterFactory::create(fighterB_), config_);
    if (recording_) {
        trace_->steps.clear();
        auto& h = trace_->header;
        h.engineVersion = kEngineVersion; h.buildId = buildId();
        h.fighterA = fighterA_; h.fighterB = fighterB_; h.rounds = match_->rounds().maxRounds();
        h.nativeSeed = seed; h.controlDt = 1.0f / 60.0f;
        h.ruleset = config_.ruleset;
        h.fighterDefs.clear();
        std::string defs;
        for (int side = 0; side < 2; ++side)
            if (const CustomFighterDef* d = custom_fighters::get(side == 0 ? fighterA_ : fighterB_))
                defs += (defs.empty() ? "" : ",") + std::string("\"") + std::to_string(side) + "\":" + d->canonical;
        if (!defs.empty()) h.fighterDefs = "{" + defs + "}";
        h.schemaVersion = config_.ruleset == Ruleset::Advanced ? 2 : 1;
    }
    return observe();
}
StepResult FightEnv::step(const FighterCommand& a, const FighterCommand& b, float dt) {
    if (recording_) {
        if (!std::isfinite(dt) || dt <= 0 || !std::isfinite(a.moveDir) || !std::isfinite(b.moveDir))
            throw std::invalid_argument("Invalid recorded step");
        if (!trace_->steps.empty() && dt != static_cast<float>(trace_->header.controlDt))
            throw std::invalid_argument("A trace requires a fixed control dt");
        trace_->header.controlDt = dt;
    }
    if (!match_->isOver()) match_->update(dt, a, b);
    if (recording_) {
        const Observation o = observe();
        trace_->steps.push_back({a, b, config_.ruleset == Ruleset::Advanced ? hashObservationV2(o, &match_->advanced())
                                                                            : hashObservation(o)});
    }
    return {observe(), match_->drainEvents(), match_->isOver()};
}
FightEnv::~FightEnv() = default;
FightEnv::FightEnv(FightEnv&&) noexcept = default;
FightEnv& FightEnv::operator=(FightEnv&&) noexcept = default;
std::uint32_t FightEnv::nativeSeedFor(std::uint64_t seed) {
    // SplitMix64 finalizer after one increment; zero maps to 0x6d2b79f5.
    seed += UINT64_C(0x9e3779b97f4a7c15);
    seed = (seed ^ (seed >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    seed = (seed ^ (seed >> 27)) * UINT64_C(0x94d049bb133111eb);
    const auto result = static_cast<std::uint32_t>(seed ^ (seed >> 31));
    return result ? result : UINT32_C(0x6d2b79f5);
}
void FightEnv::startRecording(std::string label, std::string metadataJson) {
    if (config_.seed == 0) throw std::invalid_argument("Reset with a nonzero native seed before recording");
    if (label.find_first_of("\r\n") != std::string::npos || metadataJson.find_first_of("\r\n") != std::string::npos)
        throw std::invalid_argument("Trace label and metadata must be single-line");
    trace_ = std::make_unique<FightTrace>();
    trace_->header.label = std::move(label); trace_->header.metadataJson = std::move(metadataJson);
    recording_ = true; reset(config_.seed);
}
void FightEnv::stopRecording() { recording_ = false; }
const FightTrace& FightEnv::trace() const {
    if (!trace_) throw std::logic_error("No trace: call startRecording first");
    return *trace_;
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
    out.fightSeconds = match.fightSeconds();
    if (match.advancedRules()) {
        const AdvancedState& s = match.advanced();
        auto& a = out.adv;
        a.ruleset = Ruleset::Advanced;
        a.position = s.position; a.clinchControl = s.clinchControl; a.ground = s.ground; a.top = s.top;
        a.submission = s.submission.kind; a.submissionAttacker = s.submission.attacker;
        a.submissionProgress = s.submission.progress;
        for (int i = 0; i < 2; ++i) {
            const Fighter& f = match.fighter(i);
            auto& af = a.fighters[i];
            af.stance = f.stance(); af.stanceSwitchProgress = f.stanceSwitchProgress();
            af.cageDistance = match.cageDistance(i); af.backToCage = match.backToCage(i);
            const auto& at = s.attempt[i];
            af.attempt = at.action;
            af.attemptProgress = at.active() && at.duration > 0 ? std::min(1.0f, at.elapsed / at.duration) : 0.0f;
            af.heldAction = s.progressAction[i]; af.heldProgress = std::min(1.0f, s.progress[i]);
            af.recovery = s.recovery[i];
        }
    }
    return out;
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
