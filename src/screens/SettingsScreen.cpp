#include "SettingsScreen.h"
#include "Game.h"
#include "UI.h"
#include <algorithm>
#include <vector>

namespace {
// rows: controls, rules, adaptive AI, commentary, finish replay, key bindings, music, display, reset, back
constexpr int kItems = 10;
constexpr int kReset = 8;
bool isToggle(int i) { return i <= 4 || i == 6 || i == 7; }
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
            p.ruleset = p.ruleset == Ruleset::Legacy ? Ruleset::Advanced : Ruleset::Legacy;
            game_.saveProfile();
            break;
        case 2:
            p.adaptiveAI = !p.adaptiveAI;
            game_.saveProfile();
            break;
        case 3:
            p.commentary = (p.commentary + (dir < 0 ? 2 : 1)) % 3;
            game_.saveProfile();
            break;
        case 4:
            p.highlight = (p.highlight + (dir < 0 ? 2 : 1)) % 3;
            game_.saveProfile();
            break;
        case 5:
            if (dir == 0) game_.screens().change(ScreenId::KeyBindings);
            return;
        case 6:
            p.musicMuted = !p.musicMuted;
            game_.applySettings();
            game_.saveProfile();
            break;
        case 7: game_.toggleFullscreen(); break;
        case 8:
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
        case 9:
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
    if (isToggle(selected_) && (in.navLeft() || in.navRight())) change(selected_, in.navLeft() ? -1 : 1);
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
    const InputManager& in = game_.input();
    auto k = [&](PadAction a) { return in.keyLabel(KeyLayout::Solo, a); };
    std::vector<std::pair<std::string, std::string>> keys;
    if (simple) {
        keys = {{k(PadAction::Punch), "PUNCH  (repeat: Jab - Cross - Hook)"},
                {k(PadAction::Kick), "KICK  (middle kick)"},
                {k(PadAction::Grapple), "GRAB  (takedown)"},
                {k(PadAction::Special), "SIGNATURE SPECIAL"},
                {k(PadAction::Up) + " + " + k(PadAction::Punch), "UPPERCUT     (DOWN: BODY PUNCH)"},
                {k(PadAction::Up) + " + " + k(PadAction::Kick), "HIGH KICK     (DOWN: LOW KICK)"},
                {"BACK + " + k(PadAction::Grapple), "CLINCH KNEE"},
                {k(PadAction::Guard), "GUARD (hold)     " + k(PadAction::Dash) + "  DASH"},
                {k(PadAction::Up) + " / " + k(PadAction::Down), "SLIP / DUCK (tap)"}};
    } else {
        keys = {{"J K L", "JAB / CROSS / HOOK"},      {"U  H", "UPPERCUT / BODY PUNCH"},
                {"N B M", "LOW / MIDDLE / HIGH KICK"}, {"T  G", "TAKEDOWN / CLINCH KNEE"},
                {"O", "SIGNATURE SPECIAL"},            {"SPACE", "GUARD (hold)"},
                {"W / S", "SLIP / DUCK"},              {"SHIFT", "FAST STEP"},
                {"A / D", "MOVE"}};
    }
    for (size_t i = 0; i < keys.size(); ++i) {
        float ky = y + 120 + i * 62.0f;
        ui::keyCap(x + 30, ky, keys[i].first, 44);
        ui::text(keys[i].second, x + 260, ky + 8, 26, ui::kWhite);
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
        {"RULES", p.ruleset == Ruleset::Advanced ? "ADVANCED" : "CLASSIC", "Advanced: stances, clinch, ground game, submissions"},
        {"ADAPTIVE AI", p.adaptiveAI ? "ON" : "OFF", "The computer learns your habits during a fight"},
        {"COMMENTARY", p.commentary == 0 ? "OFF" : p.commentary == 2 ? "FREQUENT" : "NORMAL", "Text commentary on the fight's events"},
        {"FINISH REPLAY", p.highlight == 0 ? "OFF" : p.highlight == 2 ? "LONG" : "SHORT", "Slow motion after a KO, TKO or submission"},
        {"KEY BINDINGS", "", "Rebind the SIMPLE keys for solo, player 1 and player 2"},
        {"MUSIC", p.musicMuted ? "OFF" : "ON", "Soundtrack on menus and fights (F2 mutes everything)"},
        {"DISPLAY", IsWindowFullscreen() ? "FULLSCREEN" : "WINDOW", "Also F11"},
        {"RESET RECORDS", confirmReset_ ? "CONFIRM?" : resetDone_ > 0 ? "DONE" : "", "Clears record, mastery, history and the championship run"},
        {"BACK", "", "Return to the main menu"},
    };
    float x = 120, y = 150;
    for (int i = 0; i < kItems; ++i) {
        Rectangle r{x, y + i * 86.0f, 820, 76};
        if (in.hover(r) && in.mouseMoved() && selected_ != i) {
            selected_ = i;
            confirmReset_ = false;
        }
        if (ui::menuButton(game_, r, rows[i].label, selected_ == i, rows[i].sub)) change(i, 0);
        if (!rows[i].value.empty()) {
            bool warn = i == kReset;   // RESET RECORDS
            Color c = warn ? ui::kGold : ui::kWhite;
            float vx = r.x + r.width - 70;
            if (isToggle(i)) {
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
