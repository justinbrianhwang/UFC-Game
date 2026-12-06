#include "KeyBindingsScreen.h"
#include "Game.h"
#include "UI.h"
#include <algorithm>

namespace {
const char* kColumns[] = {"SOLO", "PLAYER 1", "PLAYER 2"};
}

void KeyBindingsScreen::onEnter() { game_.audio().playMusic("menu_music", 0.45f); }

KeyLayout KeyBindingsScreen::layoutOf(int col) const {
    return col == 0 ? KeyLayout::Solo : col == 1 ? KeyLayout::VersusP1 : KeyLayout::VersusP2;
}

void KeyBindingsScreen::beginCapture() {
    capturing_ = true;
    while (GetKeyPressed() != 0) {}   // drop the key that opened the capture
    game_.audio().play("ui_select", 0.7f);
}

void KeyBindingsScreen::assign(int key) {
    capturing_ = false;
    if (!InputManager::isBindable(key)) {
        message_ = "THAT KEY IS RESERVED (ESC, ENTER, BACKSPACE, F2, F11)";
        messageTimer_ = 2.5f;
        return;
    }
    InputManager& in = game_.input();
    auto& map = game_.profile().keyBindings;
    const KeyLayout layout = layoutOf(col_);
    const PadAction action = static_cast<PadAction>(row_);
    const int old = in.boundKey(layout, action);
    // swap with the action of the same layout that already uses this key
    for (int r = 0; r < kRows; ++r) {
        PadAction other = static_cast<PadAction>(r);
        if (r != row_ && in.boundKey(layout, other) == key) {
            map[InputManager::bindingName(layout, other)] = old;
            message_ = std::string("SWAPPED WITH ") + InputManager::actionLabel(other);
            messageTimer_ = 2.0f;
        }
    }
    map[InputManager::bindingName(layout, action)] = key;
    game_.saveProfile();
    game_.audio().play("ui_select", 0.8f);
}

void KeyBindingsScreen::resetDefaults() {
    auto& map = game_.profile().keyBindings;
    for (auto it = map.begin(); it != map.end();) {
        const std::string& k = it->first;
        if (k.rfind("solo.", 0) == 0 || k.rfind("p1.", 0) == 0 || k.rfind("p2.", 0) == 0) it = map.erase(it);
        else ++it;
    }
    game_.saveProfile();
    message_ = "DEFAULT KEYS RESTORED";
    messageTimer_ = 2.0f;
    game_.audio().play("ui_select", 0.8f);
}

// In versus both layouts are pressed at the same time, so a shared key is a real problem.
std::string KeyBindingsScreen::conflictNote(int col, int row) const {
    if (col == 0) return "";
    const InputManager& in = game_.input();
    const int key = in.boundKey(layoutOf(col), static_cast<PadAction>(row));
    const KeyLayout other = col == 1 ? KeyLayout::VersusP2 : KeyLayout::VersusP1;
    for (int r = 0; r < kRows; ++r)
        if (in.boundKey(other, static_cast<PadAction>(r)) == key) return col == 1 ? "ALSO P2" : "ALSO P1";
    return "";
}

void KeyBindingsScreen::update(float dt) {
    time_ += dt;
    messageTimer_ = std::max(0.0f, messageTimer_ - dt);
    InputManager& in = game_.input();
    if (capturing_) {
        if (IsKeyPressed(KEY_ESCAPE)) {
            capturing_ = false;
            while (GetKeyPressed() != 0) {}
            return;
        }
        int key = GetKeyPressed();
        if (key != 0) assign(key);
        return;
    }
    if (in.navDown()) row_ = std::min(kRows, row_ + 1);
    if (in.navUp()) row_ = std::max(0, row_ - 1);
    if (in.navRight()) col_ = (col_ + 1) % 3;
    if (in.navLeft()) col_ = (col_ + 2) % 3;
    if (in.navUp() || in.navDown() || in.navLeft() || in.navRight()) game_.audio().play("ui_move", 0.5f);
    if (time_ > 0.3f && (in.pressed(KEY_ENTER) || in.pressed(KEY_KP_ENTER) ||
                         IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN))) {
        if (row_ < kRows) beginCapture();
        else if (col_ == 0) resetDefaults();
        else game_.screens().change(ScreenId::Settings);
    }
    if (in.back()) game_.screens().change(ScreenId::Settings);
}

void KeyBindingsScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const float W = kVirtualWidth, H = kVirtualHeight;
    InputManager& in = game_.input();

    const float x0 = 120, colW = 560, gap = 20, y0 = 190, rowH = 62;
    for (int c = 0; c < 3; ++c) {
        float cx = x0 + c * (colW + gap);
        ui::slantRect(cx, y0 - 50, colW, rowH * kRows + 70, 0, ui::fade(ui::kPanel, 0.92f));
        DrawRectangle((int)cx, (int)(y0 - 50), (int)colW, 6, c == 0 ? ui::kRed : c == 1 ? ui::kRed : ui::kBlue);
        ui::text(kColumns[c], cx + 30, y0 - 34, 30, ui::kWhite, ui::Align::Left, true, 4.0f);
        for (int r = 0; r < kRows; ++r) {
            float ry = y0 + 20 + r * rowH;
            Rectangle rr{cx + 14, ry - 6, colW - 28, rowH - 8};
            const bool sel = c == col_ && r == row_;
            if (in.hover(rr) && !capturing_) {
                if (in.mouseMoved()) {
                    col_ = c;
                    row_ = r;
                }
                if (in.clicked()) {
                    col_ = c;
                    row_ = r;
                    beginCapture();
                }
            }
            if (sel) DrawRectangleRec(rr, ui::fade(ui::kRed, capturing_ ? 0.35f + 0.25f * std::sin(time_ * 8) : 0.55f));
            ui::text(InputManager::actionLabel(static_cast<PadAction>(r)), cx + 34, ry + 6, 26, ui::kWhite, ui::Align::Left, true);
            std::string key = sel && capturing_ ? "PRESS A KEY" : in.keyLabel(layoutOf(c), static_cast<PadAction>(r));
            ui::keyCap(cx + colW - 40 - std::max(44.0f, ui::measure(key, 26.4f, true).x + 18), ry, key, 44);
            std::string note = conflictNote(c, r);
            if (!note.empty()) ui::text(note, cx + colW - 230, ry + 10, 18, ui::kRed, ui::Align::Right, true);
        }
    }

    // buttons
    const char* buttons[] = {"RESET TO DEFAULTS", "BACK", "BACK"};
    for (int c = 0; c < 2; ++c) {
        Rectangle r{x0 + c * 600.0f, 860, 560, 88};
        const bool sel = row_ == kRows && (c == 0 ? col_ == 0 : col_ != 0);
        if (in.hover(r) && in.mouseMoved() && !capturing_) {
            row_ = kRows;
            col_ = c;
        }
        if (ui::menuButton(game_, r, buttons[c], sel) && !capturing_) {
            if (c == 0) resetDefaults();
            else game_.screens().change(ScreenId::Settings);
        }
    }
    std::string info = capturing_ ? "PRESS THE NEW KEY   |   ESC CANCELS"
                       : messageTimer_ > 0 ? message_
                                            : "ARROWS / FIXED KEYS (NUMPAD FOR P2) KEEP WORKING AS SECONDARY KEYS";
    ui::text(info, x0, 966, 22, capturing_ || messageTimer_ > 0 ? ui::kGold : ui::kGray, ui::Align::Left, true, 1.5f);

    DrawRectangle(0, 0, (int)W, 120, ui::fade(BLACK, 0.85f));
    DrawRectangle(0, 118, (int)W, 3, ui::kRed);
    ui::textShadow("KEY BINDINGS", 60, 28, 64, ui::kWhite);
    ui::text("SIMPLE CONTROLS  |  GAMEPADS ARE NOT AFFECTED", 64, 92, 20, ui::kGold, ui::Align::Left, true, 4.0f);

    DrawRectangle(0, (int)H - 50, (int)W, 50, ui::fade(BLACK, 0.85f));
    ui::keyCap(60, H - 44, "ARROWS", 34);
    ui::text("SELECT", 190, H - 40, 22, ui::kGray);
    ui::keyCap(320, H - 44, "ENTER", 34);
    ui::text("REBIND", 430, H - 40, 22, ui::kGray);
    ui::keyCap(560, H - 44, "ESC", 34);
    ui::text("BACK", 640, H - 40, 22, ui::kGray);
}
