#include "Game.h"
#include "FighterFactory.h"
#include "Match.h"
#include "UI.h"
#include <algorithm>
#include <cstdio>

GameSession::GameSession() = default;
GameSession::~GameSession() = default;

Game::Game(GameOptions options) : options_(std::move(options)) {
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    InitWindow(1600, 900, "UFC: Octagon Championship");
    // Fit the window to ~85 % of the monitor while keeping 16:9.
    int mon = GetCurrentMonitor();
    int mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon);
    if (mw > 0 && mh > 0) {
        int w = std::min(1920, static_cast<int>(mw * 0.85f));
        int h = w * 9 / 16;
        if (h > mh * 0.85f) { h = static_cast<int>(mh * 0.85f); w = h * 16 / 9; }
        SetWindowSize(w, h);
        SetWindowPosition((mw - w) / 2, (mh - h) / 2);
    }
    SetWindowMinSize(960, 540);
    // Window / taskbar icon (the .exe icon itself comes from resources/app.rc)
    {
        std::string iconPath = std::string(GetApplicationDirectory()) + "assets/ui/icon.png";
        if (FileExists(iconPath.c_str())) {
            Image icon = LoadImage(iconPath.c_str());
            ImageFormat(&icon, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            SetWindowIcon(icon);
            UnloadImage(icon);
        }
    }
    SetExitKey(KEY_NULL);           // ESC is used for pause, not for quitting
    SetTargetFPS(60);

    InitAudioDevice();

    canvas_ = LoadRenderTexture(kVirtualWidth, kVirtualHeight);
    SetTextureFilter(canvas_.texture, TEXTURE_FILTER_BILINEAR);

    resources_ = std::make_unique<ResourceManager>();
    resources_->setIgnorePhotos(options_.noPhotos);
    audio_ = std::make_unique<AudioManager>();
    ui::init(*this);
    renderer_ = std::make_unique<FighterRenderer>(*resources_);
    art_ = std::make_unique<SceneArt>(*resources_);
    // Off-screen pre-rendering must happen before the first BeginDrawing().
    art_->pregenerate();
    renderer_->pregenerate(FighterFactory::roster());
    // Player profile (records, mastery, settings, championship run). Capture runs never touch
    // the real profile file.
    if (!options_.capture) {
        profilePath_ = PlayerProfile::defaultPath();
        profile_.load(profilePath_);
    } else {
        seedCaptureProfile();
    }
    applySettings();
    screens_ = std::make_unique<ScreenManager>(*this);
}

void Game::saveProfile() {
    if (options_.capture || profilePath_.empty()) return;
    if (!profile_.save(profilePath_)) TraceLog(LOG_WARNING, "PROFILE: could not save %s", profilePath_.c_str());
}

void Game::applySettings() { audio_->setMusicMuted(profile_.musicMuted); }

Game::~Game() {
    // Reverse order of construction: screens (may reference match/resources) first.
    screens_.reset();
    session_.match.reset();
    art_.reset();
    renderer_.reset();
    audio_.reset();
    resources_.reset();
    UnloadRenderTexture(canvas_);
    CloseAudioDevice();
    CloseWindow();
}

void Game::toggleFullscreen() {
    if (IsWindowFullscreen()) {
        ToggleFullscreen();
        SetWindowSize(1600, 900);
    } else {
        int mon = GetCurrentMonitor();
        SetWindowSize(GetMonitorWidth(mon), GetMonitorHeight(mon));
        ToggleFullscreen();
    }
}

void Game::run() {
    while (!WindowShouldClose() && !exitRequested_) {
        float dt = std::min(GetFrameTime(), 1.0f / 20.0f);   // clamp spikes (window drag etc.)
        if (options_.capture) {
            dt = 1.0f / 60.0f;                                // deterministic capture timing
            runCaptureScript();
            dt *= (screens_->current() == ScreenId::Battle) ? options_.speed : 1.0f;
        }
        time_ += dt;

        if (IsKeyPressed(KEY_F11) || (IsKeyDown(KEY_LEFT_ALT) && IsKeyPressed(KEY_ENTER)))
            toggleFullscreen();
        if (IsKeyPressed(KEY_F2)) audio_->setMasterMuted(!audio_->muted());

        input_.update();
        audio_->update();
        screens_->update(dt);

        // 1) draw the frame at 1920x1080
        BeginTextureMode(canvas_);
        ClearBackground(BLACK);
        screens_->draw();
        EndTextureMode();
        if (!pendingShot_.empty()) {
            saveCanvas(pendingShot_);
            pendingShot_.clear();
        }

        // 2) scale it into the (resizable) window with letterboxing
        BeginDrawing();
        ClearBackground(BLACK);
        float s = input_.scale();
        Vector2 o = input_.offset();
        Rectangle src{0, 0, (float)kVirtualWidth, -(float)kVirtualHeight};
        Rectangle dst{o.x, o.y, kVirtualWidth * s, kVirtualHeight * s};
        DrawTexturePro(canvas_.texture, src, dst, Vector2{0, 0}, 0.0f, WHITE);
        EndDrawing();
    }
}

void Game::saveCanvas(const std::string& name) {
    MakeDirectory(options_.captureDir.c_str());
    Image img = LoadImageFromTexture(canvas_.texture);
    ImageFlipVertical(&img);
    std::string path = options_.captureDir + "/" + name + ".png";
    ExportImage(img, path.c_str());
    UnloadImage(img);
    TraceLog(LOG_INFO, "CAPTURE: saved %s", path.c_str());
}

