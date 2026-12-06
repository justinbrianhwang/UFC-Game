#include "NativeController.h"
#include "FighterFactory.h"
#include <stdexcept>

NativeController::NativeController(FightStyle style, Difficulty difficulty, bool adaptive, unsigned seed)
    : style_(style), difficulty_(difficulty), adaptive_(adaptive) { reset(seed); }
NativeController::NativeController(int index, Difficulty difficulty, bool adaptive, unsigned seed)
    : NativeController(FighterFactory::roster().at(index).style, difficulty, adaptive, seed) {}
void NativeController::reset(unsigned seed) {
    controller_ = std::make_unique<AIController>(style_, difficulty_, seed);
    controller_->setAdaptive(adaptive_);
}
FighterCommand NativeController::act(const FightEnv& env, int side, float dt) {
    if (side != 0 && side != 1) throw std::invalid_argument("side must be 0 or 1");
    if (env.match().isOver() || env.match().rounds().phase() != RoundManager::Phase::Fighting) return {};
    return controller_->update(env.match().fighter(side), env.match().fighter(1 - side), dt);
}
