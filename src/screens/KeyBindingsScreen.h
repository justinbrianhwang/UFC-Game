#pragma once
#include "InputManager.h"
#include "Screen.h"
#include <string>

// Rebind the SIMPLE-scheme keys for Solo, Player 1 and Player 2. Bindings are saved in the
// player profile; a key already used by another action of the same layout is swapped.
class KeyBindingsScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void update(float dt) override;
    void draw() override;

private:
    static constexpr int kRows = static_cast<int>(PadAction::Count);
    KeyLayout layoutOf(int col) const;
    void beginCapture();
    void assign(int key);
    void resetDefaults();
    std::string conflictNote(int col, int row) const;

    float time_ = 0.0f;
    int col_ = 0;          // 0 solo, 1 player 1, 2 player 2
    int row_ = 0;          // 0..kRows-1 actions, kRows = button row
    bool capturing_ = false;
    std::string message_;
    float messageTimer_ = 0.0f;
};