// Sample career so the records / championship screens have something to show in captures.
void Game::seedCaptureProfile() {
    struct F { int fighter, opponent, outcome; FinishMethod m; int round; Difficulty d; };
    const F fights[] = {
        {0, 5, 1, FinishMethod::KO, 2, Difficulty::Normal},   {0, 2, 1, FinishMethod::Decision, 3, Difficulty::Normal},
        {1, 3, -1, FinishMethod::Decision, 3, Difficulty::Hard}, {0, 6, 1, FinishMethod::TKO, 1, Difficulty::Hard},
        {3, 7, 1, FinishMethod::Submission, 2, Difficulty::Hard}, {0, 1, 1, FinishMethod::KO, 3, Difficulty::Hard},
        {4, 0, 0, FinishMethod::Draw, 3, Difficulty::Normal},  {0, 4, -1, FinishMethod::TKO, 2, Difficulty::Champion},
        {0, 3, 1, FinishMethod::Decision, 3, Difficulty::Hard}, {5, 1, 1, FinishMethod::KO, 1, Difficulty::Easy},
    };
    FightStatistics st;
    for (int i = 0; i < 24; ++i) st.recordAttempt();
    for (int i = 0; i < 15; ++i) st.recordLanded(Target::Head, 9.0f);
    st.recordKnockdown();
    for (int rep = 0; rep < 3; ++rep)
        for (const F& f : fights) {
            FightReport r;
            r.fighter = f.fighter; r.opponent = f.opponent; r.outcome = f.outcome; r.method = f.m;
            r.round = f.round; r.difficulty = f.d; r.stats = &st;
            profile_.recordFight(r);
        }
    profile_.recordTitle(0);
    profile_.recordVersusMatch();
    profile_.recordVersusMatch();
    profile_.championship = ChampionshipLadder(0, Difficulty::Hard, 2026u);
    profile_.championship.recordWin();
    profile_.championship.recordWin();
}

// Scripted tour used to produce README screenshots and to smoke-test every screen.
void Game::runCaptureScript() {
    const float frame = 1.0f / 60.0f;
    captureClock_ += frame;
    stepTimer_ += frame;
    auto next = [this] { ++captureStep_; stepTimer_ = 0.0f; };
    ScreenId cur = screens_->current();
    bool idle = !screens_->isTransitioning();
    auto shotOn = [&](ScreenId id, const char* name, float wait) {
        if (cur == id && idle && stepTimer_ > wait) { pendingShot_ = name; next(); }
    };
    static int shot = 0;
    static float battleTime = 0.0f;

    switch (captureStep_) {
        case 0: if (stepTimer_ > 2.5f && idle) { pendingShot_ = "01_main_menu"; next(); } break;
        case 1: screens_->change(ScreenId::HowToPlay); next(); break;
        case 2: shotOn(ScreenId::HowToPlay, "02_how_to_play", 1.0f); break;
        case 3: screens_->change(ScreenId::Settings); next(); break;
        case 4: shotOn(ScreenId::Settings, "03_settings", 1.0f); break;
        case 5: screens_->change(ScreenId::Records); next(); break;
        case 6: shotOn(ScreenId::Records, "04_records", 1.2f); break;
        case 7: session_.mode = GameMode::Championship; screens_->change(ScreenId::Championship); next(); break;
        case 8: shotOn(ScreenId::Championship, "05_championship", 1.5f); break;
        case 9:
            session_.mode = GameMode::VsCpu;
            session_.playerIndex = 0;
            session_.cpuIndex = 1;
            session_.difficulty = Difficulty::Hard;
            screens_->change(ScreenId::FighterSelect);
            next();
            break;
        case 10: shotOn(ScreenId::FighterSelect, "06_fighter_select", 1.2f); break;
        case 11: screens_->change(ScreenId::Loading); next(); break;
        case 12: shotOn(ScreenId::Loading, "07_loading", 1.0f); break;
        case 13:
            // single-player fight until the result screen
            if (cur == ScreenId::Battle && idle) {
                battleTime += frame;
                if (battleTime > 1.5f * (shot + 1) && shot < 40) {
                    char name[32];
                    std::snprintf(name, sizeof(name), "08_battle_%02d", ++shot);
                    pendingShot_ = name;
                }
            }
            if (cur == ScreenId::Result && idle) {
                static float resultTime = 0.0f;
                resultTime += frame;
                if (resultTime > 2.2f) { pendingShot_ = "09_result"; next(); }
            }
            break;
        case 14:
            session_.mode = GameMode::Versus;
            session_.playerIndex = 5;
            session_.cpuIndex = 3;
            screens_->change(ScreenId::Loading);
            shot = 0;
            battleTime = 0.0f;
            next();
            break;
        case 15:
            // A quick finish can beat the sixth screenshot. Do not wait on a battle that ended.
            if (cur == ScreenId::Result && idle) { requestExit(); break; }
            if (cur == ScreenId::Battle && idle) {
                battleTime += frame;
                if (battleTime > 2.0f * (shot + 1) && shot < 6) {
                    char name[32];
                    std::snprintf(name, sizeof(name), "10_versus_%02d", ++shot);
                    pendingShot_ = name;
                }
                if (shot >= 6) requestExit();
            }
            break;
        default: requestExit(); break;
    }
    if (captureClock_ > 900.0f) requestExit();   // safety net
}
