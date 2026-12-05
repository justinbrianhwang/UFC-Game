#include "ScreenManager.h"
#include "BattleScreen.h"
#include "FighterSelectScreen.h"
#include "Game.h"
#include "HowToPlayScreen.h"
#include "LoadingScreen.h"
#include "MainMenuScreen.h"
#include "ResultScreen.h"

namespace {
constexpr float kFadeSpeed = 4.0f;   // 0.25 s each way
}

ScreenManager::ScreenManager(Game& game) : game_(game) {
    current_ = create(ScreenId::MainMenu);
    current_->onEnter();
    fadeState_ = Fade::In;
    fade_ = 1.0f;
}

ScreenManager::~ScreenManager() {
    if (current_) current_->onExit();
}

std::unique_ptr<Screen> ScreenManager::create(ScreenId id) {
    switch (id) {
        case ScreenId::MainMenu: return std::make_unique<MainMenuScreen>(game_);
        case ScreenId::HowToPlay: return std::make_unique<HowToPlayScreen>(game_);
        case ScreenId::FighterSelect: return std::make_unique<FighterSelectScreen>(game_);
        case ScreenId::Loading: return std::make_unique<LoadingScreen>(game_);
        case ScreenId::Battle: return std::make_unique<BattleScreen>(game_);
        case ScreenId::Result: return std::make_unique<ResultScreen>(game_);
    }
    return std::make_unique<MainMenuScreen>(game_);
}

void ScreenManager::change(ScreenId id) {
    if (fadeState_ == Fade::Out) return;   // ignore double requests
    next_ = id;
    fadeState_ = Fade::Out;
}

void ScreenManager::update(float dt) {
    switch (fadeState_) {
        case Fade::Out:
            fade_ += dt * kFadeSpeed;
            if (fade_ >= 1.0f) {
                fade_ = 1.0f;
                current_->onExit();
                current_ = create(next_);
                currentId_ = next_;
                current_->onEnter();
                fadeState_ = Fade::In;
            }
            return;   // freeze the old screen while fading out
        case Fade::In:
            fade_ -= dt * kFadeSpeed;
            if (fade_ <= 0.0f) {
                fade_ = 0.0f;
                fadeState_ = Fade::None;
            }
            break;
        case Fade::None: break;
    }
    current_->update(dt);
}

void ScreenManager::draw() {
    current_->draw();
    if (fade_ > 0.0f)
        DrawRectangle(0, 0, kVirtualWidth, kVirtualHeight,
                      Color{0, 0, 0, static_cast<unsigned char>(255 * fade_)});
}
