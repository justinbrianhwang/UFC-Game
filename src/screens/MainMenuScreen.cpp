#include "MainMenuScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "UI.h"
#include <cmath>
#include <filesystem>

namespace {
struct Item { const char* label; const char* sub; };
const Item kItems[] = {
    {"FIGHT NOW", "Player vs Computer  |  3 rounds"},
    {"CHAMPIONSHIP", "Fight your way up the rankings to the title"},
    {"TOURNAMENT", "Eight fighters, one night: enter or just watch"},
    {"VERSUS", "Local 2 players on one keyboard or two gamepads"},
    {"EXHIBITION", "Watch the computer fight itself (AI vs AI)"},
    {"TRAINING", "Practice on a stationary opponent"},
    {"RECORDS", "Career record, mastery, achievements, history"},
    {"SETTINGS", "Controls, key bindings, adaptive AI, music"},
    {"HOW TO PLAY", "Controls, combinations and rules"},
    {"EXIT", "Leave the octagon"},
};
constexpr int kCount = 10;

void drawPosterFighter(Game& g, const FighterProfile& p, float x, float y, float w, float h,
                       bool mirror, float alpha) {
    const Texture2D* t = g.renderer().portrait(p);
    if (!t) return;
    float sw = static_cast<float>(t->width), sh = static_cast<float>(t->height);
    float scale = std::max(w / sw, h / sh);
    float cw = w / scale, ch = h / scale;
    Rectangle src{(sw - cw) * 0.5f, 0, mirror ? -cw : cw, ch};
    DrawTexturePro(*t, src, Rectangle{x, y, w, h}, {0, 0}, 0, ui::fade(WHITE, alpha));
}
}  // namespace

void MainMenuScreen::onEnter() {
    game_.audio().playMusic("menu_music", 0.45f);
    game_.session().match.reset();
    if (game_.session().mode == GameMode::Replay) {   // leaving a replay
        game_.session().replay.reset();
        game_.session().mode = GameMode::VsCpu;
    }
    featureA_ = 0;
    featureB_ = 1;
}

void MainMenuScreen::activate(int index) {
    GameSession& s = game_.session();
    s.spectating = false;
    s.tournamentBout = -1;
    switch (index) {
        case 0:
            s.mode = GameMode::VsCpu;
            game_.screens().change(ScreenId::FighterSelect);
            break;
        case 1:
            s.mode = GameMode::Championship;
            // a run in progress continues on the ladder screen; otherwise pick a fighter first
            game_.screens().change(game_.profile().championship.active() ? ScreenId::Championship
                                                                         : ScreenId::FighterSelect);
            break;
        case 2:
            s.mode = GameMode::Tournament;
            game_.screens().change(ScreenId::Tournament);   // setup or the bracket in progress
            break;
        case 3:
            s.mode = GameMode::Versus;
            game_.screens().change(ScreenId::FighterSelect);
            break;
        case 4:
            s.mode = GameMode::Exhibition;
            game_.screens().change(ScreenId::FighterSelect);
            break;
        case 5:
            s.mode = GameMode::Training;
            game_.screens().change(ScreenId::FighterSelect);
            break;
        case 6: game_.screens().change(ScreenId::Records); break;
        case 7: game_.screens().change(ScreenId::Settings); break;
        case 8: game_.screens().change(ScreenId::HowToPlay); break;
        case 9: game_.requestExit(); break;
        default: break;
    }
}

// Tells the player what happened when the profile file could not be read normally. Stays until the
// player does something on the menu (first session start only).
void MainMenuScreen::drawProfileNotice() {
    const PlayerProfile& p = game_.profile();
    const ProfileLoadStatus st = p.loadStatus();
    if (profileNoticeDismissed() || (st != ProfileLoadStatus::RestoredFromBackup && st != ProfileLoadStatus::Corrupt))
        return;
    const bool corrupt = st == ProfileLoadStatus::Corrupt;
    const float w = 860.0f, x = kVirtualWidth - 120.0f - w, y = corrupt ? 790.0f : 880.0f, h = corrupt ? 200.0f : 64.0f;
    DrawRectangle((int)x, (int)y, (int)w, (int)h, ui::fade(BLACK, 0.92f));
    DrawRectangle((int)x, (int)y, 8, (int)h, corrupt ? ui::kRed : ui::kGold);
    if (!corrupt) {
        ui::text("YOUR PROFILE WAS RESTORED FROM ITS BACKUP COPY", x + 30, y + 18, 26, ui::kGold, ui::Align::Left, true, 1.5f);
        return;
    }
    ui::text("YOUR PROFILE COULD NOT BE READ", x + 30, y + 16, 30, ui::kRed, ui::Align::Left, true, 1.5f);
    ui::text("Save file and backup are damaged - a new profile was started.", x + 30, y + 60, 22, ui::kWhite);
    std::string kept = p.quarantinedFiles().empty() ? "The damaged files could not be moved."
                                                    : "Damaged copy kept as: " +
                                                          std::filesystem::u8path(p.quarantinedFiles().front()).filename().u8string();
    ui::text(kept, x + 30, y + 92, 22, ui::kGray);
#ifdef _WIN32
    const char* folder = "Folder: %APPDATA%\\UFC_Championship";
#else
    const char* folder = "Folder: ~/.local/share/UFC_Championship";
#endif
    ui::text(folder, x + 30, y + 122, 20, ui::kGray);   // generic: the font has no glyphs for non-Latin user names
    ui::text("PRESS ANY MENU KEY TO CONTINUE", x + 30, y + 160, 20, ui::kGold, ui::Align::Left, true, 2.0f);
}

