#include "Game.h"
#include "LiveServer.h"
#include "CustomFighter.h"
#include "FighterFactory.h"
#include "Match.h"
#include "UI.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <set>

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
    loadCustomFighters();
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
    input_.setBindings(&profile_.keyBindings);
    applySettings();
    screens_ = std::make_unique<ScreenManager>(*this);

    // --replay: watch a recorded externally controlled match (Python SDK / ufc-eval traces)
    if (!options_.replayPath.empty()) {
        replayStatus_.request();
        FightTrace trace;
        std::string error;
        if (FightTrace::load(options_.replayPath, trace, &error)) {
            TraceLog(LOG_INFO, "REPLAY: loaded %d steps (%s vs %s, seed %u)", (int)trace.steps.size(),
                     FighterFactory::roster()[trace.header.fighterA].id.c_str(),
                     FighterFactory::roster()[trace.header.fighterB].id.c_str(), trace.header.nativeSeed);
            session_.mode = GameMode::Replay;
            session_.playerIndex = trace.header.fighterA;
            session_.cpuIndex = trace.header.fighterB;
            session_.replay = std::make_unique<TracePlayer>(std::move(trace));
            replayPending_ = true;   // switched to the battle screen once the start-up fade is over
        } else {
            session_.replayError = "REPLAY FAILED: " + error;
            TraceLog(LOG_ERROR, "REPLAY: %s", error.c_str());
            replayStatus_.loadFailed();
            if (options_.replayExit) exitRequested_ = true;
        }
    }
    // --live: host the local simulation server in this process and show its active session
    if (options_.live) {
        try {
            LiveOptions liveOptions;
            liveOptions.traceDir = options_.liveTraceDir;
            live_ = std::make_unique<LiveServer>(options_.liveHost, options_.livePort, liveOptions);
            TraceLog(LOG_INFO, "LIVE: listening on %s:%d (protocol %d)", live_->host().c_str(), live_->port(),
                     kLiveProtocolVersion);
            session_.mode = GameMode::Live;
            livePending_ = true;   // switched to the battle screen once the start-up fade is over
        } catch (const std::exception& e) {
            TraceLog(LOG_ERROR, "LIVE: %s", e.what());
            exitCode_ = 2;
            exitRequested_ = true;
        }
    }
}

void Game::saveProfile() {
    if (options_.capture || profilePath_.empty()) return;
    if (!profile_.save(profilePath_)) TraceLog(LOG_WARNING, "PROFILE: could not save %s", profilePath_.c_str());
}

void Game::applySettings() { audio_->setMusicMuted(profile_.musicMuted); }

