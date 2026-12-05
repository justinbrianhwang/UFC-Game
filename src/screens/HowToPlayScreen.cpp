#include "HowToPlayScreen.h"
#include "Game.h"
#include "UI.h"

void HowToPlayScreen::update(float dt) {
    time_ += dt;
    InputManager& in = game_.input();
    if (in.back()) game_.screens().change(ScreenId::MainMenu);
    if (in.pressed(KEY_RIGHT) || in.pressed(KEY_D) || in.pressed(KEY_ENTER)) page_ = (page_ + 1) % 2;
    if (in.pressed(KEY_LEFT) || in.pressed(KEY_A)) page_ = (page_ + 1) % 2;
}

void HowToPlayScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    float W = kVirtualWidth;
    DrawRectangle(0, 0, (int)W, 120, ui::fade(BLACK, 0.85f));
    DrawRectangle(0, 118, (int)W, 3, ui::kRed);
    ui::textShadow("HOW TO PLAY", 60, 28, 64, ui::kWhite);
    const char* tabs[] = {"CONTROLS", "COMBOS & RULES"};
    for (int i = 0; i < 2; ++i) {
        float x = W - 620 + i * 290.0f;
        Rectangle r{x, 40, 270, 46};
        ui::slantRect(x, 40, 270, 46, 14, page_ == i ? ui::kRed : ui::kPanelLight);
        ui::text(tabs[i], x + 142, 48, 26, ui::kWhite, ui::Align::Center, true);
        if (game_.input().hover(r) && game_.input().clicked()) page_ = i;
    }

    if (page_ == 0) {
        struct K { const char* key; const char* action; };
        const K left[] = {
            {"A / D", "Move left / right"},  {"SHIFT", "Fast step (uses stamina)"},
            {"SPACE", "Guard (hold)"},       {"W", "Slip (dodge head strikes)"},
            {"S", "Duck"},                   {"ESC", "Pause"},
        };
        const K right[] = {
            {"J", "Jab"},        {"K", "Cross (straight)"}, {"L", "Hook"},
            {"U", "Uppercut"},   {"H", "Body punch"},       {"N", "Low kick"},
            {"B", "Middle kick"},{"M", "High kick"},        {"O", "Signature special"},
            {"T", "Takedown"},   {"G", "Clinch knee"},
        };
        auto column = [&](const char* title, const K* ks, int n, float x) {
            ui::slantRect(x, 170, 780, 780, 0, ui::fade(ui::kPanel, 0.92f));
            DrawRectangle((int)x, 170, 780, 6, ui::kRed);
            ui::text(title, x + 40, 196, 34, ui::kWhite, ui::Align::Left, true, 4.0f);
            for (int i = 0; i < n; ++i) {
                float y = 262 + i * 61.0f;
                ui::keyCap(x + 40, y, ks[i].key, 46);
                ui::text(ks[i].action, x + 250, y + 8, 30, ui::kWhite);
            }
        };
        column("MOVEMENT & DEFENSE", left, 6, 120);
        column("STRIKES & GRAPPLING", right, 11, 1020);
    } else {
        ui::slantRect(120, 170, 780, 780, 0, ui::fade(ui::kPanel, 0.92f));
        DrawRectangle(120, 170, 780, 6, ui::kRed);
        ui::text("COMBINATIONS", 160, 196, 34, ui::kWhite, ui::Align::Left, true, 4.0f);
        struct C { const char* keys; const char* name; const char* effect; };
        const C combos[] = {
            {"J  K", "One-Two", "Basic combination"},
            {"J  K  L", "One-Two-Hook", "Bonus damage"},
            {"J  U  L  K", "Boxing Combination", "Extra stun"},
            {"K  L  K", "Cross-Hook-Cross", "Bonus damage"},
            {"J  K  N", "One-Two-Low Kick", "Leg damage"},
            {"W  K", "Slip Counter", "Counter bonus"},
            {"H  U", "Body-Uppercut", "Stamina + head damage"},
        };
        for (int i = 0; i < 7; ++i) {
            float y = 266 + i * 92.0f;
            ui::text(combos[i].keys, 160, y, 40, ui::kRed, ui::Align::Left, true, 6.0f);
            ui::text(combos[i].name, 480, y, 30, ui::kWhite, ui::Align::Left, true);
            ui::text(combos[i].effect, 480, y + 38, 22, ui::kGray);
        }

        ui::slantRect(1020, 170, 780, 780, 0, ui::fade(ui::kPanel, 0.92f));
        DrawRectangle(1020, 170, 780, 6, ui::kRed);
        ui::text("FIGHT RULES", 1060, 196, 34, ui::kWhite, ui::Align::Left, true, 4.0f);
        const char* rules[] = {
            "3 rounds x 60 s (shown as 5:00), 5 s rest between rounds.",
            "HP 0 = KO.  3 knockdowns in a round (or 4 total) = TKO.",
            "Survive all rounds: judges score each round 10-9.",
            "Guarding takes only 25 % damage. Grapples ignore guard.",
            "Stamina 0-19: no heavy strikes. 0: no strikes at all.",
            "Head shots can knock down, body shots drain stamina,",
            "leg kicks slow movement.",
            "Hit an opponent mid wind-up for a COUNTER HIT (x1.3).",
            "Dodge at the last moment for a PERFECT DODGE.",
        };
        for (int i = 0; i < 9; ++i) {
            float y = 268 + i * 70.0f;
            if (i != 6) DrawRectangle(1060, (int)y + 12, 10, 10, ui::kRed);
            ui::text(rules[i], 1090, y, 27, ui::kWhite);
        }
    }

    DrawRectangle(0, kVirtualHeight - 50, kVirtualWidth, 50, ui::fade(BLACK, 0.85f));
    ui::keyCap(60, kVirtualHeight - 44, "A/D", 34);
    ui::text("SWITCH PAGE", 140, kVirtualHeight - 40, 22, ui::kGray);
    ui::keyCap(330, kVirtualHeight - 44, "ESC", 34);
    ui::text("BACK", 410, kVirtualHeight - 40, 22, ui::kGray);
}
