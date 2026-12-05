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
    screens_ = std::make_unique<ScreenManager>(*this);
}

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

// Scripted tour used to produce README screenshots and to smoke-test every screen.
void Game::runCaptureScript() {
    const float frame = 1.0f / 60.0f;
    captureClock_ += frame;
    stepTimer_ += frame;
    auto next = [this] { ++captureStep_; stepTimer_ = 0.0f; };
    ScreenId cur = screens_->current();
    bool idle = !screens_->isTransitioning();

    switch (captureStep_) {
        case 0: if (stepTimer_ > 2.5f && idle) { pendingShot_ = "01_main_menu"; next(); } break;
        case 1: screens_->change(ScreenId::HowToPlay); next(); break;
        case 2: if (cur == ScreenId::HowToPlay && idle && stepTimer_ > 1.0f) { pendingShot_ = "02_how_to_play"; next(); } break;
        case 3:
            session_.playerIndex = 0;
            session_.cpuIndex = 1;
            session_.difficulty = Difficulty::Hard;
            session_.training = false;
            screens_->change(ScreenId::FighterSelect);
            next();
            break;
        case 4: if (cur == ScreenId::FighterSelect && idle && stepTimer_ > 1.2f) { pendingShot_ = "03_fighter_select"; next(); } break;
        case 5: screens_->change(ScreenId::Loading); next(); break;
        case 6: if (cur == ScreenId::Loading && idle && stepTimer_ > 1.0f) { pendingShot_ = "04_loading"; next(); } break;
        default: {
            // battle: periodic shots, then the result screen
            static int shot = 0;
            static float battleTime = 0.0f;
            if (cur == ScreenId::Battle && idle) {
                battleTime += frame;
                if (battleTime > 1.5f * (shot + 1) && shot < 40) {
                    char name[32];
                    std::snprintf(name, sizeof(name), "05_battle_%02d", ++shot);
                    pendingShot_ = name;
                }
            }
            if (cur == ScreenId::Result && idle && stepTimer_ > 0.0f) {
                static float resultTime = 0.0f;
                resultTime += frame;
                if (resultTime > 1.5f && resultTime < 1.5f + frame * 1.5f) pendingShot_ = "06_result";
                if (resultTime > 2.0f) requestExit();
            }
            if (captureClock_ > 600.0f) requestExit();   // safety net
            break;
        }
    }
}