Game::~Game() {
    // Reverse order of construction: screens (may reference match/resources/live server) first.
    screens_.reset();
    if (live_) live_->close();   // disconnects clients, saves traces of recorded open sessions
    live_.reset();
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
        if (replayPending_ && !screens_->isTransitioning()) {
            replayPending_ = false;
            screens_->change(ScreenId::Battle);
        }
        if (live_) {
            // one bounded, non-blocking server iteration per frame; only client requests step sessions
            live_->poll(0);
            const bool any = live_->protocol().viewSession() != nullptr;
            liveHadSession_ |= any;
            if (options_.liveExit && liveHadSession_ && !any) exitRequested_ = true;
            if (livePending_ && !screens_->isTransitioning()) {
                livePending_ = false;
                screens_->change(ScreenId::Battle);
            }
        }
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

// captureDir is UTF-8 (see main.cpp); raylib's file functions use the ANSI code page on Windows,
// so the PNG is encoded in memory and written through std::filesystem.
void Game::saveCanvas(const std::string& name) {
    Image img = LoadImageFromTexture(canvas_.texture);
    ImageFlipVertical(&img);
    int size = 0;
    unsigned char* png = ExportImageToMemory(img, ".png", &size);
    UnloadImage(img);
    bool ok = false;
    const std::filesystem::path dir = std::filesystem::u8path(options_.captureDir);
    const std::filesystem::path path = dir / std::filesystem::u8path(name + ".png");
    if (png && size > 0) {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(png), size);
        ok = static_cast<bool>(out);
    }
    if (png) MemFree(png);
    TraceLog(ok ? LOG_INFO : LOG_WARNING, "CAPTURE: %s %s", ok ? "saved" : "could not save", (name + ".png").c_str());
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
    // achievements from the sample fights
    for (const F& f : fights) {
        FightReport r;
        r.fighter = f.fighter; r.opponent = f.opponent; r.outcome = f.outcome; r.method = f.m;
        r.round = f.round; r.difficulty = f.d; r.stats = &st;
        AchievementContext ctx;
        ctx.report = &r;
        ctx.own = &st;
        ctx.opponent = &st;
        ctx.adaptiveOpponent = true;
        profile_.evaluateAchievements(ctx);
    }
    // a tournament in progress: quarter-finals decided
    profile_.tournament = Tournament(0, Difficulty::Hard, 2026u);
    for (int b = 0; b < 4; ++b) {
        const TournamentMatch& m = profile_.tournament.bouts()[b];
        int winner = m.a == 0 || m.b == 0 ? 0 : (b % 2 ? m.b : m.a);
        profile_.tournament.record(b, winner, b % 2 ? FinishMethod::KO : FinishMethod::Decision, b % 3 + 1, b != 0);
    }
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
    auto go = [&](ScreenId id, const char* tag = "") {
        if (!idle) return;   // ScreenManager ignores changes during a fade
        captureTag_ = tag;
        screens_->change(id);
        next();
    };
    static int shot = 0;
    static float battleTime = 0.0f;
    auto battleShots = [&](const char* prefix, float every, int maxShots) {
        if (cur == ScreenId::Battle && idle) {
            battleTime += frame;
            if (battleTime > every * (shot + 1) && shot < maxShots) {
                char name[40];
                std::snprintf(name, sizeof(name), "%s_%02d", prefix, ++shot);
                pendingShot_ = name;
            }
        }
    };
    auto startFight = [&](GameMode mode, int a, int b, bool spectate) {
        session_.mode = mode;
        session_.playerIndex = a;
        session_.cpuIndex = b;
        session_.difficulty = Difficulty::Hard;
        session_.spectating = spectate;
        session_.tournamentBout = -1;
        shot = 0;
        battleTime = 0.0f;
        go(ScreenId::Loading);
    };

    switch (captureStep_) {
        case 0: if (stepTimer_ > 2.5f && idle) { pendingShot_ = "01_main_menu"; next(); } break;
        case 1: go(ScreenId::HowToPlay); break;
        case 2: shotOn(ScreenId::HowToPlay, "02_how_to_play", 1.0f); break;
        case 3: go(ScreenId::Settings); break;
        case 4: shotOn(ScreenId::Settings, "03_settings", 1.0f); break;
        case 5: go(ScreenId::Records); break;
        case 6: shotOn(ScreenId::Records, "04_records", 1.2f); break;
        case 7: go(ScreenId::Records, "achievements"); break;
        case 8: shotOn(ScreenId::Records, "04b_achievements", 1.2f); break;
        case 9: session_.mode = GameMode::Championship; go(ScreenId::Championship); break;
        case 10: shotOn(ScreenId::Championship, "05_championship", 1.5f); break;
        case 11: session_.mode = GameMode::Tournament; go(ScreenId::Tournament); break;
        case 12: shotOn(ScreenId::Tournament, "05b_tournament", 1.5f); break;
        case 13: go(ScreenId::KeyBindings); break;
        case 14: shotOn(ScreenId::KeyBindings, "05c_key_bindings", 1.0f); break;
        case 15:
            session_.mode = GameMode::VsCpu;
            session_.playerIndex = 0;
            session_.cpuIndex = 1;
            session_.difficulty = Difficulty::Hard;
            go(ScreenId::FighterSelect);
            break;
        case 16: shotOn(ScreenId::FighterSelect, "06_fighter_select", 1.2f); break;
        case 17: startFight(GameMode::VsCpu, 0, 1, false); break;
        case 18: shotOn(ScreenId::Loading, "07_loading", 1.0f); break;
        case 19: {
            static bool adviceShot = false;
            const Match* m = session_.match.get();
            if (!adviceShot && m && cur == ScreenId::Battle && m->rounds().phase() == RoundManager::Phase::Break &&
                m->rounds().phaseTime() > 2.2f) {
                adviceShot = true;
                pendingShot_ = "13_corner_advice";
                break;
            }
            battleShots("08_battle", 1.5f, 40);
            if (cur == ScreenId::Result && idle && stepTimer_ > 2.6f) { pendingShot_ = "09_result"; next(); }
            break;
        }
        case 20: startFight(GameMode::Versus, 5, 3, false); break;
        case 21:
            battleShots("10_versus", 2.0f, 6);
            if (stepTimer_ > 2.0f && (shot >= 6 || cur == ScreenId::Result)) next();
            break;
        case 22: startFight(GameMode::Exhibition, 4, 7, true); break;
        case 23:
            battleShots("11_exhibition", 2.0f, 4);
            if (stepTimer_ > 2.0f && (shot >= 4 || cur == ScreenId::Result)) next();
            break;
        case 24:
            if (!idle) break;
            captureTag_ = "masher";
            session_.mode = GameMode::VsCpu;
            session_.playerIndex = 2;
            session_.cpuIndex = 3;
            session_.difficulty = Difficulty::Easy;
            session_.spectating = false;
            screens_->change(ScreenId::Loading);
            next();
            break;
        case 25:
        case 26: {
            // 25: adaptive read visible, 26: corner advice during the first break
            const Match* m = session_.match.get();
            if (cur != ScreenId::Battle || !idle || !m) {
                if (cur == ScreenId::Result || stepTimer_ > 240.0f) requestExit();
                break;
            }
            const AIController* ai = m->ai(1);
            if (captureStep_ == 25 && ai && !ai->activeReads().empty() && stepTimer_ > 4.0f) {
                pendingShot_ = "12_cpu_reads";
                next();
            } else if (captureStep_ == 26) {
                next();   // corner advice is captured in the first fight (step 19)
            }
            break;
        }
        case 27: {
            // tournament flow end to end: watch the current bout, then check the bracket advanced
            if (!idle) break;
            captureTag_.clear();
            Tournament& t = profile_.tournament;
            int cb = t.currentBout();
            if (cb < 0) { requestExit(); break; }
            const TournamentMatch& m = t.bouts()[cb];
            session_.mode = GameMode::Tournament;
            session_.tournamentBout = cb;
            session_.playerIndex = m.a;
            session_.cpuIndex = m.b;
            session_.difficulty = t.difficulty();
            session_.spectating = true;
            captureBout_ = cb;
            screens_->change(ScreenId::Loading);
            next();
            break;
        }
        case 28:
            if (cur == ScreenId::Result && idle && stepTimer_ > 2.0f) {
                pendingShot_ = "14_tournament_result";
                next();
            }
            if (stepTimer_ > 400.0f) requestExit();
            break;
        case 29: session_.mode = GameMode::Tournament; go(ScreenId::Tournament); break;
        case 30:
            if (cur == ScreenId::Tournament && idle && stepTimer_ > 1.2f) {
                pendingShot_ = "15_tournament_after";
                TraceLog(LOG_INFO, "CAPTURE: tournament bout %d recorded=%d, current bout now %d", captureBout_,
                         profile_.tournament.bouts()[captureBout_].played ? 1 : 0, profile_.tournament.currentBout());
                next();
            }
            break;
        // ---- advanced rules: an exhibition between two grapplers (every new position, highlight, analysis)
        case 31: profile_.ruleset = Ruleset::Advanced; startFight(GameMode::Exhibition, 6, 7, true); break;
        case 32: {
            static std::set<std::string> seen;
            static float overFor = 0.0f;
            const Match* m = session_.match.get();
            if (m && cur == ScreenId::Battle && idle && !m->isOver()) {
                const AdvancedState& a = m->advanced();
                std::string key = toString(a.position);
                if (a.position == CombatPosition::Ground) key += std::string("_") + toString(a.ground);
                if (a.submission.active()) key += std::string("_") + toString(a.submission.kind);
                if (!seen.count(key) && seen.size() < 12) {
                    seen.insert(key);
                    static char name[64];
                    std::snprintf(name, sizeof(name), "16_advanced_%s", key.c_str());
                    pendingShot_ = name;
                }
            }
            if (m && m->isOver() && cur == ScreenId::Battle) {
                overFor += frame * options_.speed;
                if (overFor > 2.9f && overFor - frame * options_.speed <= 2.9f) pendingShot_ = "17_advanced_finish_or_highlight";
            }
            if (cur == ScreenId::Result && idle && stepTimer_ > 2.0f) {
                TraceLog(LOG_INFO, "CAPTURE: advanced exhibition over for %.2f s on the battle screen", overFor);
                pendingShot_ = "18_advanced_result"; next();
            }
            if (stepTimer_ > 600.0f) next();
            break;
        }
        case 33: captureTag_ = "analysis"; next(); break;
        case 34: if (stepTimer_ > 1.0f) { pendingShot_ = "19_advanced_analysis"; next(); } break;
        // ---- advanced rules, local versus: both players' inputs through the real control translation
        case 35:
            if (!idle) break;
            captureTag_ = "pads";
            session_.mode = GameMode::Versus;
            session_.playerIndex = 7;
            session_.cpuIndex = 4;
            session_.spectating = false;
            shot = 0; battleTime = 0.0f;
            screens_->change(ScreenId::Loading);
            next();
            break;
        case 36: {
            static std::set<std::string> seen;
            const Match* m = session_.match.get();
            if (m && cur == ScreenId::Battle && idle && !m->isOver() && seen.size() < 8) {
                const AdvancedState& a = m->advanced();
                std::string key = toString(a.position);
                if (a.position == CombatPosition::Ground) key += std::string("_") + toString(a.ground);
                if (a.submission.active()) key += "_submission";
                if (!seen.count(key)) { seen.insert(key); pendingShot_ = "20_versus_pads_" + key; }
            }
            battleShots("21_versus_pads", 9.0f, 3);
            static float over36 = 0.0f;
            if (m && m->isOver() && cur == ScreenId::Battle) {
                over36 += frame * options_.speed;
                if (over36 > 3.5f && over36 - frame * options_.speed <= 3.5f) pendingShot_ = "24_finish_replay";
                if (over36 > 4.0f && over36 - frame * options_.speed <= 4.0f) captureTag_ = "skip_replay";   // scripted skip
            }
            if (stepTimer_ > 3.0f && ((cur == ScreenId::Battle && stepTimer_ > 60.0f) || cur == ScreenId::Result) && idle) next();
            break;
        }
        // ---- custom fictional fighters (custom_fighters/*.json) in an advanced exhibition
        case 37:
            if (!idle || stepTimer_ < 1.0f) break;
            captureTag_.clear();
            if (FighterFactory::count() < 10) { TraceLog(LOG_WARNING, "CAPTURE: fewer than two custom fighters loaded"); captureStep_ = 40; break; }
            session_.mode = GameMode::Exhibition;
            session_.playerIndex = FighterFactory::count() - 2;
            go(ScreenId::FighterSelect);   // go() advances the step
            break;
        case 38: shotOn(ScreenId::FighterSelect, "22_select_custom", 1.0f); break;
        case 39: startFight(GameMode::Exhibition, FighterFactory::count() - 2, FighterFactory::count() - 1, true); break;
        case 40:
            battleShots("23_custom_exhibition", 3.0f, 3);
            if (shot >= 3 || cur == ScreenId::Result) next();
            break;
        case 41: captureTag_.clear(); profile_.ruleset = Ruleset::Legacy; next(); break;
        default: requestExit(); break;
    }
    if (captureClock_ > 1800.0f) requestExit();   // safety net
}

void Game::loadCustomFighters() {
    namespace fs = std::filesystem;
    std::vector<fs::path> dirs{fs::path(GetApplicationDirectory()) / "custom_fighters", fs::current_path() / "custom_fighters"};
    for (const auto& dir : dirs) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) continue;
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(dir, ec))
            if (e.is_regular_file(ec) && e.path().extension() == ".json" && e.file_size(ec) <= custom_fighters::kMaxDefinitionBytes)
                files.push_back(e.path());
        std::sort(files.begin(), files.end());                      // stable order -> stable roster indices
        for (const auto& f : files) {
            std::ifstream in(f, std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            try { custom_fighters::registerFighter(text); }
            catch (const std::exception& e) { TraceLog(LOG_WARNING, "custom fighter %s skipped: %s", f.filename().string().c_str(), e.what()); }
        }
        break;                                                       // the first folder found wins
    }
}
