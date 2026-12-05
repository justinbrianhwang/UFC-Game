#pragma once
#include "Screen.h"

// Fight-night poster while the match is created (FighterFactory -> Match).
class LoadingScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void update(float dt) override;
    void draw() override;

private:
    float time_ = 0.0f;
    int tip_ = 0;
};
