#pragma once
#include "Screen.h"
#include <memory>

// Owns the active screen and performs fade-out / fade-in transitions between screens.
class ScreenManager {
public:
    explicit ScreenManager(Game& game);
    ~ScreenManager();

    void change(ScreenId id);           // starts a fade-out; the switch happens at full black
    void update(float dt);
    void draw();                        // draws the screen + fade overlay
    bool isTransitioning() const { return fadeState_ != Fade::None; }
    ScreenId current() const { return currentId_; }

private:
    std::unique_ptr<Screen> create(ScreenId id);

    enum class Fade { None, Out, In };
    Game& game_;
    std::unique_ptr<Screen> current_;
    ScreenId next_ = ScreenId::MainMenu;
    ScreenId currentId_ = ScreenId::MainMenu;
    Fade fadeState_ = Fade::None;
    float fade_ = 0.0f;                 // 0 transparent .. 1 black
};
