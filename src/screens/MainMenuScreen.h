#pragma once
#include "Screen.h"

class MainMenuScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void update(float dt) override;
    void draw() override;

private:
    void activate(int index);
    void drawProfileNotice();
    static bool& profileNoticeDismissed();
    int selected_ = 0;
    float time_ = 0.0f;
    float featureTimer_ = 0.0f;
    int featureA_ = 0, featureB_ = 1;
    float featureFade_ = 1.0f;
};
