#pragma once
#include "Screen.h"

// Three steps on one screen: pick your fighter -> pick the opponent -> pick the difficulty.
class FighterSelectScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void update(float dt) override;
    void draw() override;

private:
    enum class Step { Player, Opponent, Difficulty };
    void confirm();
    void back();
    void moveCursor(int delta);
    int selectable() const;
    void drawCorner(int rosterIndex, bool left, bool locked, float appear);
    void drawTaleOfTheTape(int a, int b);
    void drawCards();
    void drawDifficulty();

    Step step_ = Step::Player;
    int cursor_ = 0;
    int player_ = 0;
    int opponent_ = 1;
    int difficulty_ = 1;
    float time_ = 0.0f;
    float lockAnim_ = 0.0f;     // flash when a fighter is locked in
    float stepAnim_ = 0.0f;
};
