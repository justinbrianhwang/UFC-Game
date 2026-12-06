#pragma once

class Game;

enum class ScreenId {
    MainMenu, HowToPlay, FighterSelect, Loading, Battle, Result, Championship, Records, Settings,
    Tournament, KeyBindings
};

// Common interface for every screen (abstraction + polymorphism): ScreenManager only ever
// talks to Screen*, never to a concrete screen type.
class Screen {
public:
    explicit Screen(Game& game) : game_(game) {}
    virtual ~Screen() = default;
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;

    virtual void onEnter() {}
    virtual void onExit() {}
    virtual void update(float dt) = 0;
    virtual void draw() = 0;            // draws in virtual 1920x1080 coordinates

protected:
    Game& game_;
};
