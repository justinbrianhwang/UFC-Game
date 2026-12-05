#include "ChampionshipScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "Scouting.h"
#include "UI.h"
#include <algorithm>
#include <cmath>

namespace {
void drawCropped(const Texture2D& t, Rectangle dst, bool mirror, Color tint) {
    float sw = (float)t.width, sh = (float)t.height;
    float scale = std::max(dst.width / sw, dst.height / sh);
    float cw = dst.width / scale, ch = dst.height / scale;
    Rectangle src{(sw - cw) * 0.5f, 0, mirror ? -cw : cw, ch};
    DrawTexturePro(t, src, dst, {0, 0}, 0, tint);
}

const char* difficultyName(Difficulty d) {
    switch (d) {
        case Difficulty::Easy: return "EASY";
        case Difficulty::Normal: return "NORMAL";
        case Difficulty::Hard: return "HARD";
        case Difficulty::Champion: return "CHAMPION";
    }
    return "";
}
}  // namespace

void ChampionshipScreen::onEnter() {
    game_.session().match.reset();
    game_.audio().playMusic(game_.profile().championship.isChampion() ? "victory_music" : "menu_music", 0.45f);
    game_.session().mode = GameMode::Championship;
    if (game_.profile().championship.isChampion()) game_.audio().play("crowd_cheer", 0.8f);
}

const char* ChampionshipScreen::buttonLabel(int i) const {
    const bool champ = game_.profile().championship.isChampion();
    switch (i) {
        case 0: return champ ? "NEW RUN" : "FIGHT";
        case 1: return confirmAbandon_ ? "CONFIRM ABANDON" : champ ? "RECORDS" : "ABANDON RUN";
        default: return "MAIN MENU";
    }
}

void ChampionshipScreen::activate(int i) {
    if (game_.screens().isTransitioning()) return;
    game_.input().discardActions();
    ChampionshipLadder& lad = game_.profile().championship;
    GameSession& s = game_.session();
    game_.audio().play("ui_select", 0.8f);
    if (!lad.active()) {
        game_.screens().change(ScreenId::FighterSelect);
        return;
    }
    switch (i) {
        case 0:
            if (lad.isChampion()) {
                // the title is won: start a new run with a (possibly) different fighter
                s.playerIndex = lad.playerIndex();
                lad.abandon();
                game_.saveProfile();
                game_.screens().change(ScreenId::FighterSelect);
            } else {
                s.playerIndex = lad.playerIndex();
                game_.screens().change(ScreenId::Loading);
            }
            break;
        case 1:
            if (lad.isChampion()) {
                game_.screens().change(ScreenId::Records);
            } else if (!confirmAbandon_) {
                confirmAbandon_ = true;
            } else {
                lad.abandon();
                game_.saveProfile();
                game_.screens().change(ScreenId::MainMenu);
            }
            break;
        default: game_.screens().change(ScreenId::MainMenu); break;
    }
}

void ChampionshipScreen::update(float dt) {
    time_ += dt;
    InputManager& in = game_.input();
    if (!game_.profile().championship.active()) {
        // nothing to show (e.g. profile reset): go and pick a fighter
        if (!game_.screens().isTransitioning()) game_.screens().change(ScreenId::FighterSelect);
        return;
    }
    if (in.navRight() || in.navDown()) {
        selected_ = (selected_ + 1) % buttonCount();
        confirmAbandon_ = false;
        game_.audio().play("ui_move", 0.6f);
    }
    if (in.navLeft() || in.navUp()) {
        selected_ = (selected_ + buttonCount() - 1) % buttonCount();
        confirmAbandon_ = false;
        game_.audio().play("ui_move", 0.6f);
    }
    if (time_ > 0.3f && in.confirm()) activate(selected_);
    if (in.back()) {
        if (confirmAbandon_) confirmAbandon_ = false;
        else game_.screens().change(ScreenId::MainMenu);
    }
}

