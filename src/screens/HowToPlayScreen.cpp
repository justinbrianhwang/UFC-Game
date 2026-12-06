#include "HowToPlayScreen.h"
#include "Game.h"
#include "UI.h"
#include <string>

namespace {
constexpr int kPages = 4;
const char* kTabs[kPages] = {"SIMPLE", "2 PLAYERS", "PRO", "COMBOS & RULES"};

struct K { std::string key; std::string action; };

void panel(float x, float y, float w, float h, const char* title) {
    ui::slantRect(x, y, w, h, 0, ui::fade(ui::kPanel, 0.92f));
    DrawRectangle((int)x, (int)y, (int)w, 6, ui::kRed);
    ui::text(title, x + 40, y + 26, 34, ui::kWhite, ui::Align::Left, true, 4.0f);
}

void keyList(const K* ks, int n, float x, float y, float rowH, float actionX, float capSize = 46) {
    for (int i = 0; i < n; ++i) {
        float ky = y + i * rowH;
        ui::keyCap(x, ky, ks[i].key, capSize);
        ui::text(ks[i].action, actionX, ky + capSize * 0.17f, 28, ui::kWhite);
    }
}
}  // namespace

void HowToPlayScreen::update(float dt) {
    time_ += dt;
    InputManager& in = game_.input();
    if (in.back()) game_.screens().change(ScreenId::MainMenu);
    if (in.navRight() || in.pressed(KEY_ENTER)) page_ = (page_ + 1) % kPages;
    if (in.navLeft()) page_ = (page_ + kPages - 1) % kPages;
}

void HowToPlayScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const float W = kVirtualWidth;
    DrawRectangle(0, 0, (int)W, 120, ui::fade(BLACK, 0.85f));
    DrawRectangle(0, 118, (int)W, 3, ui::kRed);
    ui::textShadow("HOW TO PLAY", 60, 28, 64, ui::kWhite);
    for (int i = 0; i < kPages; ++i) {
        float x = W - 60 - (kPages - i) * 300.0f;
        Rectangle r{x, 40, 280, 46};
        ui::slantRect(x, 40, 280, 46, 14, page_ == i ? ui::kRed : ui::kPanelLight);
        ui::text(kTabs[i], x + 146, 48, 26, ui::kWhite, ui::Align::Center, true);
        if (game_.input().hover(r) && game_.input().clicked()) page_ = i;
    }

    if (page_ == 0) {
        // ---- SIMPLE controls (default)
        panel(120, 170, 780, 780, "FOUR BUTTONS");
        const InputManager& in = game_.input();
        auto sk = [&](PadAction a) { return in.keyLabel(KeyLayout::Solo, a); };
        const K buttons[] = {
            {sk(PadAction::Punch), "PUNCH"}, {sk(PadAction::Kick), "KICK"}, {sk(PadAction::Grapple), "GRAB"},
            {sk(PadAction::Special), "SIGNATURE SPECIAL"}, {sk(PadAction::Guard), "GUARD (hold)"},
            {sk(PadAction::Left) + " / " + sk(PadAction::Right), "MOVE"},
            {sk(PadAction::Up) + " / " + sk(PadAction::Down), "SLIP / DUCK (tap)"}, {sk(PadAction::Dash), "DASH (hold)"},
        };
        keyList(buttons, 8, 160, 262, 78, 330);
        ui::text("Mash PUNCH for an automatic Jab - Cross - Hook.", 160, 900, 24, ui::kGold);

        panel(1020, 170, 780, 780, "DIRECTION + BUTTON");
        struct D { const char* combo; const char* move; };
        const D table[] = {
            {"PUNCH", "Jab > Cross > Hook (repeat)"},
            {"FORWARD + PUNCH", "Cross"},
            {"BACK + PUNCH", "Hook"},
            {"UP + PUNCH", "Uppercut"},
            {"DOWN + PUNCH", "Body punch"},
            {"KICK", "Middle kick"},
            {"UP + KICK", "High kick"},
            {"DOWN + KICK", "Low kick"},
            {"GRAB", "Takedown"},
            {"BACK / DOWN + GRAB", "Clinch knee"},
        };
        for (int i = 0; i < 10; ++i) {
            float y = 262 + i * 66.0f;
            ui::text(table[i].combo, 1060, y, 30, ui::kRed, ui::Align::Left, true, 2.0f);
            ui::text(table[i].move, 1440, y + 2, 28, ui::kWhite);
        }
        ui::text("FORWARD = toward your opponent.  Switch to PRO in SETTINGS.", 1060, 900, 24, ui::kGold);
    } else if (page_ == 1) {
        // ---- local versus + gamepad
        panel(120, 170, 540, 780, "PLAYER 1");
        const InputManager& in = game_.input();
        auto key = [&](KeyLayout l, PadAction a) { return in.keyLabel(l, a); };
        auto dirs = [&](KeyLayout l) {
            return key(l, PadAction::Up) + key(l, PadAction::Left) + key(l, PadAction::Down) + key(l, PadAction::Right);
        };
        const KeyLayout L1 = KeyLayout::VersusP1, L2 = KeyLayout::VersusP2;
        const K p1[] = {
            {dirs(L1).size() <= 4 ? dirs(L1) : "MOVE KEYS", "MOVE / SLIP / DUCK"}, {key(L1, PadAction::Punch), "PUNCH"},
            {key(L1, PadAction::Kick), "KICK"}, {key(L1, PadAction::Grapple), "GRAB"}, {key(L1, PadAction::Special), "SPECIAL"},
            {key(L1, PadAction::Guard), "GUARD"}, {key(L1, PadAction::Dash), "DASH"},
        };
        keyList(p1, 7, 160, 262, 82, 360, 44);
        ui::text("or GAMEPAD 1", 160, 880, 26, ui::kRed, ui::Align::Left, true, 2.0f);

        panel(690, 170, 540, 780, "PLAYER 2");
        const bool arrows = key(L2, PadAction::Left) == "LEFT" && key(L2, PadAction::Up) == "UP";
        const K p2[] = {
            {arrows ? "ARROWS" : "MOVE KEYS", "MOVE / SLIP / DUCK"}, {key(L2, PadAction::Punch) + "  NUM1", "PUNCH"},
            {key(L2, PadAction::Kick) + "  NUM2", "KICK"}, {key(L2, PadAction::Grapple) + "  NUM3", "GRAB"},
            {key(L2, PadAction::Special) + "  NUM4", "SPECIAL"}, {key(L2, PadAction::Guard), "GUARD"},
            {key(L2, PadAction::Dash), "DASH"},
        };
        keyList(p2, 7, 730, 262, 82, 950, 44);
        ui::text("or GAMEPAD 2   (NUM0 guard, NUM ENTER dash)", 730, 880, 22, ui::kBlue, ui::Align::Left, true, 1.5f);

        panel(1260, 170, 540, 780, "GAMEPAD");
        const K pad[] = {
            {"STICK", "MOVE / SLIP / DUCK"}, {"X", "PUNCH"}, {"A", "KICK"}, {"B", "GRAB"},
            {"Y", "SPECIAL"}, {"RB / RT", "GUARD"}, {"LB", "DASH"}, {"START", "PAUSE"},
        };
        keyList(pad, 8, 1300, 262, 76, 1500, 44);
        ui::text("Xbox layout. Directions work like SIMPLE.", 1300, 880, 22, ui::kGold);
    } else if (page_ == 2) {
        // ---- PRO controls (v1 layout)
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
        panel(120, 170, 780, 780, "MOVEMENT & DEFENSE");
        keyList(left, 6, 160, 262, 61, 370);
        ui::text("PRO = one key per technique.", 160, 860, 24, ui::kGold);
        ui::text("Turn it on in SETTINGS (single player only).", 160, 896, 24, ui::kGold);
        panel(1020, 170, 780, 780, "STRIKES & GRAPPLING");
        keyList(right, 11, 1060, 262, 61, 1270);
    } else {
        panel(120, 170, 780, 780, "COMBINATIONS");
        struct C { const char* keys; const char* name; const char* effect; };
        const C combos[] = {
            {"JAB  CROSS", "One-Two", "Basic combination"},
            {"JAB  CROSS  HOOK", "One-Two-Hook", "Bonus damage"},
            {"JAB  UPPER  HOOK  CROSS", "Boxing Combination", "Extra stun"},
            {"CROSS  HOOK  CROSS", "Cross-Hook-Cross", "Bonus damage"},
            {"JAB  CROSS  LOW KICK", "One-Two-Low Kick", "Leg damage"},
            {"SLIP  CROSS", "Slip Counter", "Counter bonus"},
            {"BODY  UPPER", "Body-Uppercut", "Stamina + head damage"},
        };
        for (int i = 0; i < 7; ++i) {
            float y = 262 + i * 94.0f;
            ui::text(combos[i].keys, 160, y, 30, ui::kRed, ui::Align::Left, true, 2.0f);
            ui::text(combos[i].name, 160, y + 38, 26, ui::kWhite, ui::Align::Left, true);
            ui::text(combos[i].effect, 520, y + 40, 22, ui::kGray);
        }

        panel(1020, 170, 780, 780, "FIGHT RULES");
        const char* rules[] = {
            "3 rounds x 60 s (shown as 5:00). Title fights: 5.",
            "HP 0 = KO.  3 knockdowns in a round (or 4 total) = TKO.",
            "Survive all rounds: judges score each round 10-9.",
            "Guarding takes only 25 % damage. Grapples ignore guard.",
            "Stamina 0-19: no heavy strikes. 0: no strikes at all.",
            "Head shots knock down, body shots drain stamina,",
            "leg kicks slow movement.",
            "Hit an opponent mid wind-up for a COUNTER HIT (x1.3).",
            "Dodge at the last moment for a PERFECT DODGE.",
            "Wins earn mastery XP: +1 % stamina recovery per level.",
        };
        for (int i = 0; i < 10; ++i) {
            float y = 262 + i * 66.0f;
            if (i != 6) DrawRectangle(1060, (int)y + 12, 10, 10, ui::kRed);
            ui::text(rules[i], 1090, y, 26, ui::kWhite);
        }
    }

    DrawRectangle(0, kVirtualHeight - 50, kVirtualWidth, 50, ui::fade(BLACK, 0.85f));
    ui::keyCap(60, kVirtualHeight - 44, "A/D", 34);
    ui::text("SWITCH PAGE", 140, kVirtualHeight - 40, 22, ui::kGray);
    ui::keyCap(330, kVirtualHeight - 44, "ESC", 34);
    ui::text("BACK", 410, kVirtualHeight - 40, 22, ui::kGray);
}
