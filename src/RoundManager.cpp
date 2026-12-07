#include "RoundManager.h"
#include <algorithm>
#include <cmath>

RoundManager::RoundManager(bool untimed, int maxRounds)
    : untimed_(untimed), maxRounds_(std::clamp(maxRounds, 1, 5)) { reset(); }
void RoundManager::reset() {
    phase_ = Phase::Intro; round_ = 1; timeLeft_ = kRoundSeconds; phaseTime_ = 0; cards_.clear();
}
RoundManager::Event RoundManager::update(float dt) {
    if (!std::isfinite(dt) || dt <= 0 || phase_ == Phase::Finished) return Event::None;
    const float previous = phaseTime_;
    phaseTime_ += dt;
    if (phase_ == Phase::Intro && phaseTime_ >= kIntroSeconds - .00001f) {
        phase_ = Phase::Fighting; phaseTime_ = 0; return Event::FightStarted;
    }
    if (phase_ == Phase::Fighting && !untimed_) {
        timeLeft_ = std::max(0.0f, timeLeft_ - dt);
        if (timeLeft_ <= .00001f) {
            timeLeft_ = 0; phase_ = isLastRound() ? Phase::Finished : Phase::Break;
            phaseTime_ = 0; return Event::RoundTimeUp;
        }
    }
    if (phase_ == Phase::Break && previous < kBreakSeconds && phaseTime_ >= kBreakSeconds) return Event::BreakOver;
    return Event::None;
}
void RoundManager::startNextRound() {
    if (phase_ != Phase::Break || isLastRound()) return;
    ++round_; phase_ = Phase::Intro; phaseTime_ = 0; timeLeft_ = kRoundSeconds;
}
void RoundManager::finish() { phase_ = Phase::Finished; phaseTime_ = 0; }
float RoundManager::grapplingScore(const GrapplingStats& g) {
    const float control = std::min(30.0f, g.groundTopSeconds + g.clinchControlSeconds);
    return g.takedownsLanded * 6.0f + g.sweeps * 5.0f + g.reversals * 5.0f + g.advances * 3.0f +
           g.escapes * 2.0f + g.submissionAttempts * 3.0f + g.maxSubmissionProgress * 8.0f + control * 0.25f;
}
void RoundManager::scoreRound(const FightStatistics& a, const FightStatistics& b) { scoreRound(a, b, false); }
void RoundManager::scoreRound(const FightStatistics& a, const FightStatistics& b, bool advanced) {
    if (cards_.size() >= static_cast<std::size_t>(round_)) return;
    float scoreA = a.roundDamage() + a.roundLanded() * 2.0f + a.roundKnockdowns() * 25.0f;
    float scoreB = b.roundDamage() + b.roundLanded() * 2.0f + b.roundKnockdowns() * 25.0f;
    if (advanced) { scoreA += grapplingScore(a.roundGrappling()); scoreB += grapplingScore(b.roundGrappling()); }
    if (std::abs(scoreA - scoreB) < .001f) { cards_.push_back({10, 10}); return; }
    const bool aWins = scoreA > scoreB;
    const auto& winner = aWins ? a : b;
    const auto& loser = aWins ? b : a;
    const bool dominant = winner.roundKnockdowns() > loser.roundKnockdowns() ||
        (winner.roundLanded() >= loser.roundLanded() * 2 + 10 && winner.roundDamage() > loser.roundDamage());
    const int losingScore = dominant ? 8 : 9;
    cards_.push_back(aWins ? std::array<int, 2>{10, losingScore} : std::array<int, 2>{losingScore, 10});
}
std::array<int, 2> RoundManager::totalScore() const {
    std::array<int, 2> result{0, 0};
    for (const auto& card : cards_) { result[0] += card[0]; result[1] += card[1]; }
    return result;
}
float RoundManager::breakTimeLeft() const { return phase_ == Phase::Break ? std::max(0.0f, kBreakSeconds - phaseTime_) : 0; }
int RoundManager::displaySeconds() const { return static_cast<int>(std::ceil(std::clamp(timeLeft_ * 5, 0.0f, 300.0f))); }
