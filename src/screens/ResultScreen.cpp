#include "ResultScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "Match.h"
#include "UI.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
const char* kButtons[] = {"REMATCH", "FIGHTER SELECT", "MAIN MENU"};

std::string methodText(const MatchResult& r) {
    switch (r.method) {
        case FinishMethod::KO: return "KNOCKOUT";
        case FinishMethod::TKO: return "TECHNICAL KNOCKOUT";
        case FinishMethod::Submission: return "SUBMISSION";
        case FinishMethod::Decision: return "DECISION";
        case FinishMethod::Draw: return "DRAW";
        case FinishMethod::None: break;
    }
    return "NO CONTEST";
}
}  // namespace

void ResultScreen::onEnter() {
    // victory_music is optional (assets/sounds/victory_music.*); fall back to the menu track
    game_.audio().playMusic(game_.resources().exists("sounds/victory_music.mp3") ||
                                    game_.resources().exists("sounds/victory_music.ogg") ||
                                    game_.resources().exists("sounds/victory_music.wav")
                                ? "victory_music"
                                : "menu_music",
                            0.45f);
    game_.audio().play("crowd_cheer", 0.7f);
}

void ResultScreen::onExit() {
    if (rematch_ && game_.session().match) game_.session().match->restart();
}

void ResultScreen::activate(int i) {
    if (game_.screens().isTransitioning()) return;
    game_.audio().play("ui_select", 0.8f);
    switch (i) {
        case 0:
            rematch_ = true;
            game_.screens().change(ScreenId::Battle);
            break;
        case 1: game_.screens().change(ScreenId::FighterSelect); break;
        case 2: game_.screens().change(ScreenId::MainMenu); break;
        default: break;
    }
}

void ResultScreen::update(float dt) {
    time_ += dt;
    InputManager& in = game_.input();
    if (in.pressed(KEY_RIGHT) || in.pressed(KEY_D) || in.pressed(KEY_DOWN)) {
        selected_ = (selected_ + 1) % 3;
        game_.audio().play("ui_move", 0.6f);
    }
    if (in.pressed(KEY_LEFT) || in.pressed(KEY_A) || in.pressed(KEY_UP)) {
        selected_ = (selected_ + 2) % 3;
        game_.audio().play("ui_move", 0.6f);
    }
    if (in.pressed(KEY_ENTER) || in.pressed(KEY_KP_ENTER)) activate(selected_);
    if (in.pressed(KEY_ESCAPE)) activate(2);
}

void ResultScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    Match* m = game_.session().match.get();
    if (!m) return;
    const MatchResult& r = m->result();
    float W = kVirtualWidth;
    float ease = 1.0f - std::pow(1.0f - std::min(1.0f, time_ / 0.7f), 3.0f);

    // ---- winner panel (left)
    int win = r.winner;
    const Fighter& wf = m->fighter(win >= 0 ? win : 0);
    float px = 60 - (1 - ease) * 200, py = 60, pw = 640, ph = 880;
    ui::slantRect(px, py, pw, ph, 0, ui::fade(ui::kPanel, 0.9f));
    if (const Texture2D* t = game_.renderer().portrait(wf.profile())) {
        float sw = (float)t->width, sh = (float)t->height;
        float sc = std::max(pw / sw, (ph - 200) / sh);
        Rectangle src{(sw - pw / sc) * 0.5f, 0, pw / sc, (ph - 200) / sc};
        DrawTexturePro(*t, src, {px, py, pw, ph - 200}, {0, 0}, 0, win >= 0 ? WHITE : Color{130, 130, 140, 255});
    }
    DrawRectangleGradientV((int)px, (int)(py + ph - 460), (int)pw, 260, ui::fade(BLACK, 0.0f), ui::fade(BLACK, 0.95f));
    DrawRectangle((int)px, (int)(py + ph - 200), (int)pw, 200, ui::fade(BLACK, 0.95f));
    Color wc = win == 0 ? ui::kRed : win == 1 ? ui::kBlue : ui::kGray;
    ui::slantRect(px + 30, py + ph - 330, 250, 56, 16, wc);
    ui::text(win >= 0 ? "WINNER" : "DRAW", px + 160, py + ph - 324, 44, ui::kWhite, ui::Align::Center, true, 4.0f);
    if (win >= 0) {
        ui::textShadow(wf.profile().name, px + 30, py + ph - 260, 64, ui::kWhite);
        ui::text("\"" + wf.profile().nickname + "\"", px + 32, py + ph - 186, 30, ui::kGold);
    }
    ui::text("BY " + methodText(r), px + 32, py + ph - 130, 40, ui::kRed, ui::Align::Left, true, 3.0f);
    char buf[96];
    float shown = r.endTime / 60.0f * 300.0f;   // broadcast clock
    std::snprintf(buf, sizeof(buf), "ROUND %d  |  %d:%02d", r.endRound, (int)shown / 60, (int)shown % 60);
    ui::text(buf, px + 32, py + ph - 76, 28, ui::kGray, ui::Align::Left, true, 3.0f);
    if (r.method == FinishMethod::Decision || r.method == FinishMethod::Draw) {
        std::snprintf(buf, sizeof(buf), "SCORECARD %d - %d", r.score[0], r.score[1]);
        ui::text(buf, px + pw - 32, py + ph - 76, 28, ui::kGold, ui::Align::Right, true, 2.0f);
    }

    // ---- statistics (right)
    float sx = 760 + (1 - ease) * 200, sy = 60, sw = 1100;
    ui::slantRect(sx, sy, sw, 740, 0, ui::fade(ui::kPanel, 0.92f));
    DrawRectangle((int)sx, (int)sy, (int)sw, 6, ui::kRed);
    ui::textShadow("FIGHT STATISTICS", sx + sw / 2, sy + 22, 48, ui::kWhite, ui::Align::Center);
    ui::text(m->fighter(0).profile().name, sx + 40, sy + 92, 32, ui::kRed, ui::Align::Left, true);
    ui::text(m->fighter(1).profile().name, sx + sw - 40, sy + 92, 32, ui::kBlue, ui::Align::Right, true);

    const FightStatistics& a = m->stats(0);
    const FightStatistics& b = m->stats(1);
    struct Row { const char* label; double va, vb; std::string ta, tb; };
    auto fmt = [](double v, bool pct) {
        char t[32];
        std::snprintf(t, sizeof(t), pct ? "%.1f%%" : "%.0f", v);
        return std::string(t);
    };
    Row rows[] = {
        {"TOTAL STRIKES", (double)a.totalStrikes(), (double)b.totalStrikes(), "", ""},
        {"LANDED STRIKES", (double)a.landedStrikes(), (double)b.landedStrikes(), "", ""},
        {"ACCURACY", a.accuracy(), b.accuracy(), "%", "%"},
        {"HEAD STRIKES", (double)a.headStrikes(), (double)b.headStrikes(), "", ""},
        {"BODY STRIKES", (double)a.bodyStrikes(), (double)b.bodyStrikes(), "", ""},
        {"LEG STRIKES", (double)a.legStrikes(), (double)b.legStrikes(), "", ""},
        {"DAMAGE DEALT", (double)a.damageDealt(), (double)b.damageDealt(), "", ""},
        {"KNOCKDOWNS", (double)a.knockdowns(), (double)b.knockdowns(), "", ""},
        {"LONGEST COMBO", (double)a.longestCombo(), (double)b.longestCombo(), "", ""},
        {"SPECIAL MOVES", (double)a.specialMoves(), (double)b.specialMoves(), "", ""},
    };
    float ry = sy + 150;
    for (Row& row : rows) {
        bool pct = row.ta == "%";
        std::string ta = fmt(row.va, pct), tb = fmt(row.vb, pct);
        double mx = std::max({row.va, row.vb, 1e-6});
        float half = 300;
        float cx = sx + sw / 2;
        ui::text(row.label, cx, ry, 22, ui::kGray, ui::Align::Center, true, 3.0f);
        DrawRectangle((int)(cx - 40 - half), (int)ry + 32, (int)half, 8, Color{45, 45, 52, 255});
        DrawRectangle((int)(cx + 40), (int)ry + 32, (int)half, 8, Color{45, 45, 52, 255});
        float la = (float)(row.va / mx) * ease, lb = (float)(row.vb / mx) * ease;
        DrawRectangle((int)(cx - 40 - half * la), (int)ry + 32, (int)(half * la), 8, ui::kRed);
        DrawRectangle((int)(cx + 40), (int)ry + 32, (int)(half * lb), 8, ui::kBlue);
        ui::text(ta, sx + 40, ry + 8, 34, row.va >= row.vb ? ui::kWhite : ui::kGray, ui::Align::Left, true);
        ui::text(tb, sx + sw - 40, ry + 8, 34, row.vb >= row.va ? ui::kWhite : ui::kGray, ui::Align::Right, true);
        ry += 58;
    }

    // ---- buttons
    for (int i = 0; i < 3; ++i) {
        Rectangle br{sx + 10 + i * 365.0f, 840, 340, 96};
        if (game_.input().hover(br) && game_.input().mouseMoved()) selected_ = i;
        if (ui::menuButton(game_, br, kButtons[i], selected_ == i)) activate(i);
    }
    (void)W;
}
