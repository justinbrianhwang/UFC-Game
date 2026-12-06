#include "TournamentScreen.h"
#include "FightEnv.h"
#include "FighterFactory.h"
#include "Game.h"
#include "UI.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace {
const char* kLevels[] = {"EASY", "NORMAL", "HARD", "CHAMPION"};

const char* methodShort(FinishMethod m) {
    switch (m) {
        case FinishMethod::KO: return "KO";
        case FinishMethod::TKO: return "TKO";
        case FinishMethod::Submission: return "SUB";
        case FinishMethod::Decision: return "DEC";
        case FinishMethod::Draw: return "DEC";
        case FinishMethod::None: break;
    }
    return "-";
}

void drawCropped(const Texture2D& t, Rectangle dst, bool mirror, Color tint) {
    float sw = (float)t.width, sh = (float)t.height;
    float scale = std::max(dst.width / sw, dst.height / sh);
    float cw = dst.width / scale, ch = dst.height / scale;
    Rectangle src{(sw - cw) * 0.5f, 0, mirror ? -cw : cw, ch};
    DrawTexturePro(t, src, dst, {0, 0}, 0, tint);
}

int rating(int i) {
    const auto& s = FighterFactory::roster()[i].stats;
    return s.power + s.speed + s.stamina + s.defense + s.grappling;
}
}  // namespace

void TournamentScreen::onEnter() {
    game_.audio().playMusic("menu_music", 0.45f);
    GameSession& s = game_.session();
    s.mode = GameMode::Tournament;
    s.spectating = false;
    s.match.reset();
    view_ = game_.profile().tournament.active() ? View::Bracket : View::Setup;
    if (game_.profile().tournament.finished()) game_.audio().play("crowd_cheer", 0.7f);
}

// ------------------------------------------------------------------ actions
int TournamentScreen::buttonCount() const {
    if (view_ == View::Setup) return 3;
    if (view_ == View::SpectateLevel) return 4;
    return 4;
}

std::string TournamentScreen::buttonLabel(int i) const {
    const Tournament& t = game_.profile().tournament;
    if (t.finished()) {
        static const char* done[] = {"NEW TOURNAMENT", "RECORDS", "MAIN MENU", ""};
        return done[i];
    }
    const int cb = t.currentBout();
    const bool mine = t.playerInBout(cb);
    switch (i) {
        case 0: return mine ? "FIGHT" : "WATCH";
        case 1: return mine ? "RECORDS" : t.spectator() || t.playerEliminated() ? "SIMULATE" : "SIM TO MY BOUT";
        case 2: return confirmAbandon_ ? "CONFIRM ABANDON" : "ABANDON";
        default: return "MAIN MENU";
    }
}

void TournamentScreen::activateSetup(int i) {
    game_.audio().play("ui_select", 0.8f);
    if (view_ == View::SpectateLevel) {
        level_ = i;
        std::random_device rd;
        game_.profile().tournament = Tournament(-1, static_cast<Difficulty>(level_), rd());
        game_.saveProfile();
        view_ = View::Bracket;
        selected_ = 0;
        return;
    }
    switch (i) {
        case 0: game_.screens().change(ScreenId::FighterSelect); break;   // pick a fighter + difficulty
        case 1:
            view_ = View::SpectateLevel;
            selected_ = level_;
            break;
        default: game_.screens().change(ScreenId::MainMenu); break;
    }
}

void TournamentScreen::startBout(bool watch) {
    Tournament& t = game_.profile().tournament;
    const int cb = t.currentBout();
    if (cb < 0) return;
    const TournamentMatch& m = t.bouts()[cb];
    GameSession& s = game_.session();
    s.mode = GameMode::Tournament;
    s.tournamentBout = cb;
    s.difficulty = t.difficulty();
    if (!watch && t.playerInBout(cb)) {
        s.playerIndex = t.playerFighter();
        s.cpuIndex = m.a == t.playerFighter() ? m.b : m.a;
        s.spectating = false;
    } else {
        s.playerIndex = m.a;
        s.cpuIndex = m.b;
        s.spectating = true;
    }
    game_.screens().change(ScreenId::Loading);
}

