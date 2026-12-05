#include "MainMenuScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "UI.h"
#include <cmath>

namespace {
struct Item { const char* label; const char* sub; };
const Item kItems[] = {
    {"FIGHT NOW", "Player vs Computer  |  3 rounds"},
    {"CHAMPIONSHIP", "Fight your way up the rankings to the title"},
    {"VERSUS", "Local 2 players on one keyboard or two gamepads"},
    {"TRAINING", "Practice on a stationary opponent"},
    {"RECORDS", "Career record, fighter mastery and history"},
    {"SETTINGS", "Control scheme, music, display"},
    {"HOW TO PLAY", "Controls, combinations and rules"},
    {"EXIT", "Leave the octagon"},
};
constexpr int kCount = 8;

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
    featureA_ = 0;
    featureB_ = 1;
}

void MainMenuScreen::activate(int index) {
    GameSession& s = game_.session();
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
            s.mode = GameMode::Versus;
            game_.screens().change(ScreenId::FighterSelect);
            break;
        case 3:
            s.mode = GameMode::Training;
            game_.screens().change(ScreenId::FighterSelect);
            break;
        case 4: game_.screens().change(ScreenId::Records); break;
        case 5: game_.screens().change(ScreenId::Settings); break;
        case 6: game_.screens().change(ScreenId::HowToPlay); break;
        case 7: game_.requestExit(); break;
        default: break;
    }
}

void MainMenuScreen::update(float dt) {
    time_ += dt;
    InputManager& in = game_.input();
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
    ui::slantRect(tx - 10, ty + 8, 150, 92, 18, ui::kRed);
    ui::text("UFC", tx + 72, ty + 6, 92, ui::kWhite, ui::Align::Center, true, 2.0f);
    ui::textShadow("OCTAGON", tx + 170, ty - 8, 104, ui::kWhite, ui::Align::Left, true);
    ui::textShadow("CHAMPIONSHIP", tx, ty + 98, 74, ui::kWhite, ui::Align::Left, true);
    DrawRectangle((int)tx, (int)(ty + 186), 560, 4, ui::kRed);
    ui::text("2D REAL-TIME MMA FIGHTING", tx, ty + 200, 24, ui::kGray, ui::Align::Left, false, 6.0f);

    // ---- menu (compact rows; the selected row shows its description)
    float my = 352;
    for (int i = 0; i < kCount; ++i) {
        Rectangle r{tx + 10, my + i * 78.0f, 600, 66};
        bool hovered = game_.input().hover(r);
        if (hovered && game_.input().mouseMoved() && selected_ != i) {
            selected_ = i;
            game_.audio().play("ui_move", 0.5f);
        }
        if (ui::menuButton(game_, r, kItems[i].label, selected_ == i)) activate(i);
        if (i == 1 && game_.profile().championship.active()) {
            const auto& lad = game_.profile().championship;
            std::string tag = lad.isChampion() ? "CHAMPION" : "BOUT " + std::to_string(lad.stage() + 1) + "/4";
            ui::slantRect(r.x + r.width - 190, r.y + 16, 140, 34, 10, ui::kGold);
            ui::text(tag, r.x + r.width - 118, r.y + 20, 24, ui::kBlack, ui::Align::Center, true);
        }
    }
    ui::text(kItems[selected_].sub, tx + 12, my + kCount * 78.0f + 4, 24, ui::kGray);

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
    // one-time notice when the profile had to be restored from its backup copy
    static bool restoredNoticeDone = false;
    if (game_.profile().loadedFromBackup() && !restoredNoticeDone) {
        if (time_ > 6.0f) restoredNoticeDone = true;
        const char* msg = "YOUR PROFILE WAS RESTORED FROM ITS BACKUP COPY";
        float w = ui::measure(msg, 24, true, 2.0f).x + 60;
        ui::slantRect(kVirtualWidth - 120 - w, 900, w, 50, 14, ui::kGold);
        ui::text(msg, kVirtualWidth - 120 - w / 2, 912, 24, ui::kBlack, ui::Align::Center, true, 2.0f);
    }
    ui::text("SUNJUN HWANG  |  WWW.SJHWANG.COM", kVirtualWidth - 120, kVirtualHeight - 46, 24,
             ui::kDim, ui::Align::Right);
}
