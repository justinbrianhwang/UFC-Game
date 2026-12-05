#include "LoadingScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "Match.h"
#include "UI.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace {
constexpr float kDuration = 2.6f;
const char* kTips[] = {
    "Jab (J) then Cross (K) for the classic One-Two. Add a Hook (L) for extra damage.",
    "Guarding (Space) reduces damage to 25 %, but it does not stop takedowns.",
    "Slip (W) right before a punch lands for a PERFECT DODGE, then counter with K.",
    "Low kicks (N) damage the legs and slow your opponent's footwork.",
    "Stamina is everything: below 20 you cannot throw heavy strikes.",
    "Hitting an opponent during their wind-up scores a COUNTER HIT (x1.3).",
    "Every fighter's special (O) is different. Watch the cooldown meter.",
};
}  // namespace

void LoadingScreen::onEnter() {
    GameSession& s = game_.session();
    s.match = std::make_unique<Match>(FighterFactory::create(s.playerIndex),
                                      FighterFactory::create(s.cpuIndex), s.difficulty, s.training);
    std::random_device rd;
    tip_ = static_cast<int>(rd() % (sizeof(kTips) / sizeof(kTips[0])));
    game_.audio().stopMusic();
    game_.audio().play("crowd_cheer", 0.6f);
}

void LoadingScreen::update(float dt) {
    time_ += dt;
    if (time_ >= kDuration || (time_ > 0.8f && game_.input().confirm()))
        game_.screens().change(ScreenId::Battle);
}

void LoadingScreen::draw() {
    const GameSession& s = game_.session();
    const auto& R = FighterFactory::roster();
    const FighterProfile& A = R[s.playerIndex];
    const FighterProfile& B = R[s.cpuIndex];
    game_.art().drawMenuBackdrop(time_);

    float ease = 1.0f - std::pow(1.0f - std::min(1.0f, time_ / 0.6f), 3.0f);
    float W = kVirtualWidth, H = kVirtualHeight;

    // two portraits slide in from the sides
    auto poster = [&](const FighterProfile& p, bool left) {
        const Texture2D* t = game_.renderer().portrait(p);
        if (!t) return;
        float w = 760, h = 900;
        float x = left ? -60 + (ease - 1) * 400 : W - 700 + (1 - ease) * 400;
        float sw = (float)t->width, sh = (float)t->height;
        float sc = std::max(w / sw, h / sh);
        Rectangle src{(sw - w / sc) * 0.5f, 0, (left ? 1 : -1) * w / sc, h / sc};
        DrawTexturePro(*t, src, Rectangle{x, 70, w, h}, {0, 0}, 0, WHITE);
    };
    poster(A, true);
    poster(B, false);
    DrawRectangleGradientV(0, (int)(H - 420), (int)W, 420, ui::fade(BLACK, 0.0f), ui::fade(BLACK, 0.95f));
    DrawRectangleGradientH(0, 0, 500, (int)H, ui::fade(BLACK, 0.7f), ui::fade(BLACK, 0.0f));
    DrawRectangleGradientH((int)W - 500, 0, 500, (int)H, ui::fade(BLACK, 0.0f), ui::fade(BLACK, 0.7f));

    // centre banner
    ui::slantRect(W / 2 - 300, 120, 600, 70, 20, ui::kRed);
    ui::text(s.training ? "TRAINING SESSION" : "MAIN EVENT", W / 2 + 10, 128, 52, ui::kWhite,
             ui::Align::Center, true, 4.0f);
    ui::textShadow("VS", W / 2, 380, 180 + 20 * (1 - ease), ui::kWhite, ui::Align::Center);

    ui::textShadow(A.shortName, 120, H - 330, 110, ui::kWhite);
    ui::text("\"" + A.nickname + "\"", 126, H - 210, 36, ui::kGold);
    ui::textShadow(B.shortName, W - 120, H - 330, 110, ui::kWhite, ui::Align::Right);
    ui::text("\"" + B.nickname + "\"", W - 126, H - 210, 36, ui::kGold, ui::Align::Right);

    std::string info = s.training ? "UNTIMED  |  STATIONARY OPPONENT"
                                  : std::string("3 ROUNDS  |  ") + toString(s.difficulty);
    ui::text(info, W / 2, 600, 32, ui::kGray, ui::Align::Center, true, 4.0f);

    // tip + progress bar
    float p = std::min(1.0f, time_ / kDuration);
    ui::text("TIP", 120, H - 120, 24, ui::kRed, ui::Align::Left, true, 4.0f);
    ui::text(kTips[tip_], 190, H - 120, 26, ui::kWhite);
    DrawRectangle(120, (int)H - 70, (int)W - 240, 8, Color{50, 50, 58, 255});
    DrawRectangle(120, (int)H - 70, (int)((W - 240) * p), 8, ui::kRed);
    ui::text(p < 1 ? "LOADING" : "READY", W - 120, H - 110, 24, ui::kGray, ui::Align::Right, true, 4.0f);
}