void TournamentScreen::simulateCurrent() {
    Tournament& t = game_.profile().tournament;
    const int cb = t.currentBout();
    if (cb < 0 || t.playerInBout(cb)) return;
    const TournamentMatch& m = t.bouts()[cb];
    BoutResult r;
    // a tournament needs a winner: re-run a drawn simulation with the next seed
    for (unsigned k = 0; k < 4; ++k) {
        r = simulateBout(m.a, m.b, t.difficulty(), t.difficulty(), t.seed() * 31u + cb * 7u + k,
                         game_.profile().adaptiveAI);
        if (r.winnerSide >= 0) break;
    }
    int winner = r.winnerSide == 0 ? m.a : r.winnerSide == 1 ? m.b : (rating(m.a) >= rating(m.b) ? m.a : m.b);
    FinishMethod method = r.winnerSide >= 0 ? r.method : FinishMethod::Decision;
    const int a = m.a, b = m.b;
    t.record(cb, winner, method, r.round, true);
    const auto& R = FighterFactory::roster();
    lastResult_ = R[winner].shortName + " def. " + R[winner == a ? b : a].shortName + "  |  " + methodShort(method) +
                  " R" + std::to_string(r.round) + "  (simulated)";
    lastResultTimer_ = 4.0f;
    game_.audio().play("bell", 0.6f);
    game_.saveProfile();
}

void TournamentScreen::simulateUntilPlayer() {
    Tournament& t = game_.profile().tournament;
    int guard = 0;
    while (t.currentBout() >= 0 && !t.playerInBout(t.currentBout()) && guard++ < Tournament::kBouts) simulateCurrent();
}

void TournamentScreen::activateBracket(int i) {
    Tournament& t = game_.profile().tournament;
    game_.audio().play("ui_select", 0.8f);
    if (t.finished()) {
        switch (i) {
            case 0:
                t.abandon();
                game_.saveProfile();
                view_ = View::Setup;
                selected_ = 0;
                break;
            case 1: game_.screens().change(ScreenId::Records); break;
            default: game_.screens().change(ScreenId::MainMenu); break;
        }
        return;
    }
    const int cb = t.currentBout();
    const bool mine = t.playerInBout(cb);
    switch (i) {
        case 0: startBout(!mine); break;
        case 1:
            if (mine) game_.screens().change(ScreenId::Records);
            else if (t.spectator() || t.playerEliminated()) simulateCurrent();
            else simulateUntilPlayer();
            break;
        case 2:
            if (!confirmAbandon_) {
                confirmAbandon_ = true;
            } else {
                t.abandon();
                game_.saveProfile();
                confirmAbandon_ = false;
                view_ = View::Setup;
                selected_ = 0;
            }
            break;
        default: game_.screens().change(ScreenId::MainMenu); break;
    }
}

void TournamentScreen::update(float dt) {
    time_ += dt;
    lastResultTimer_ = std::max(0.0f, lastResultTimer_ - dt);
    InputManager& in = game_.input();
    const int n = buttonCount();
    if (in.navRight() || in.navDown()) {
        selected_ = (selected_ + 1) % n;
        confirmAbandon_ = false;
        game_.audio().play("ui_move", 0.6f);
    }
    if (in.navLeft() || in.navUp()) {
        selected_ = (selected_ + n - 1) % n;
        confirmAbandon_ = false;
        game_.audio().play("ui_move", 0.6f);
    }
    if (time_ > 0.3f && in.confirm() && !game_.screens().isTransitioning()) {
        if (view_ == View::Bracket) activateBracket(selected_);
        else activateSetup(selected_);
    }
    if (in.back()) {
        if (confirmAbandon_) confirmAbandon_ = false;
        else if (view_ == View::SpectateLevel) view_ = View::Setup;
        else game_.screens().change(ScreenId::MainMenu);
    }
}