void ChampionshipScreen::drawBoutCard(int i, float x, float y, float w, float h) {
    const ChampionshipLadder& lad = game_.profile().championship;
    const ChampionshipBout& b = lad.bouts()[i];
    const FighterProfile& op = FighterFactory::roster()[b.opponent];
    const bool won = i < lad.stage();
    const bool next = i == lad.stage();
    const bool locked = i > lad.stage();
    float appear = std::clamp((time_ - 0.08f * i) / 0.35f, 0.0f, 1.0f);
    y += (1.0f - appear) * 40.0f;

    Color edge = b.titleFight ? ui::kGold : next ? ui::kRed : ui::kPanelLight;
    DrawRectangle((int)x + 8, (int)y + 10, (int)w, (int)h, ui::fade(BLACK, 0.55f * appear));
    DrawRectangle((int)x, (int)y, (int)w, (int)h, ui::fade(ui::kPanel, 0.95f * appear));
    float ph = h - 210;
    if (const Texture2D* t = game_.renderer().portrait(op)) {
        Color tint = locked ? Color{90, 90, 100, 255} : won ? Color{150, 150, 160, 255} : WHITE;
        drawCropped(*t, Rectangle{x, y, w, ph}, true, ui::fade(tint, appear));
    }
    DrawRectangleGradientV((int)x, (int)(y + ph - 140), (int)w, 140, ui::fade(BLACK, 0.0f), ui::fade(BLACK, 0.9f * appear));

    // rank badge
    std::string rank = b.opponentRank == 0 ? "C" : "#" + std::to_string(b.opponentRank);
    ui::slantRect(x + 14, y + 14, 86, 52, 10, b.opponentRank == 0 ? ui::kGold : ui::kBlack);
    ui::text(rank, x + 58, y + 18, 40, b.opponentRank == 0 ? ui::kBlack : ui::kWhite, ui::Align::Center, true);

    // name over the portrait
    ui::textShadow(op.shortName, x + 20, y + ph - 78, 48, ui::fade(ui::kWhite, appear));
    ui::text(op.styleName, x + 22, y + ph - 26, 20, ui::fade(ui::kGray, appear));

    // info block
    float iy = y + ph + 14;
    ui::text("BOUT " + std::to_string(i + 1), x + 20, iy, 20, ui::kGray, ui::Align::Left, true, 4.0f);
    ui::text(b.billing, x + 20, iy + 26, 30, b.titleFight ? ui::kGold : ui::kWhite, ui::Align::Left, true);
    std::string info = std::to_string(b.rounds) + " ROUNDS  |  " + difficultyName(b.difficulty);
    ui::text(info, x + 20, iy + 64, 22, ui::kGray, ui::Align::Left, true);
    if (!won) ui::text(scoutingReport(op.style), x + 20, iy + 98, 19, ui::kGold, ui::Align::Left);

    // state ribbon
    float ry = y + h - 62;
    if (won) {
        DrawRectangle((int)x, (int)ry, (int)w, 62, ui::fade(ui::kGreen, 0.85f));
        ui::text("WON", x + w / 2, ry + 12, 40, ui::kBlack, ui::Align::Center, true, 4.0f);
    } else if (next) {
        float pulse = 0.75f + 0.25f * std::sin(time_ * 5.0f);
        DrawRectangle((int)x, (int)ry, (int)w, 62, ui::fade(ui::kRed, pulse));
        ui::text(lad.losses() > 0 ? "RETRY" : "NEXT FIGHT", x + w / 2, ry + 12, 40, ui::kWhite, ui::Align::Center,
                 true, 4.0f);
    } else {
        DrawRectangle((int)x, (int)ry, (int)w, 62, Color{24, 24, 28, 255});
        ui::text("LOCKED", x + w / 2, ry + 16, 32, ui::kDim, ui::Align::Center, true, 4.0f);
    }
    DrawRectangleLinesEx(Rectangle{x, y, w, h}, next || b.titleFight ? 4.0f : 2.0f, ui::fade(edge, appear));
}

void ChampionshipScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const ChampionshipLadder& lad = game_.profile().championship;
    if (!lad.active()) return;
    const float W = kVirtualWidth, H = kVirtualHeight;
    const FighterProfile& me = FighterFactory::roster()[lad.playerIndex()];
    const PlayerProfile& pr = game_.profile();

    // ---- player panel (left)
    float px = 40, py = 150, pw = 520, ph = 650;
    DrawCircleGradient((int)(px + pw / 2), (int)(py + ph * 0.4f), 360, ui::fade(ui::kRed, 0.25f), ui::fade(ui::kRed, 0.0f));
    if (const Texture2D* t = game_.renderer().portrait(me)) drawCropped(*t, Rectangle{px, py, pw, ph}, false, WHITE);
    DrawRectangleGradientV((int)px, (int)(py + ph - 360), (int)pw, 200, ui::fade(BLACK, 0.0f), ui::fade(BLACK, 0.9f));
    DrawRectangle((int)px, (int)(py + ph - 160), (int)pw, 160, ui::fade(BLACK, 0.9f));
    ui::slantRect(px + 24, py + ph - 196, 200, 34, 10, ui::kRed);
    ui::text("YOUR FIGHTER", px + 126, py + ph - 191, 22, ui::kWhite, ui::Align::Center, true, 3.0f);
    ui::textShadow(me.name, px + 24, py + ph - 148, 54, ui::kWhite);
    int lv = pr.level(lad.playerIndex());
    ui::text("LV " + std::to_string(lv) + "  " + PlayerProfile::rankName(lv), px + 26, py + ph - 86, 28, ui::kGold,
             ui::Align::Left, true);
    std::string rec = "CAMPAIGN LOSSES: " + std::to_string(lad.losses()) + "   |   BASE: " + difficultyName(lad.baseDifficulty());
    ui::text(rec, px + 26, py + ph - 46, 22, ui::kGray, ui::Align::Left, true);

    // ---- road to the title (four bout cards)
    float cx = 600, cy = 150, cw = 305, ch = 650, gap = 20;
    for (int i = 0; i < ChampionshipLadder::kBouts; ++i) drawBoutCard(i, cx + i * (cw + gap), cy, cw, ch);
    // connector arrows between cards
    for (int i = 0; i < ChampionshipLadder::kBouts - 1; ++i) {
        float ax = cx + (i + 1) * (cw + gap) - gap / 2, ay = cy + ch * 0.45f;
        DrawTriangle({ax - 9, ay - 14}, {ax - 9, ay + 14}, {ax + 9, ay}, i < lad.stage() ? ui::kGreen : ui::kGray);
    }

    // ---- header
    DrawRectangle(0, 0, (int)W, 120, ui::fade(BLACK, 0.85f));
    DrawRectangle(0, 118, (int)W, 3, ui::kGold);
    ui::textShadow(lad.isChampion() ? "UNDISPUTED CHAMPION" : "ROAD TO THE TITLE", 60, 28, 64,
                   lad.isChampion() ? ui::kGold : ui::kWhite);
    ui::text("CHAMPIONSHIP MODE", 64, 92, 20, ui::kGold, ui::Align::Left, true, 4.0f);
    std::string progress = lad.isChampion() ? "4 / 4 BOUTS WON"
                                            : "BOUT " + std::to_string(lad.stage() + 1) + " OF 4";
    ui::text(progress, W - 60, 46, 40, ui::kWhite, ui::Align::Right, true, 3.0f);

    // ---- champion celebration overlay
    if (lad.isChampion()) {
        float a = std::min(1.0f, time_ / 0.6f);
        float bx = cx, by = cy + 150, bw = 4 * cw + 3 * gap, bh = 300;
        DrawRectangle((int)bx, (int)by, (int)bw, (int)bh, ui::fade(BLACK, 0.82f * a));
        DrawRectangle((int)bx, (int)by, (int)bw, 6, ui::fade(ui::kGold, a));
        DrawRectangle((int)bx, (int)(by + bh - 6), (int)bw, 6, ui::fade(ui::kGold, a));
        float s = 1.25f - 0.25f * a;
        ui::textShadow("AND NEW", bx + bw / 2, by + 34, 44 * s, ui::fade(ui::kWhite, a), ui::Align::Center);
        ui::textShadow("CHAMPION OF THE WORLD", bx + bw / 2, by + 96, 96 * s, ui::fade(ui::kGold, a), ui::Align::Center);
        int titles = pr.career(lad.playerIndex()).titles;
        ui::text(me.name + "  |  TITLES WON WITH THIS FIGHTER: " + std::to_string(titles), bx + bw / 2, by + 222, 28,
                 ui::fade(ui::kWhite, a), ui::Align::Center, true, 2.0f);
        // falling gold confetti
        for (int i = 0; i < 70; ++i) {
            float fx = std::fmod(i * 137.5f + 40.0f, W);
            float fy = std::fmod(time_ * (90.0f + (i % 7) * 25.0f) + i * 53.0f, H + 40.0f) - 20.0f;
            float sw = 6.0f + (i % 3) * 3.0f;
            DrawRectanglePro(Rectangle{fx, fy, sw, sw * 0.5f}, {sw / 2, sw / 4}, time_ * 120.0f + i * 31.0f,
                             ui::fade(i % 4 == 0 ? ui::kWhite : ui::kGold, 0.85f));
        }
    }

    // ---- buttons
    for (int i = 0; i < buttonCount(); ++i) {
        Rectangle r{600 + i * 430.0f, 846, 400, 96};
        if (game_.input().hover(r) && game_.input().mouseMoved() && selected_ != i) {
            selected_ = i;
            confirmAbandon_ = false;
        }
        if (ui::menuButton(game_, r, buttonLabel(i), selected_ == i)) activate(i);
    }
    if (confirmAbandon_)
        ui::text("Press again to give up this run. Your record and mastery are kept.", 600, 956, 24, ui::kGold);

    // ---- footer
    DrawRectangle(0, (int)H - 50, (int)W, 50, ui::fade(BLACK, 0.85f));
    ui::keyCap(60, H - 44, "ENTER", 34);
    ui::text("SELECT", 170, H - 40, 22, ui::kGray);
    ui::keyCap(290, H - 44, "ESC", 34);
    ui::text("MAIN MENU", 370, H - 40, 22, ui::kGray);
}
