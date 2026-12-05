#pragma once
#include "Screen.h"

class HowToPlayScreen : public Screen {
public:
    using Screen::Screen;
    void update(float dt) override;
    void draw() override;

private:
    float time_ = 0.0f;
    int page_ = 0;    // 0 simple, 1 two players + gamepad, 2 pro, 3 combos & rules
};
