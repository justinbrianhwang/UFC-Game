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
#include "PlayerProfile.h"
#include "ReplayStatus.h"
#include "ReplayTrace.h"
#include <memory>
#include <string>

class LiveServer;

constexpr const char* kGameVersion = "2.3.0";

// Command-line options (see main.cpp).
struct GameOptions {
    bool capture = false;        // --capture <dir>: scripted tour that saves screenshots, then exits
    std::string captureDir = "screenshots";
    bool noPhotos = false;       // --no-photos: ignore assets/portraits (use generated portraits)
    bool demo = false;           // player side is AI-controlled (implied by --capture)
    float speed = 1.0f;          // simulation speed multiplier (capture runs faster)
    std::string replayPath;      // --replay <file.ufctrace>: watch a recorded SDK/benchmark match (UTF-8)
    bool replayExit = false;     // --replay-exit: quit when the replay has finished (automation)
    float replaySpeed = 1.0f;    // --replay-speed <x>: control steps per rendered 1/60 s
    // --live: host the local simulation server (docs/LIVE_SIMULATION.md) and show its active session
    bool live = false;
    std::string liveHost = "127.0.0.1";   // --live-host (loopback only)
    int livePort = 8765;                  // --live-port (0 = any free port, printed in the log)
    std::string liveTraceDir;             // --live-trace-dir: enables recording (UTF-8)
    bool liveExit = false;                // --live-exit: quit once a session existed and all are closed
};

// What kind of fight the player picked on the main menu.
enum class GameMode { VsCpu, Championship, Versus, Training, Tournament, Exhibition, Replay, Live };

// Choices carried between screens (select -> loading -> battle -> result).
struct GameSession {
    GameMode mode = GameMode::VsCpu;
    int playerIndex = 0;
    int cpuIndex = 1;                   // the computer opponent, or player 2 in versus mode
    Difficulty difficulty = Difficulty::Normal;
    bool training() const { return mode == GameMode::Training; }
    bool versus() const { return mode == GameMode::Versus; }
    bool championship() const { return mode == GameMode::Championship; }
    bool tournament() const { return mode == GameMode::Tournament; }
    bool exhibition() const { return mode == GameMode::Exhibition; }   // AI vs AI, watched
    bool replaying() const { return mode == GameMode::Replay && replay != nullptr; }
    // --replay: re-simulates a recorded trace through FightEnv (never touches the profile)
    std::unique_ptr<TracePlayer> replay;
    std::string replayError;            // why a requested replay could not be loaded
    // spectating = nobody human in the fight (exhibition, or an AI-vs-AI tournament bout)
    bool spectating = false;
    int tournamentBout = -1;            // bracket bout being fought / watched (tournament mode)
    std::unique_ptr<Match> match;       // created by LoadingScreen, kept for the result screen
    // post-match analysis, recorded by the battle screen from authoritative state and events
    struct Analysis {
        std::vector<std::array<float, 4>> trend;     // per fight second: health 0, stamina 0, health 1, stamina 1
        std::vector<std::string> keyEvents;          // "m:ss  TEXT" for knockdowns, takedowns, submissions, ...
    } analysis;
    GameSession();
    ~GameSession();
};

// Top-level object: owns the window, the managers and the main loop (RAII — the constructor
// opens the window/audio device, the destructor releases everything in reverse order).
class Game {
public:
    // custom_fighters/*.json next to the executable or in the working directory (validated; invalid files are skipped)
    void loadCustomFighters();
    explicit Game(GameOptions options = {});
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    void run();
    void requestExit() { exitRequested_ = true; }
    // Process exit code: the ordinary code, or the ReplayExit status when --replay was given.
    int exitCode() const { return replayStatus_.exitCode(exitCode_); }
    void setExitCode(int code) { exitCode_ = code; }
    ReplayCompletion& replayStatus() { return replayStatus_; }
    LiveServer* live() { return live_.get(); }   // --live only
    void toggleFullscreen();

    ResourceManager& resources() { return *resources_; }
    AudioManager& audio() { return *audio_; }
    InputManager& input() { return input_; }
    ScreenManager& screens() { return *screens_; }
    FighterRenderer& renderer() { return *renderer_; }
    SceneArt& art() { return *art_; }
    GameSession& session() { return session_; }
    PlayerProfile& profile() { return profile_; }
    const std::string& profilePath() const { return profilePath_; }
    void saveProfile();                  // writes the profile file (skipped in capture mode)
    void applySettings();                // pushes profile settings (music mute) to the managers
    float time() const { return time_; }
    const GameOptions& options() const { return options_; }
    // capture mode only: a hint for the screen being captured (e.g. "achievements")
    const std::string& captureTag() const { return captureTag_; }

private:
    void runCaptureScript();
    void seedCaptureProfile();
    void saveCanvas(const std::string& name);

    GameOptions options_;
    float captureClock_ = 0.0f;
    int captureStep_ = 0;
    float stepTimer_ = 0.0f;
    std::string pendingShot_;
    std::string captureTag_;
    int captureBout_ = -1;

    RenderTexture2D canvas_{};           // virtual 1920x1080 render target
    std::unique_ptr<ResourceManager> resources_;
    std::unique_ptr<AudioManager> audio_;
    std::unique_ptr<FighterRenderer> renderer_;
    std::unique_ptr<SceneArt> art_;
    InputManager input_;
    GameSession session_;
    PlayerProfile profile_;
    std::string profilePath_;
    std::unique_ptr<LiveServer> live_;         // outlives the screens that read it
    bool livePending_ = false;
    bool liveHadSession_ = false;
    std::unique_ptr<ScreenManager> screens_;   // destroyed first (declared last)
    bool exitRequested_ = false;
    int exitCode_ = 0;
    ReplayCompletion replayStatus_;
    bool replayPending_ = false;
    float time_ = 0.0f;
};
