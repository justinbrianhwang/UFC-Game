#include "SettingsScreen.h"
#include "Game.h"
#include "UI.h"
#include <algorithm>

namespace {
constexpr int kItems = 5;   // controls, music, display, reset, back
}

void SettingsScreen::onEnter() { game_.audio().playMusic("menu_music", 0.45f); }

void SettingsScreen::change(int item, int dir) {
    game_.input().discardActions();
    PlayerProfile& p = game_.profile();
    switch (item) {
        case 0:
            p.controls = p.controls == ControlScheme::Simple ? ControlScheme::Pro : ControlScheme::Simple;
            game_.saveProfile();
            break;
        case 1:
            p.musicMuted = !p.musicMuted;
            game_.applySettings();
            game_.saveProfile();
            break;
        case 2: game_.toggleFullscreen(); break;
        case 3:
            if (dir != 0) return;
            if (!confirmReset_) {
                confirmReset_ = true;
            } else {
                p.resetRecords();
                game_.saveProfile();
                confirmReset_ = false;
                resetDone_ = 2.0f;
            }
            break;
        case 4:
            if (dir == 0) game_.screens().change(ScreenId::MainMenu);
            return;
        default: return;
    }
    game_.audio().play("ui_select", 0.7f);
}

void SettingsScreen::update(float dt) {
    time_ += dt;
    resetDone_ = std::max(0.0f, resetDone_ - dt);
    InputManager& in = game_.input();
    if (in.navDown()) {
        selected_ = (selected_ + 1) % kItems;
        confirmReset_ = false;
        game_.audio().play("ui_move", 0.6f);
    }
    if (in.navUp()) {
        selected_ = (selected_ + kItems - 1) % kItems;
        confirmReset_ = false;
        game_.audio().play("ui_move", 0.6f);
    }
    if (selected_ <= 2 && (in.navLeft() || in.navRight())) change(selected_, in.navLeft() ? -1 : 1);
    if (time_ > 0.3f && in.confirm() && !game_.screens().isTransitioning()) change(selected_, 0);
    if (in.back()) {
        if (confirmReset_) confirmReset_ = false;
        else game_.screens().change(ScreenId::MainMenu);
    }
}

void SettingsScreen::drawPreview(float x, float y, float w, float h) {
    const bool simple = game_.profile().controls == ControlScheme::Simple;
    ui::slantRect(x, y, w, h, 0, ui::fade(ui::kPanel, 0.92f));
    DrawRectangle((int)x, (int)y, (int)w, 6, ui::kRed);
    ui::text(simple ? "SIMPLE CONTROLS" : "PRO CONTROLS", x + 30, y + 24, 32, ui::kWhite, ui::Align::Left, true, 4.0f);
    ui::text(simple ? "4 action buttons + directions. Recommended for new players."
                    : "One key per technique, as in v1. Gamepads still use the simple layout.",
             x + 30, y + 68, 22, ui::kGray);
    struct K { const char* key; const char* action; };
    static const K simpleKeys[] = {
        {"J", "PUNCH  (repeat: Jab - Cross - Hook)"},
        {"K", "KICK  (middle kick)"},
        {"L", "GRAB  (takedown)"},
        {"O", "SIGNATURE SPECIAL"},
        {"W + J", "UPPERCUT     S + J   BODY PUNCH"},
        {"W + K", "HIGH KICK     S + K   LOW KICK"},
        {"BACK + L", "CLINCH KNEE"},
        {"SPACE", "GUARD (hold)     SHIFT  DASH"},
        {"W / S", "SLIP / DUCK (tap)"},
    };
    static const K proKeys[] = {
        {"J K L", "JAB / CROSS / HOOK"},
        {"U  H", "UPPERCUT / BODY PUNCH"},
        {"N B M", "LOW / MIDDLE / HIGH KICK"},
        {"T  G", "TAKEDOWN / CLINCH KNEE"},
        {"O", "SIGNATURE SPECIAL"},
        {"SPACE", "GUARD (hold)"},
        {"W / S", "SLIP / DUCK"},
        {"SHIFT", "FAST STEP"},
        {"A / D", "MOVE"},
    };
    const K* keys = simple ? simpleKeys : proKeys;
    for (int i = 0; i < 9; ++i) {
        float ky = y + 120 + i * 62.0f;
        ui::keyCap(x + 30, ky, keys[i].key, 44);
        ui::text(keys[i].action, x + 220, ky + 8, 26, ui::kWhite);
    }
    ui::text("VERSUS ALWAYS USES SIMPLE CONTROLS  |  SEE HOW TO PLAY", x + 30, y + h - 44, 20, ui::kGold,
             ui::Align::Left, true, 2.0f);
}

void SettingsScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const float W = kVirtualWidth, H = kVirtualHeight;
    const PlayerProfile& p = game_.profile();
    InputManager& in = game_.input();

    struct Row { const char* label; std::string value; const char* sub; };
    Row rows[kItems] = {
        {"CONTROLS", p.controls == ControlScheme::Simple ? "SIMPLE" : "PRO", "How the fight keys work (single player)"},
        {"MUSIC", p.musicMuted ? "OFF" : "ON", "Soundtrack on menus and fights (F2 mutes everything)"},
        {"DISPLAY", IsWindowFullscreen() ? "FULLSCREEN" : "WINDOW", "Also F11"},
        {"RESET RECORDS", confirmReset_ ? "CONFIRM?" : resetDone_ > 0 ? "DONE" : "", "Clears record, mastery, history and the championship run"},
        {"BACK", "", "Return to the main menu"},
    };
    float x = 120, y = 180;
    for (int i = 0; i < kItems; ++i) {
        Rectangle r{x, y + i * 124.0f, 820, 100};
        if (in.hover(r) && in.mouseMoved() && selected_ != i) {
            selected_ = i;
            confirmReset_ = false;
        }
        if (ui::menuButton(game_, r, rows[i].label, selected_ == i, rows[i].sub)) change(i, 0);
        if (!rows[i].value.empty()) {
            bool warn = i == 3;
            Color c = warn ? ui::kGold : ui::kWhite;
            float vx = r.x + r.width - 70;
            if (i <= 2) {
                ui::text("<", vx - ui::measure(rows[i].value, 40, true).x - 40, r.y + 12, 40,
                         selected_ == i ? ui::kWhite : ui::kDim, ui::Align::Right, true);
                ui::text(">", vx + 22, r.y + 12, 40, selected_ == i ? ui::kWhite : ui::kDim, ui::Align::Left, true);
            }
            ui::text(rows[i].value, vx, r.y + 12, 40, c, ui::Align::Right, true, 2.0f);
        }
    }
    drawPreview(1020, 180, 800, 720);

    DrawRectangle(0, 0, (int)W, 120, ui::fade(BLACK, 0.85f));
    DrawRectangle(0, 118, (int)W, 3, ui::kRed);
    ui::textShadow("SETTINGS", 60, 28, 64, ui::kWhite);

    DrawRectangle(0, (int)H - 50, (int)W, 50, ui::fade(BLACK, 0.85f));
    ui::keyCap(60, H - 44, "W/S", 34);
    ui::text("SELECT", 140, H - 40, 22, ui::kGray);
    ui::keyCap(280, H - 44, "A/D", 34);
    ui::text("CHANGE", 360, H - 40, 22, ui::kGray);
    ui::keyCap(500, H - 44, "ESC", 34);
    ui::text("BACK", 580, H - 40, 22, ui::kGray);
}
