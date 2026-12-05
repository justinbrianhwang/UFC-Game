#pragma once
#include "AnimationController.h"
#include "Screen.h"

class ResultScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void onExit() override;
    void update(float dt) override;
    void draw() override;

private:
    void activate(int i);
    float time_ = 0.0f;
    int selected_ = 0;
    bool rematch_ = false;
};
