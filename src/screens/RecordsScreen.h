#pragma once
#include "Screen.h"

// Career record, per-fighter mastery and the recent fight history from the PlayerProfile.
class RecordsScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void update(float dt) override;
    void draw() override;

private:
    void drawCareer(float x, float y, float w, float h);
    void drawHistory(float x, float y, float w, float h);
    void drawMastery(float x, float y, float w, float h);
    void drawAchievements(float x, float y, float w, float h);
    int page_ = 0;        // 0 career, 1 achievements

    float time_ = 0.0f;
    int cursor_ = 0;      // highlighted fighter card
};
