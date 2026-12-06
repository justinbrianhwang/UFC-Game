#pragma once
#include "Screen.h"
#include <string>

// Eight-man tournament hub: setup (enter with a fighter or spectate), the bracket, and the next bout
// (fight it, watch it, or let the headless simulator decide it).
class TournamentScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void update(float dt) override;
    void draw() override;

private:
    enum class View { Setup, SpectateLevel, Bracket };
    void activateSetup(int i);
    void activateBracket(int i);
    void startBout(bool watch);
    void simulateCurrent();
    void simulateUntilPlayer();
    int buttonCount() const;
    std::string buttonLabel(int i) const;

    void drawSetup();
    void drawBracket();
    void drawBoutCard(int bout, float x, float y, float w, float h);
    void drawFighterRow(int fighter, float x, float y, float w, float h, bool winner, bool loser);

    View view_ = View::Setup;
    float time_ = 0.0f;
    int selected_ = 0;
    int level_ = 2;               // spectate AI level (Hard)
    bool confirmAbandon_ = false;
    std::string lastResult_;      // "Gaethje def. Holloway  |  KO R2  (simulated)"
    float lastResultTimer_ = 0.0f;
};
