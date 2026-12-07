#pragma once
#include "Commentary.h"
#include <deque>
#include "AnimationController.h"
#include "Match.h"
#include "ReplayTrace.h"
#include "Screen.h"
#include "SimpleControls.h"
#include "raylib.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

class LiveServer;

// The fight itself: runs the Match, turns MatchEvents into sound / particles / shake / text,
// and draws the arena, fighters and broadcast-style HUD.
class BattleScreen : public Screen {
public:
    using Screen::Screen;
    void onEnter() override;
    void onExit() override;
    void update(float dt) override;
    void draw() override;

private:
    struct Popup { std::string text; Vector2 pos; float t; float life; Color color; float size; };
    struct Particle { Vector2 p, v; float life, max; Color color; float size; };
    struct Ring { Vector2 p; float t; float life; Color color; float radius; };
    struct Banner { std::string text; std::string sub; float t = 0; float life = 0; Color color{}; float size = 0; };

    void handleEvent(const MatchEvent& e);
    void spawnSparks(Vector2 at, int dir, Color c, int count, float power);
    void banner(const std::string& text, const std::string& sub, float life, Color c, float size);
    void notify(const std::string& text, Color c);
    void updateCamera(float dt);
    void updatePause();
    void resetPresentation();

    void drawWorld();
    void drawHUD();
    void drawFighterPanel(int i);
    void drawClock();
    void drawBodyMeter(int i, float x, float y);
    void drawBottomBar();
    void drawAdvancedHud();
    void drawBanner();
    void drawRoundBreak();
    void drawPause();

    Match* match_ = nullptr;
    struct KeyHint { std::string key; std::string action; };
    FighterCommand playerCommand(int side, float dt);
    float drawKeyStrip(const KeyHint* keys, int n, float x, float y, bool alignRight);   // returns end x
    std::string specialKey(int side) const;
    void drawAdaptiveReads();
    void drawCornerAdvice(float x, float y, float w, float a);
    void cycleSpeed();

    std::unique_ptr<AIController> demoAI_;   // --demo / --capture: AI plays the player side
    std::unique_ptr<AIController> demoAI2_;  // ... and player 2's side in versus
    std::array<SimpleControls, 2> simple_;
    // adaptive AI HUD
    std::string lastReadText_;
    float readFlash_ = 0.0f;
    // corner advice cached per break
    int adviceRound_ = -1;
    std::array<std::vector<std::string>, 2> advice_;
    // spectator playback speed (1x / 2x / 4x)
    float spectateSpeed_ = 1.0f;
    // --replay: playback of a recorded trace (TracePlayer); the simulation advances only in fixed
    // control steps, so rendering speed can never change the trajectory
    TracePlayer* replay_ = nullptr;
    double replayAcc_ = 0.0;
    float replayEndTimer_ = 0.0f;
    bool replayReported_ = false;
    void updateReplay(float dt, float playbackScale);
    void drawReplayHud();
    void updateEffects(float dt);            // particles, popups, banner, shake, camera (replay / live)
    // --live: draws the authoritative session of the in-process LiveServer. This screen never steps
    // it: only client requests advance the simulation, rendering only reads it.
    LiveServer* live_ = nullptr;
    std::string liveSession_;
    int liveEpisode_ = -1;
    long long liveStep_ = 0;
    void updateLive(float dt);
    void drawLiveHud();
    void drawLiveWaiting();
    bool externallyDriven() const { return replay_ != nullptr || live_ != nullptr; }
    std::array<AnimationController, 2> anim_;
    // ---- commentary (event-driven text; never touches the match)
    Commentary commentary_;
    std::deque<CommentaryLine> commentaryLines_;
    void drawCommentary();
    // ---- finishing highlight: re-simulation of the recorded update stream in a separate Match, shown only if
    // its final state hash equals the real match's (never re-runs a policy, never changes results or records)
    struct HighlightStep { float dt; FighterCommand a, b; };
    std::vector<HighlightStep> hlLog_;
    bool hlOverflow_ = false;
    std::unique_ptr<Match> hlMatch_;
    std::array<AnimationController, 2> hlAnim_;
    std::size_t hlIndex_ = 0, hlEnd_ = 0;
    int hlState_ = 0;                 // 0 not started, 1 playing, 2 finished / skipped / unavailable
    float hlClock_ = 0.0f;
    std::string hlTitle_;
    bool prepareHighlight();
    void updateHighlight(float dt);
    void drawHighlight();
    std::array<float, 2> hpGhost_{100, 100};
    std::array<std::string, 2> comboText_;
    std::array<float, 2> comboTimer_{0, 0};
    std::vector<Popup> popups_;
    std::vector<Particle> particles_;
    std::vector<Ring> rings_;
    Banner banner_;
    std::string notice_;
    Color noticeColor_{};
    float noticeTimer_ = 0.0f;

    float time_ = 0.0f;
    float shake_ = 0.0f;
    Vector2 shakeOffset_{0, 0};
    float timeScale_ = 1.0f;
    float slowmoTimer_ = 0.0f;
    float hitstop_ = 0.0f;
    Camera2D cam_{};
    float camX_ = kVirtualWidth * 0.5f;
    float camZoom_ = 1.0f;

    bool paused_ = false;
    int pauseSel_ = 0;
    bool leaving_ = false;
};
