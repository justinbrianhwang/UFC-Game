#include "LoadingScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "Match.h"
#include "Scouting.h"
#include "UI.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace {
constexpr float kDuration = 2.6f;
const char* kTips[] = {
    "Jab then Cross is the classic One-Two. Add a Hook for extra damage.",
    "Guarding reduces damage to 25 %, but it does not stop takedowns.",
    "Slip right before a punch lands for a PERFECT DODGE, then counter.",
    "Low kicks damage the legs and slow your opponent's footwork.",
    "Stamina is everything: below 20 you cannot throw heavy strikes.",
    "Hitting an opponent during their wind-up scores a COUNTER HIT (x1.3).",
    "Every fighter's special is different. Watch the cooldown meter.",
    "SIMPLE controls: mash Punch for an automatic Jab - Cross - Hook combination.",
    "SIMPLE controls: hold a direction while pressing Punch or Kick to change the technique.",
    "Win fights to level up your fighter's mastery: each level adds stamina recovery.",
    "Championship: four bouts, the last one is a five-round title fight.",
};
}  // namespace

void LoadingScreen::onEnter() {
    GameSession& s = game_.session();
    MatchConfig cfg;
    cfg.difficulty = s.difficulty;
    cfg.training = s.training();
    cfg.versus = s.versus();
    cfg.spectate = s.spectating;
    cfg.spectatorDifficulty = s.difficulty;
    cfg.adaptiveAI = game_.profile().adaptiveAI;
    cfg.ruleset = game_.profile().ruleset;
    if (s.championship() && game_.profile().championship.active() && !game_.profile().championship.isChampion()) {
        const ChampionshipBout& bout = game_.profile().championship.currentBout();
        s.cpuIndex = bout.opponent;
        s.playerIndex = game_.profile().championship.playerIndex();
        cfg.difficulty = bout.difficulty;
        cfg.rounds = bout.rounds;
    }
    // mastery growth applies to the human player against the computer only
    if (!s.versus() && !s.spectating) cfg.staminaRegenBonus[0] = game_.profile().staminaRegenBonus(s.playerIndex);
    std::random_device rd;
    // an explicit (random, nonzero) seed: play is as random as before, and the finishing highlight can re-simulate
    cfg.seed = rd() | 1u;
    s.match = std::make_unique<Match>(FighterFactory::create(s.playerIndex), FighterFactory::create(s.cpuIndex), cfg);
    s.analysis = {};
    tip_ = static_cast<int>(rd() % (sizeof(kTips) / sizeof(kTips[0])));
    game_.audio().stopMusic();
    game_.audio().play("crowd_cheer", 0.6f);
}

void LoadingScreen::update(float dt) {
    if (game_.input().back()) {
        game_.session().match.reset();
        game_.screens().change(game_.session().championship() ? ScreenId::Championship : ScreenId::FighterSelect);
        return;
    }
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
    std::string billing = s.training() ? "TRAINING SESSION" : s.versus() ? "VERSUS"
                          : s.exhibition() ? "EXHIBITION" : "MAIN EVENT";
    if (s.tournament() && s.tournamentBout >= 0) billing = std::string("TOURNAMENT ") + Tournament::stageName(s.tournamentBout);
    const ChampionshipLadder& lad = game_.profile().championship;
    const bool champBout = s.championship() && lad.active() && !lad.isChampion();
    if (champBout) billing = lad.currentBout().billing;
    ui::text(billing, W / 2 + 10, 128, 52, champBout && lad.currentBout().titleFight ? ui::kGold : ui::kWhite,
             ui::Align::Center, true, 4.0f);
    ui::textShadow("VS", W / 2, 380, 180 + 20 * (1 - ease), ui::kWhite, ui::Align::Center);

    ui::textShadow(A.shortName, 120, H - 330, 110, ui::kWhite);
    ui::text("\"" + A.nickname + "\"", 126, H - 210, 36, ui::kGold);
    ui::textShadow(B.shortName, W - 120, H - 330, 110, ui::kWhite, ui::Align::Right);
    ui::text("\"" + B.nickname + "\"", W - 126, H - 210, 36, ui::kGold, ui::Align::Right);

    std::string info = s.training() ? "UNTIMED  |  STATIONARY OPPONENT"
                       : s.versus() ? "3 ROUNDS  |  PLAYER 1 VS PLAYER 2"
                       : s.spectating ? std::string("3 ROUNDS  |  AI VS AI  |  ") + toString(s.difficulty)
                                    : std::string("3 ROUNDS  |  ") + toString(s.difficulty) +
                                          (game_.profile().adaptiveAI ? "  |  ADAPTIVE AI" : "");
    if (champBout) {
        const ChampionshipBout& b = lad.currentBout();
        info = std::to_string(b.rounds) + " ROUNDS  |  " + toString(b.difficulty) + "  |  " +
               (b.opponentRank == 0 ? std::string("VS THE CHAMPION") : "VS #" + std::to_string(b.opponentRank) + " RANKED");
    }
    ui::text(info, W / 2, 600, 32, ui::kGray, ui::Align::Center, true, 4.0f);

    // tip (or scouting report vs the computer) + progress bar
    float p = std::min(1.0f, time_ / kDuration);
    const bool scout = !s.versus() && !s.training() && !s.spectating;
    ui::text(scout ? "SCOUTING" : "TIP", 120, H - 120, 24, ui::kRed, ui::Align::Left, true, 4.0f);
    ui::text(scout ? B.shortName + ": " + scoutingReport(B.style) : std::string(kTips[tip_]), scout ? 280.0f : 190.0f,
             H - 120, 26, ui::kWhite);
    DrawRectangle(120, (int)H - 70, (int)W - 240, 8, Color{50, 50, 58, 255});
    DrawRectangle(120, (int)H - 70, (int)((W - 240) * p), 8, ui::kRed);
    ui::text(p < 1 ? "LOADING" : "READY", W - 120, H - 110, 24, ui::kGray, ui::Align::Right, true, 4.0f);
}
