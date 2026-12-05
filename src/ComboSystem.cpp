#include "ComboSystem.h"
#include <algorithm>
#include <stdexcept>

ComboSystem::ComboSystem() = default;
const std::vector<ComboSystem::ComboDef>& ComboSystem::definitions() {
    static const std::vector<ComboDef> defs{
        {"One-Two", {ComboKey::J, ComboKey::K}, {"One-Two", 1.05f}},
        {"One-Two-Hook", {ComboKey::J, ComboKey::K, ComboKey::L}, {"One-Two-Hook", 1.2f}},
        {"Boxing Combination", {ComboKey::J, ComboKey::U, ComboKey::L, ComboKey::K}, {"Boxing Combination", 1.1f, .25f}},
        {"Cross-Hook-Cross", {ComboKey::K, ComboKey::L, ComboKey::K}, {"Cross-Hook-Cross", 1.2f}},
        {"One-Two-Low Kick", {ComboKey::J, ComboKey::K, ComboKey::N}, {"One-Two-Low Kick", 1, 0, 6}},
        {"Slip Counter", {ComboKey::Slip, ComboKey::K}, {"Slip Counter", 1, 0, 0, 1.35f}},
        {"Body-Uppercut", {ComboKey::H, ComboKey::U}, {"Body-Uppercut", 1.1f, 0, 0, 1, 10}}
    };
    return defs;
}
void ComboSystem::reset() {
    buffer_.clear(); clock_ = 0; lastHitTime_ = -100; chain_ = longest_ = 0; pending_ = {};
}
void ComboSystem::update(float dt) {
    clock_ += std::max(0.0f, dt);
    if (!buffer_.empty() && clock_ - buffer_.back().time > kInputWindow) buffer_.clear();
    if (clock_ - lastHitTime_ > kHitChainWindow) chain_ = 0;
}
ComboBonus ComboSystem::registerInput(ComboKey key) {
    if (!buffer_.empty() && clock_ - buffer_.back().time > kInputWindow) buffer_.clear();
    buffer_.push_back({key, clock_});
    while (buffer_.size() > 4) buffer_.pop_front();
    pending_ = {};
    std::size_t best = 0;
    for (const auto& def : definitions()) {
        if (def.keys.size() <= best || def.keys.size() > buffer_.size()) continue;
        const std::size_t offset = buffer_.size() - def.keys.size();
        bool match = true;
        for (std::size_t j = 0; j < def.keys.size(); ++j) {
            if (buffer_[offset + j].key != def.keys[j] ||
                (j > 0 && buffer_[offset + j].time - buffer_[offset + j - 1].time > kInputWindow)) match = false;
        }
        if (match) { best = def.keys.size(); pending_ = def.bonus; }
    }
    return pending_;
}
ComboBonus ComboSystem::consumePendingBonus() { const ComboBonus result = pending_; pending_ = {}; return result; }
int ComboSystem::registerLandedHit() {
    chain_ = clock_ - lastHitTime_ <= kHitChainWindow ? chain_ + 1 : 1;
    lastHitTime_ = clock_; longest_ = std::max(longest_, chain_); return chain_;
}
void ComboSystem::breakChain() { chain_ = 0; lastHitTime_ = -100; }
bool ComboSystem::isComboKey(AttackType t) { return t >= AttackType::Jab && t <= AttackType::HighKick; }
ComboKey ComboSystem::keyFor(AttackType t) {
    switch (t) {
    case AttackType::Jab: return ComboKey::J; case AttackType::Cross: return ComboKey::K;
    case AttackType::Hook: return ComboKey::L; case AttackType::Uppercut: return ComboKey::U;
    case AttackType::BodyPunch: return ComboKey::H; case AttackType::LowKick: return ComboKey::N;
    case AttackType::MiddleKick: return ComboKey::B; case AttackType::HighKick: return ComboKey::M;
    default: throw std::invalid_argument("Technique has no combo key");
    }
}
