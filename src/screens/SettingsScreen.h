#pragma once
#include "Screen.h"

// Control scheme (Simple / Pro), music, display mode and record reset. Changes are saved to the
// player profile immediately.
class SettingsScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void update(float dt) override;
    void draw() override;

private:
    void change(int item, int dir);   // dir = -1 / +1 for left/right, 0 for confirm
    void drawPreview(float x, float y, float w, float h);

    float time_ = 0.0f;
    int selected_ = 0;
    bool confirmReset_ = false;
    float resetDone_ = 0.0f;
};
