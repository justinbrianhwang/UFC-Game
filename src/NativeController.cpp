#include "NativeController.h"
#include "FighterFactory.h"
#include <cmath>
#include <stdexcept>

NativeController::NativeController(FightStyle style, Difficulty difficulty, bool adaptive, unsigned seed)
    : style_(style), difficulty_(difficulty), adaptive_(adaptive) { reset(seed); }
NativeController::NativeController(int index, Difficulty difficulty, bool adaptive, unsigned seed)
    : NativeController(FighterFactory::roster().at(index).style, difficulty, adaptive, seed) {}
void NativeController::reset(unsigned seed) {
    controller_ = std::make_unique<AIController>(style_, difficulty_, seed);
    controller_->setAdaptive(adaptive_);
    advanced_.reset();
    seed_ = seed;
}
FighterCommand NativeController::act(const FightEnv& env, int side, float dt) {
    if (side != 0 && side != 1) throw std::invalid_argument("side must be 0 or 1");
    if (env.match().isOver() || env.match().rounds().phase() != RoundManager::Phase::Fighting) return {};
    FighterCommand cmd = controller_->update(env.match().fighter(side), env.match().fighter(1 - side), dt);
    if (env.match().advancedRules()) {
        if (!advanced_) advanced_ = std::make_unique<AdvancedAI>(style_, difficulty_, seed_ * 2654435761u + 0x7f4a7c15u);
        const float distance = std::abs(env.match().fighter(0).getX() - env.match().fighter(1).getX());
        advanced_->decide(side, env.match().fighter(side), env.match().fighter(1 - side), env.match().advanced(),
                          distance, dt, cmd);
    }
    return cmd;
}
