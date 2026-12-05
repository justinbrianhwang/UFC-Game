#pragma once
#include "AudioManager.h"
#include "FighterRenderer.h"
#include "InputManager.h"
#include "ResourceManager.h"
#include "ScreenManager.h"
#include "SceneArt.h"
#include "Types.h"
#include "raylib.h"
#include "Match.h"
#include <memory>
#include <string>

// Command-line options (see main.cpp).
struct GameOptions {
    bool capture = false;        // --capture <dir>: scripted tour that saves screenshots, then exits
    std::string captureDir = "screenshots";
    bool noPhotos = false;       // --no-photos: ignore assets/portraits (use generated portraits)
    bool demo = false;           // player side is AI-controlled (implied by --capture)
    float speed = 1.0f;          // simulation speed multiplier (capture runs faster)
};

// Choices carried between screens (select -> loading -> battle -> result).
struct GameSession {
    int playerIndex = 0;
    int cpuIndex = 1;
    Difficulty difficulty = Difficulty::Normal;
    bool training = false;
    std::unique_ptr<Match> match;       // created by LoadingScreen, kept for the result screen
    GameSession();
    ~GameSession();
};

// Top-level object: owns the window, the managers and the main loop (RAII — the constructor
// opens the window/audio device, the destructor releases everything in reverse order).
class Game {
public:
    explicit Game(GameOptions options = {});
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    void run();
    void requestExit() { exitRequested_ = true; }

    ResourceManager& resources() { return *resources_; }
    AudioManager& audio() { return *audio_; }
    InputManager& input() { return input_; }
    ScreenManager& screens() { return *screens_; }
    FighterRenderer& renderer() { return *renderer_; }
    SceneArt& art() { return *art_; }
    GameSession& session() { return session_; }
    float time() const { return time_; }
    const GameOptions& options() const { return options_; }

private:
    void toggleFullscreen();
    void runCaptureScript();
    void saveCanvas(const std::string& name);

    GameOptions options_;
    float captureClock_ = 0.0f;
    int captureStep_ = 0;
    float stepTimer_ = 0.0f;
    std::string pendingShot_;

    RenderTexture2D canvas_{};           // virtual 1920x1080 render target
    std::unique_ptr<ResourceManager> resources_;
    std::unique_ptr<AudioManager> audio_;
    std::unique_ptr<FighterRenderer> renderer_;
    std::unique_ptr<SceneArt> art_;
    InputManager input_;
    GameSession session_;
    std::unique_ptr<ScreenManager> screens_;   // destroyed first (declared last)
    bool exitRequested_ = false;
    float time_ = 0.0f;
};
