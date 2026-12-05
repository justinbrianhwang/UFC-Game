#pragma once
#include "Screen.h"

// Championship mode hub: the road to the title (four bouts), the next fight, and the
// champion celebration once the title fight is won.
class ChampionshipScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void update(float dt) override;
    void draw() override;

private:
    void activate(int i);
    void drawBoutCard(int i, float x, float y, float w, float h);
    int buttonCount() const { return 3; }
    const char* buttonLabel(int i) const;

    float time_ = 0.0f;
    int selected_ = 0;
    bool confirmAbandon_ = false;
};