// ------------------------------------------------------------------ drawing
void TournamentScreen::drawSetup() {
    const float W = kVirtualWidth;
    InputManager& in = game_.input();
    ui::textShadow("ONE NIGHT. EIGHT FIGHTERS.", W / 2, 200, 84, ui::kWhite, ui::Align::Center);
    ui::text("QUARTER-FINALS  >  SEMI-FINALS  >  FINAL", W / 2, 310, 30, ui::kGold, ui::Align::Center, true, 4.0f);
    // roster strip
    const auto& R = FighterFactory::roster();
    float cw = 190, gap = 14, x0 = (W - (8 * cw + 7 * gap)) / 2;
    for (int i = 0; i < 8; ++i) {
        Rectangle r{x0 + i * (cw + gap), 380, cw, 230};
        DrawRectangleRec(r, ui::kPanelLight);
        if (const Texture2D* t = game_.renderer().portrait(R[i])) drawCropped(*t, {r.x, r.y, r.width, r.height - 44}, false, WHITE);
        DrawRectangle((int)r.x, (int)(r.y + r.height - 44), (int)r.width, 44, Color{24, 24, 28, 255});
        ui::text(R[i].shortName, r.x + r.width / 2, r.y + r.height - 40, 26, ui::kWhite, ui::Align::Center, true);
    }
    if (view_ == View::Setup) {
        const char* labels[] = {"ENTER THE TOURNAMENT", "WATCH AS SPECTATOR", "MAIN MENU"};
        const char* subs[] = {"Pick your fighter and difficulty - win three fights",
                              "AI vs AI bracket: watch or simulate every bout", "Back"};
        for (int i = 0; i < 3; ++i) {
            Rectangle r{W / 2 - 450, 660 + i * 112.0f, 900, 96};
            if (in.hover(r) && in.mouseMoved()) selected_ = i;
            if (ui::menuButton(game_, r, labels[i], selected_ == i, subs[i])) activateSetup(i);
        }
    } else {
        ui::text("AI LEVEL FOR EVERY BOUT", W / 2, 650, 30, ui::kWhite, ui::Align::Center, true, 4.0f);
        for (int i = 0; i < 4; ++i) {
            Rectangle r{W / 2 - 860 + i * 435.0f, 720, 410, 96};
            if (in.hover(r) && in.mouseMoved()) selected_ = i;
            if (ui::menuButton(game_, r, kLevels[i], selected_ == i)) activateSetup(i);
        }
    }
}

void TournamentScreen::drawFighterRow(int f, float x, float y, float w, float h, bool winner, bool loser) {
    DrawRectangle((int)x, (int)y, (int)w, (int)h, winner ? Color{40, 40, 46, 255} : Color{26, 26, 30, 255});
    if (f < 0) {
        ui::text("TBD", x + 80, y + h / 2 - 13, 26, ui::kDim, ui::Align::Left, true, 3.0f);
        return;
    }
    const FighterProfile& p = FighterFactory::roster()[f];
    if (const Texture2D* t = game_.renderer().portrait(p))
        drawCropped(*t, {x, y, h, h}, false, loser ? Color{90, 90, 100, 255} : WHITE);
    const Tournament& tour = game_.profile().tournament;
    const bool me = f == tour.playerFighter();
    ui::text(p.shortName, x + h + 14, y + h / 2 - 15, 30, loser ? ui::kDim : ui::kWhite, ui::Align::Left, true);
    if (me) ui::text("YOU", x + w - 14, y + h / 2 - 12, 22, ui::kRed, ui::Align::Right, true, 2.0f);
    if (winner) DrawRectangle((int)(x + w - 6), (int)y, 6, (int)h, ui::kGold);
}

