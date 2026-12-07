#pragma once
#include "AnimationController.h"
#include "PlayerProfile.h"
#include "Screen.h"
#include <string>
#include <vector>

// After the fight: winner, method, statistics, mastery XP gained and (championship) progress.
// The fight is written to the player profile once, when the screen is entered.
class ResultScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void onExit() override;
    void update(float dt) override;
    void draw() override;

private:
    void recordFight();
    const class Match* shownMatch() const;
    void activate(int i);
    void drawProgressStrip(float x, float y, float w);
    void drawAnalysis(const Match& m);
    bool analysis_ = false;
    const char* buttonLabel(int i) const;

    float time_ = 0.0f;
    int selected_ = 0;
    bool rematch_ = false;
    bool recorded_ = false;
    bool showXp_ = false;
    ProgressGain gain_;
    int xpBefore_ = 0;
    int xpAfter_ = 0;
    int fighter_ = 0;
    std::string champMessage_;    // championship status line
    bool becameChampion_ = false;
    std::vector<std::string> newAchievements_;   // unlocked by this fight (toast)
    void drawAchievementToasts();
};