bool& MainMenuScreen::profileNoticeDismissed() {
    static bool dismissed = false;   // once per game session
    return dismissed;
}

void MainMenuScreen::update(float dt) {
    time_ += dt;
    InputManager& in = game_.input();
    if (!profileNoticeDismissed() && time_ > 0.5f && (in.navUp() || in.navDown() || in.confirm() || in.clicked()) &&
        (game_.profile().loadStatus() == ProfileLoadStatus::RestoredFromBackup ||
         game_.profile().loadStatus() == ProfileLoadStatus::Corrupt)) {
        profileNoticeDismissed() = true;
        if (game_.profile().loadStatus() == ProfileLoadStatus::Corrupt) return;   // swallow the key
    }
    if (in.navDown()) {
        selected_ = (selected_ + 1) % kCount;
        game_.audio().play("ui_move", 0.6f);
    }
    if (in.navUp()) {
        selected_ = (selected_ + kCount - 1) % kCount;
        game_.audio().play("ui_move", 0.6f);
    }
    if (!game_.screens().isTransitioning() && in.confirm()) {
        game_.audio().play("ui_select", 0.8f);
        activate(selected_);
    }

    // rotate the featured match-up poster
    featureTimer_ += dt;
    featureFade_ = std::min(1.0f, featureFade_ + dt * 2.5f);
    if (featureTimer_ > 4.5f) {
        featureTimer_ = 0.0f;
        featureFade_ = 0.0f;
        int n = FighterFactory::count();
        featureA_ = (featureA_ + 2) % n;
        featureB_ = (featureA_ + 1) % n;
    }
}

void MainMenuScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const auto& roster = FighterFactory::roster();

    // ---- featured match-up (right half), poster style
    float px = 930, py = 110, pw = 420, ph = 640;
    float a = featureFade_;
    ui::slantRect(px - 40, py - 20, pw * 2 + 110, ph + 40, -60, ui::fade(ui::kBlack, 0.55f));
    drawPosterFighter(game_, roster[featureA_], px, py, pw, ph, false, a);
    drawPosterFighter(game_, roster[featureB_], px + pw + 30, py, pw, ph, true, a);
    DrawRectangleGradientV((int)px, (int)(py + ph - 260), (int)(pw * 2 + 30), 260, ui::fade(BLACK, 0.0f),
                           ui::fade(BLACK, 0.95f));
    // red VS slash
    ui::slantRect(px + pw - 22, py - 10, 74, ph + 20, -70, ui::kRed);
    ui::textShadow("VS", px + pw + 18, py + ph * 0.42f, 110, ui::kWhite, ui::Align::Center, true);
    ui::slantRect(px + pw - 110, py - 56, 250, 40, 12, ui::kWhite);
    ui::text("MAIN EVENT", px + pw + 18, py - 50, 28, ui::kRed, ui::Align::Center, true, 6.0f);
    ui::textShadow(roster[featureA_].shortName, px + 20, py + ph - 100, 64, ui::fade(ui::kWhite, a));
    ui::text(roster[featureA_].nickname, px + 24, py + ph - 34, 26, ui::fade(ui::kGray, a));
    ui::textShadow(roster[featureB_].shortName, px + pw * 2 + 10, py + ph - 100, 64,
                   ui::fade(ui::kWhite, a), ui::Align::Right);
    ui::text(roster[featureB_].nickname, px + pw * 2 + 6, py + ph - 34, 26, ui::fade(ui::kGray, a),
             ui::Align::Right);

    // ---- title block (left)
    float tx = 120, ty = 110;
    {
        // status badge: this is not an official product
        const char* badge = u8"UNOFFICIAL · NON-COMMERCIAL · RESEARCH PROJECT";
        float bw = ui::measure(badge, 22, true, 2.5f).x + 44;
        ui::slantRect(tx - 6, 44, bw, 38, 10, ui::fade(ui::kBlack, 0.75f));
        ui::slantRectLines(tx - 6, 44, bw, 38, 10, 2.0f, ui::kGold);
        ui::text(badge, tx + 16, 51, 22, ui::kGold, ui::Align::Left, true, 2.5f);
    }
    ui::slantRect(tx - 10, ty + 8, 150, 92, 18, ui::kRed);
    ui::text("UFC", tx + 72, ty + 6, 92, ui::kWhite, ui::Align::Center, true, 2.0f);
    ui::textShadow("OCTAGON", tx + 170, ty - 8, 104, ui::kWhite, ui::Align::Left, true);
    ui::textShadow("CHAMPIONSHIP", tx, ty + 98, 74, ui::kWhite, ui::Align::Left, true);
    DrawRectangle((int)tx, (int)(ty + 186), 560, 4, ui::kRed);
    ui::text(std::string("2D REAL-TIME MMA FIGHTING  |  V") + kGameVersion, tx, ty + 200, 24, ui::kGray,
             ui::Align::Left, false, 6.0f);

    // ---- menu (compact rows; the selected row shows its description)
    float my = 344;
    for (int i = 0; i < kCount; ++i) {
        Rectangle r{tx + 10, my + i * 63.0f, 600, 54};
        bool hovered = game_.input().hover(r);
        if (hovered && game_.input().mouseMoved() && selected_ != i) {
            selected_ = i;
            game_.audio().play("ui_move", 0.5f);
        }
        if (ui::menuButton(game_, r, kItems[i].label, selected_ == i)) activate(i);
        if (i == 1 && game_.profile().championship.active()) {
            const auto& lad = game_.profile().championship;
            std::string tag = lad.isChampion() ? "CHAMPION" : "BOUT " + std::to_string(lad.stage() + 1) + "/4";
            ui::slantRect(r.x + r.width - 190, r.y + 10, 140, 34, 10, ui::kGold);
            ui::text(tag, r.x + r.width - 118, r.y + 14, 24, ui::kBlack, ui::Align::Center, true);
        }
        if (i == 2 && game_.profile().tournament.active()) {
            const Tournament& t = game_.profile().tournament;
            int cb = t.currentBout();
            std::string tag = cb < 0 ? "FINISHED" : Tournament::stageName(cb);
            ui::slantRect(r.x + r.width - 250, r.y + 10, 200, 34, 10, ui::kGold);
            ui::text(tag, r.x + r.width - 148, r.y + 14, 22, ui::kBlack, ui::Align::Center, true);
        }
    }
    ui::text(kItems[selected_].sub, tx + 12, my + kCount * 63.0f + 2, 24, ui::kGray);

    // ---- footer
    DrawRectangle(0, kVirtualHeight - 64, kVirtualWidth, 64, ui::fade(BLACK, 0.8f));
    DrawRectangle(0, kVirtualHeight - 64, kVirtualWidth, 3, ui::kRed);
    float fx = 120;
    auto hint = [&](const char* key, const char* label) {
        ui::keyCap(fx, kVirtualHeight - 50, key, 36);
        fx += ui::measure(key, 22, true).x + 44;
        ui::text(label, fx, kVirtualHeight - 46, 24, ui::kGray);
        fx += ui::measure(label, 24).x + 46;
    };
    hint("W/S", "NAVIGATE");
    hint("ENTER", "SELECT");
    hint("F11", "FULLSCREEN");
    hint("F2", "MUTE");
    drawProfileNotice();
    if (!game_.session().replayError.empty()) {
        const std::string& e = game_.session().replayError;
        float w = std::min(1000.0f, ui::measure(e, 22, true).x + 60);
        DrawRectangle((int)(kVirtualWidth - 120 - w), 24, (int)w, 44, ui::fade(ui::kRed, 0.9f));
        ui::text(e, kVirtualWidth - 120 - w / 2, 34, 22, ui::kWhite, ui::Align::Center, true);
    }
    ui::text("NOT AFFILIATED WITH OR ENDORSED BY THE UFC, ZUFFA, LLC OR ANY ATHLETE",
             kVirtualWidth - 120, kVirtualHeight - 92, 18, ui::kDim, ui::Align::Right, true, 1.5f);
    ui::text("SUNJUN HWANG  |  WWW.SJHWANG.COM", kVirtualWidth - 120, kVirtualHeight - 46, 24,
             ui::kDim, ui::Align::Right);
}
