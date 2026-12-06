#include "ScreenManager.h"
#include "BattleScreen.h"
#include "ChampionshipScreen.h"
#include "FighterSelectScreen.h"
#include "Game.h"
#include "HowToPlayScreen.h"
#include "LoadingScreen.h"
#include "MainMenuScreen.h"
#include "RecordsScreen.h"
#include "ResultScreen.h"
#include "SettingsScreen.h"
#include "TournamentScreen.h"
#include "KeyBindingsScreen.h"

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
        case ScreenId::Championship: return std::make_unique<ChampionshipScreen>(game_);
        case ScreenId::Records: return std::make_unique<RecordsScreen>(game_);
        case ScreenId::Settings: return std::make_unique<SettingsScreen>(game_);
        case ScreenId::Tournament: return std::make_unique<TournamentScreen>(game_);
        case ScreenId::KeyBindings: return std::make_unique<KeyBindingsScreen>(game_);
    }
    return std::make_unique<MainMenuScreen>(game_);
}

void ScreenManager::change(ScreenId id) {
    if (isTransitioning()) return;
    next_ = id;
    fadeState_ = Fade::Out;
    game_.input().discardActions();
}

void ScreenManager::update(float dt) {
    if (isTransitioning()) game_.input().discardActions();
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
            return;   // also freeze input/simulation throughout fade-in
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