void TournamentScreen::drawBoutCard(int bout, float x, float y, float w, float h) {
    const Tournament& t = game_.profile().tournament;
    const TournamentMatch& m = t.bouts()[bout];
    const bool current = bout == t.currentBout();
    const float rh = (h - 6) / 2;
    drawFighterRow(m.a, x, y, w, rh, m.played && m.winner == m.a, m.played && m.winner != m.a);
    drawFighterRow(m.b, x, y + rh + 6, w, rh, m.played && m.winner == m.b, m.played && m.winner != m.b);
    if (m.played) {
        std::string res = std::string(methodShort(m.method)) + " R" + std::to_string(m.round) + (m.simulated ? "  SIM" : "");
        ui::text(res, x + w, y - 26, 20, ui::kGray, ui::Align::Right, true, 1.5f);
    }
    if (current) {
        float pulse = 0.6f + 0.4f * std::sin(time_ * 5.0f);
        DrawRectangleLinesEx(Rectangle{x - 4, y - 4, w + 8, h + 8}, 4, ui::fade(ui::kRed, pulse));
        ui::text(t.playerInBout(bout) ? "YOUR BOUT" : "NEXT BOUT", x, y - 26, 20, ui::kRed, ui::Align::Left, true, 3.0f);
    }
}

void TournamentScreen::drawBracket() {
    const Tournament& t = game_.profile().tournament;
    const float W = kVirtualWidth;
    // columns: QF (0-3), SF (4-5), F (6)
    const float cw = 420, ch = 136;
    const float qx = 60, sx = 560, fx = 1060, chx = 1520;
    const float qy[] = {186, 350, 514, 678};
    const float sy[] = {268, 596};
    const float fy = 432;
    ui::text("QUARTER-FINALS", qx, 128, 22, ui::kGray, ui::Align::Left, true, 4.0f);
    ui::text("SEMI-FINALS", sx, 128, 22, ui::kGray, ui::Align::Left, true, 4.0f);
    ui::text("FINAL", fx, 128, 22, ui::kGold, ui::Align::Left, true, 4.0f);
    // connectors
    Color line = ui::fade(ui::kWhite, 0.25f);
    for (int i = 0; i < 4; ++i) {
        float y0 = qy[i] + ch / 2, ty = sy[i / 2] + ch / 2;
        DrawLineEx({qx + cw, y0}, {qx + cw + 40, y0}, 3, line);
        DrawLineEx({qx + cw + 40, y0}, {qx + cw + 40, ty}, 3, line);
        DrawLineEx({qx + cw + 40, ty}, {sx, ty}, 3, line);
    }
    for (int i = 0; i < 2; ++i) {
        float y0 = sy[i] + ch / 2, ty = fy + ch / 2;
        DrawLineEx({sx + cw, y0}, {sx + cw + 40, y0}, 3, line);
        DrawLineEx({sx + cw + 40, y0}, {sx + cw + 40, ty}, 3, line);
        DrawLineEx({sx + cw + 40, ty}, {fx, ty}, 3, line);
    }
    DrawLineEx({fx + cw, fy + ch / 2}, {chx, fy + ch / 2}, 3, line);
    for (int i = 0; i < 4; ++i) drawBoutCard(i, qx, qy[i], cw, ch);
    for (int i = 0; i < 2; ++i) drawBoutCard(4 + i, sx, sy[i], cw, ch);
    drawBoutCard(6, fx, fy, cw, ch);

    // champion slot
    const int champ = t.champion();
    Rectangle cr{chx, 300, 340, 390};
    DrawRectangleRec(cr, ui::fade(ui::kPanel, 0.95f));
    DrawRectangleLinesEx(cr, 3, ui::kGold);
    ui::text("CHAMPION", cr.x + cr.width / 2, cr.y + 14, 28, ui::kGold, ui::Align::Center, true, 4.0f);
    if (champ >= 0) {
        const FighterProfile& p = FighterFactory::roster()[champ];
        if (const Texture2D* tex = game_.renderer().portrait(p)) drawCropped(*tex, {cr.x + 20, cr.y + 56, 300, 250}, false, WHITE);
        ui::textShadow(p.shortName, cr.x + cr.width / 2, cr.y + 318, 46, ui::kWhite, ui::Align::Center);
    } else {
        ui::text("?", cr.x + cr.width / 2, cr.y + 120, 160, ui::fade(ui::kWhite, 0.12f), ui::Align::Center, true);
    }

    // status line
    std::string status;
    if (t.finished()) {
        status = champ == t.playerFighter() && champ >= 0 ? "YOU WON THE TOURNAMENT!" : FighterFactory::roster()[champ].shortName + " WINS THE TOURNAMENT";
    } else if (!t.spectator() && t.playerEliminated()) {
        status = "ELIMINATED - WATCH OR SIMULATE THE REST";
    } else {
        int cb = t.currentBout();
        status = std::string(Tournament::stageName(cb)) + (t.playerInBout(cb) ? "  |  YOUR FIGHT IS NEXT" : "");
    }
    ui::text(status, W / 2, 830, 34, t.finished() ? ui::kGold : ui::kWhite, ui::Align::Center, true, 2.0f);
    if (lastResultTimer_ > 0)
        ui::text(lastResult_, W / 2, 790, 24, ui::fade(ui::kGold, std::min(1.0f, lastResultTimer_)), ui::Align::Center, true);

    // buttons
    InputManager& in = game_.input();
    for (int i = 0; i < buttonCount(); ++i) {
        std::string label = buttonLabel(i);
        if (label.empty()) continue;
        Rectangle r{60 + i * 450.0f, 890, 420, 90};
        if (in.hover(r) && in.mouseMoved() && selected_ != i) {
            selected_ = i;
            confirmAbandon_ = false;
        }
        if (ui::menuButton(game_, r, label, selected_ == i)) activateBracket(i);
    }

    // confetti for the champion
    if (t.finished()) {
        for (int i = 0; i < 50; ++i) {
            float px = std::fmod(i * 151.3f + 70.0f, W);
            float py = std::fmod(time_ * (80.0f + (i % 5) * 30.0f) + i * 41.0f, 1100.0f) - 20.0f;
            DrawRectanglePro(Rectangle{px, py, 10, 5}, {5, 2.5f}, time_ * 140.0f + i * 23.0f,
                             ui::fade(i % 3 == 0 ? ui::kWhite : ui::kGold, 0.8f));
        }
    }
}

void TournamentScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const float W = kVirtualWidth, H = kVirtualHeight;
    const Tournament& t = game_.profile().tournament;
    if (view_ == View::Bracket && t.active()) drawBracket();
    else drawSetup();

    DrawRectangle(0, 0, (int)W, 120, ui::fade(BLACK, 0.85f));
    DrawRectangle(0, 118, (int)W, 3, ui::kGold);
    ui::textShadow("TOURNAMENT", 60, 28, 64, ui::kWhite);
    std::string sub = "8-MAN SINGLE ELIMINATION";
    if (t.active() && view_ == View::Bracket)
        sub += t.spectator() ? "  |  SPECTATOR" : "  |  YOU: " + FighterFactory::roster()[t.playerFighter()].shortName;
    if (t.active() && view_ == View::Bracket) sub += std::string("  |  AI ") + kLevels[static_cast<int>(t.difficulty())];
    ui::text(sub, 64, 92, 20, ui::kGold, ui::Align::Left, true, 4.0f);

    DrawRectangle(0, (int)H - 50, (int)W, 50, ui::fade(BLACK, 0.85f));
    ui::keyCap(60, H - 44, "A/D", 34);
    ui::text("SELECT", 140, H - 40, 22, ui::kGray);
    ui::keyCap(260, H - 44, "ENTER", 34);
    ui::text("CONFIRM", 370, H - 40, 22, ui::kGray);
    ui::keyCap(500, H - 44, "ESC", 34);
    ui::text("BACK", 580, H - 40, 22, ui::kGray);
}
