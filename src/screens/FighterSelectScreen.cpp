#include "FighterSelectScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "UI.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace {
constexpr float kCardW = 196, kCardH = 236, kCardGap = 18, kCardsY = 776;

struct DiffInfo { Difficulty d; const char* name; const char* desc; };
const DiffInfo kDiffs[] = {
    {Difficulty::Easy, "EASY", "Slow reactions, rarely defends. Learn the controls."},
    {Difficulty::Normal, "NORMAL", "Reads your attacks sometimes and mixes in combinations."},
    {Difficulty::Hard, "HARD", "Fast reactions, smart counters, punishes whiffed strikes."},
    {Difficulty::Champion, "CHAMPION", "Near-instant reads. Defends and counters like a champ."},
};

void drawCropped(const Texture2D& t, Rectangle dst, bool mirror, Color tint, float focusY = 0.0f) {
    float sw = (float)t.width, sh = (float)t.height;
    float scale = std::max(dst.width / sw, dst.height / sh);
    float cw = dst.width / scale, ch = dst.height / scale;
    float sy = std::clamp(focusY * sh, 0.0f, sh - ch);
    Rectangle src{(sw - cw) * 0.5f, sy, mirror ? -cw : cw, ch};
    DrawTexturePro(t, src, dst, {0, 0}, 0, tint);
}
}  // namespace

void FighterSelectScreen::onEnter() {
    GameSession& s = game_.session();
    player_ = s.playerIndex;
    opponent_ = s.cpuIndex;
    difficulty_ = static_cast<int>(s.difficulty);
    cursor_ = player_;
    step_ = Step::Player;
    game_.audio().playMusic("menu_music", 0.45f);
}

// Championship and tournament use the 8 built-in fighters (records exist only for them); exhibition, versus
// and training also offer custom fictional fighters loaded from custom_fighters/.
int FighterSelectScreen::selectable() const {
    const auto& s = game_.session();
    return s.championship() || s.tournament() ? FighterFactory::builtinCount() : FighterFactory::count();
}

void FighterSelectScreen::moveCursor(int delta) {
    int n = selectable();
    cursor_ = (cursor_ + delta + n) % n;
    game_.audio().play("ui_move", 0.6f);
}

void FighterSelectScreen::confirm() {
    game_.input().discardActions();
    game_.audio().play("ui_select", 0.9f);
    lockAnim_ = 1.0f;
    stepAnim_ = 0.0f;
    GameSession& s = game_.session();
    switch (step_) {
        case Step::Player:
            player_ = cursor_;
            if (s.championship() || s.tournament()) {
                step_ = Step::Difficulty;     // opponents come from the ladder / bracket
            } else {
                step_ = Step::Opponent;
                cursor_ = opponent_;
            }
            break;
        case Step::Opponent:
            opponent_ = cursor_;
            if (s.training() || s.versus()) {
                s.playerIndex = player_;
                s.cpuIndex = opponent_;
                game_.screens().change(ScreenId::Loading);
            } else {
                step_ = Step::Difficulty;
            }
            break;
        case Step::Difficulty:
            s.playerIndex = player_;
            s.difficulty = static_cast<Difficulty>(difficulty_);
            if (s.championship()) {
                std::random_device rd;
                game_.profile().championship = ChampionshipLadder(player_, s.difficulty, rd());
                game_.saveProfile();
                game_.screens().change(ScreenId::Championship);
            } else if (s.tournament()) {
                std::random_device rd;
                game_.profile().tournament = Tournament(player_, s.difficulty, rd());
                game_.saveProfile();
                game_.screens().change(ScreenId::Tournament);
            } else {
                s.cpuIndex = opponent_;
                s.spectating = s.exhibition();
                game_.screens().change(ScreenId::Loading);
            }
            break;
    }
}

void FighterSelectScreen::back() {
    game_.input().discardActions();
    game_.audio().play("ui_move", 0.6f);
    stepAnim_ = 0.0f;
    switch (step_) {
        case Step::Player: game_.screens().change(ScreenId::MainMenu); break;
        case Step::Opponent:
            step_ = Step::Player;
            cursor_ = player_;
            break;
        case Step::Difficulty:
            if (game_.session().championship() || game_.session().tournament()) {
                step_ = Step::Player;
                cursor_ = player_;
            } else {
                step_ = Step::Opponent;
                cursor_ = opponent_;
            }
            break;
    }
}

void FighterSelectScreen::update(float dt) {
    time_ += dt;
    lockAnim_ = std::max(0.0f, lockAnim_ - dt * 2.5f);
    stepAnim_ = std::min(1.0f, stepAnim_ + dt * 4.0f);
    InputManager& in = game_.input();

    if (in.back()) {
        back();
        return;
    }
    if (step_ == Step::Difficulty) {
        if (in.navUp()) {
            difficulty_ = (difficulty_ + 3) % 4;
            game_.audio().play("ui_move", 0.6f);
        }
        if (in.navDown()) {
            difficulty_ = (difficulty_ + 1) % 4;
            game_.audio().play("ui_move", 0.6f);
        }
    } else {
        if (in.navRight()) moveCursor(1);
        if (in.navLeft()) moveCursor(-1);
        if (in.navDown() || in.navUp()) moveCursor(4);
    }
    if (in.confirm() && !game_.screens().isTransitioning()) confirm();
}

void FighterSelectScreen::drawCorner(int idx, bool left, bool locked, float appear) {
    const FighterProfile& p = FighterFactory::roster()[idx];
    const Texture2D* t = game_.renderer().portrait(p);
    float w = 560, h = 600;
    float slide = (1.0f - appear) * 80.0f;
    float x = left ? 40 - slide : kVirtualWidth - 40 - w + slide;
    float y = 150;
    Color corner = left ? ui::kRed : ui::kBlue;

    // corner color glow behind the fighter
    DrawCircleGradient((int)(x + w / 2), (int)(y + h * 0.45f), 380, ui::fade(corner, 0.28f),
                       ui::fade(corner, 0.0f));
    if (t) drawCropped(*t, Rectangle{x, y, w, h}, !left, ui::fade(WHITE, appear));
    DrawRectangleGradientV((int)x, (int)(y + h - 240), (int)w, 241, ui::fade(BLACK, 0.0f),
                           ui::fade(BLACK, 0.95f));
    if (lockAnim_ > 0 && locked)
        DrawRectangle((int)x, (int)y, (int)w, (int)h, ui::fade(WHITE, lockAnim_ * 0.35f));

    // name plate
    float ny = y + h - 150;
    float ax = left ? x + 24 : x + w - 24;
    ui::Align al = left ? ui::Align::Left : ui::Align::Right;
    const bool vs = game_.session().versus();
    const bool exh = game_.session().exhibition();
    const char* cornerLabel = left ? (vs ? "PLAYER 1  |  RED CORNER" : exh ? "AI  |  RED CORNER" : "RED CORNER")
                                   : (vs ? "PLAYER 2  |  BLUE CORNER" : exh ? "AI  |  BLUE CORNER" : "BLUE CORNER");
    ui::text(cornerLabel, ax, ny, 22, corner, al, true, 5.0f);
    // fighter mastery (single-player modes only)
    if (left && !vs && !exh && !game_.session().training()) {
        const PlayerProfile& pr = game_.profile();
        std::string lv = "LV " + std::to_string(pr.level(idx)) + "  " + PlayerProfile::rankName(pr.level(idx));
        ui::text(lv, ax, ny - 34, 22, ui::kGold, al, true, 3.0f);
    }
    ui::textShadow(p.name, ax, ny + 26, 58, ui::kWhite, al);
    ui::text("\"" + p.nickname + "\"", ax, ny + 90, 28, ui::kGold, al, false);
    ui::text(p.country + "  |  " + p.styleName, ax, ny + 126, 22, ui::kGray, al);
    if (locked) {
        float bx = left ? x + w - 170 : x + 20;
        ui::slantRect(bx, y + 18, 150, 40, 10, corner);
        ui::text("LOCKED IN", bx + 80, y + 24, 24, ui::kWhite, ui::Align::Center, true, 2.0f);
    }
}

void FighterSelectScreen::drawTaleOfTheTape(int a, int b) {
    const auto& R = FighterFactory::roster();
    const FighterProfile& A = R[a];
    const FighterProfile& B = R[b];
    float cx = kVirtualWidth * 0.5f, y = 170;
    ui::slantRect(cx - 330, y - 10, 660, 560, 0, ui::fade(ui::kPanel, 0.9f));
    DrawRectangle((int)(cx - 330), (int)(y - 10), 660, 6, ui::kRed);
    ui::text("TALE OF THE TAPE", cx, y + 12, 34, ui::kWhite, ui::Align::Center, true, 4.0f);

    struct Row { const char* label; int va; int vb; };
    Row rows[] = {
        {"POWER", A.stats.power, B.stats.power},
        {"SPEED", A.stats.speed, B.stats.speed},
        {"STAMINA", A.stats.stamina, B.stats.stamina},
        {"DEFENSE", A.stats.defense, B.stats.defense},
        {"GRAPPLING", A.stats.grappling, B.stats.grappling},
    };
    float ry = y + 76;
    for (const Row& r : rows) {
        ui::text(r.label, cx, ry, 22, ui::kGray, ui::Align::Center, true, 4.0f);
        float bw = 230;
        // left bar grows toward the centre from the left, right bar mirrors it
        float la = r.va / 100.0f, lb = r.vb / 100.0f;
        DrawRectangle((int)(cx - 70 - bw), (int)ry + 34, (int)bw, 10, Color{45, 45, 52, 255});
        DrawRectangle((int)(cx - 70 - bw * la), (int)ry + 34, (int)(bw * la), 10,
                      r.va >= r.vb ? ui::kRed : ui::fade(ui::kRed, 0.45f));
        DrawRectangle((int)(cx + 70), (int)ry + 34, (int)bw, 10, Color{45, 45, 52, 255});
        DrawRectangle((int)(cx + 70), (int)ry + 34, (int)(bw * lb), 10,
                      r.vb >= r.va ? ui::kBlue : ui::fade(ui::kBlue, 0.45f));
        ui::text(std::to_string(r.va), cx - 40, ry + 22, 36, r.va >= r.vb ? ui::kWhite : ui::kGray,
                 ui::Align::Right, true);
        ui::text(std::to_string(r.vb), cx + 40, ry + 22, 36, r.vb >= r.va ? ui::kWhite : ui::kGray,
                 ui::Align::Left, true);
        ry += 74;
    }
    // signature moves
    ry += 4;
    DrawRectangle((int)(cx - 300), (int)ry, 600, 2, ui::fade(ui::kWhite, 0.12f));
    ui::text("SIGNATURE MOVE", cx, ry + 12, 20, ui::kGray, ui::Align::Center, true, 4.0f);
    ui::text(A.specialName, cx - 20, ry + 44, 24, ui::kWhite, ui::Align::Right, true);
    ui::text(B.specialName, cx + 20, ry + 44, 24, ui::kWhite, ui::Align::Left, true);
    ui::text(A.specialDesc, cx - 20, ry + 76, 18, ui::kGray, ui::Align::Right);
    ui::text(B.specialDesc, cx + 20, ry + 76, 18, ui::kGray, ui::Align::Left);
}

void FighterSelectScreen::drawCards() {
    const auto& R = FighterFactory::roster();
    const int all = selectable();
    const int n = std::min(all, 8);                                   // a window of 8 cards that scrolls with the cursor
    const int start = std::clamp(cursor_ - (n - 1), 0, all - n);
    float total = n * kCardW + (n - 1) * kCardGap;
    float x0 = (kVirtualWidth - total) * 0.5f;
    InputManager& in = game_.input();
    (void)R;
    for (int i = start; i < start + n; ++i) {
        float x = x0 + (i - start) * (kCardW + kCardGap);
        bool cur = (i == cursor_) && step_ != Step::Difficulty;
        float lift = cur ? -14.0f : 0.0f;
        Rectangle r{x, kCardsY + lift, kCardW, kCardH};
        if (!game_.screens().isTransitioning() && step_ != Step::Difficulty &&
            in.hover(Rectangle{x, kCardsY - 14, kCardW, kCardH + 14})) {
            if (in.mouseMoved() && cursor_ != i) {
                cursor_ = i;
                game_.audio().play("ui_move", 0.5f);
            }
            if (in.clicked()) {
                cursor_ = i;
                confirm();
            }
        }
        DrawRectangle((int)r.x + 6, (int)r.y + 8, (int)r.width, (int)r.height, ui::fade(BLACK, 0.6f));
        DrawRectangleRec(r, ui::kPanelLight);
        if (const Texture2D* t = game_.renderer().portrait(R[i]))
            drawCropped(*t, Rectangle{r.x, r.y, r.width, r.height - 54}, false,
                        cur ? WHITE : Color{150, 150, 160, 255}, 0.02f);
        DrawRectangle((int)r.x, (int)(r.y + r.height - 54), (int)r.width, 54,
                      cur ? ui::kRed : Color{24, 24, 28, 255});
        ui::text(R[i].shortName, r.x + r.width / 2, r.y + r.height - 48, 30, ui::kWhite, ui::Align::Center,
                 true);
        // markers for chosen corners
        if (step_ != Step::Player && i == player_) {
            DrawRectangle((int)r.x, (int)r.y, 46, 30, ui::kRed);
            ui::text("P1", r.x + 23, r.y + 2, 24, ui::kWhite, ui::Align::Center, true);
        }
        if (step_ == Step::Opponent && cur && game_.session().versus()) {
            DrawRectangle((int)(r.x + r.width - 46), (int)r.y, 46, 30, ui::kBlue);
            ui::text("P2", r.x + r.width - 23, r.y + 2, 24, ui::kWhite, ui::Align::Center, true);
        }
        // mastery level badge
        const GameSession& gs = game_.session();
        if (!gs.versus() && !gs.training() && !gs.exhibition()) {
            int lv = game_.profile().level(i);
            if (lv > 1) {
                std::string t = "LV" + std::to_string(lv);
                ui::text(t, r.x + r.width - 10, r.y + r.height - 82, 22, ui::kGold, ui::Align::Right, true);
            }
        }
        if (cur) {
            DrawRectangleLinesEx(r, 4, ui::kWhite);
            float pulse = 0.5f + 0.5f * std::sin(time_ * 6.0f);
            DrawRectangleLinesEx(Rectangle{r.x - 6, r.y - 6, r.width + 12, r.height + 12}, 2,
                                 ui::fade(ui::kRed, pulse));
        }
    }
}

void FighterSelectScreen::drawDifficulty() {
    DrawRectangle(0, 0, kVirtualWidth, kVirtualHeight, ui::fade(BLACK, 0.7f * stepAnim_));
    float w = 900, h = 560;
    float x = (kVirtualWidth - w) * 0.5f, y = 220 + (1.0f - stepAnim_) * 40;
    ui::slantRect(x, y, w, h, 0, ui::kPanel);
    DrawRectangle((int)x, (int)y, (int)w, 6, ui::kRed);
    ui::textShadow("SELECT DIFFICULTY", x + w / 2, y + 30, 56, ui::kWhite, ui::Align::Center);
    if (game_.session().championship())
        ui::text("The title eliminator and the title fight are one level harder", x + w / 2, y + h + 16, 24,
                 ui::kGold, ui::Align::Center);
    InputManager& in = game_.input();
    for (int i = 0; i < 4; ++i) {
        Rectangle r{x + 80, y + 120 + i * 104.0f, w - 160, 88};
        if (in.hover(r) && in.mouseMoved() && difficulty_ != i) {
            difficulty_ = i;
            game_.audio().play("ui_move", 0.5f);
        }
        if (ui::menuButton(game_, r, kDiffs[i].name, difficulty_ == i, kDiffs[i].desc)) {
            difficulty_ = i;
            confirm();
            return;
        }
    }
}

void FighterSelectScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const auto& R = FighterFactory::roster();

    int left = step_ == Step::Player ? cursor_ : player_;
    int right = step_ == Step::Opponent ? cursor_ : opponent_;
    const GameSession& gs = game_.session();
    const bool champ = gs.championship() || gs.tournament();
    drawCorner(left, true, step_ != Step::Player, 1.0f);
    if (step_ != Step::Player && !champ) drawCorner(right, false, step_ == Step::Difficulty, stepAnim_);
    else {
        // silhouette placeholder for the opponent
        float x = kVirtualWidth - 600.0f, y = 150;
        ui::slantRect(x, y, 560, 600, 0, ui::fade(ui::kPanel, 0.6f));
        ui::text("?", x + 280, y + 180, 220, ui::fade(ui::kWhite, 0.12f), ui::Align::Center, true);
        ui::text(gs.tournament() ? "7 RIVALS AWAIT" : champ ? "4 OPPONENTS AWAIT" : gs.versus() ? "PLAYER 2" : "OPPONENT", x + 280, y + 470, 30,
                 ui::kDim, ui::Align::Center, true, 6.0f);
    }
    drawTaleOfTheTape(left, step_ == Step::Player || champ ? left : right);

    // header bar
    DrawRectangle(0, 0, kVirtualWidth, 120, ui::fade(BLACK, 0.85f));
    DrawRectangle(0, 118, kVirtualWidth, 3, ui::kRed);
    const bool exh = gs.exhibition();
    const char* title = step_ == Step::Player ? (gs.versus() ? "PLAYER 1  -  SELECT FIGHTER"
                                                 : exh       ? "RED CORNER  -  SELECT FIGHTER"
                                                             : "SELECT YOUR FIGHTER")
                        : step_ == Step::Opponent ? (gs.versus() ? "PLAYER 2  -  SELECT FIGHTER"
                                                     : exh       ? "BLUE CORNER  -  SELECT FIGHTER"
                                                                 : "SELECT YOUR OPPONENT")
                                                  : exh ? "SELECT AI LEVEL" : "SELECT DIFFICULTY";
    ui::textShadow(title, 60, 28, 64, ui::kWhite);
    const char* modeTag = gs.training() ? "TRAINING MODE" : gs.versus() ? "VERSUS  |  LOCAL 2 PLAYERS"
                        : gs.tournament() ? "TOURNAMENT  |  8-MAN BRACKET"
                        : exh ? "EXHIBITION  |  AI VS AI"
                        : champ ? "CHAMPIONSHIP MODE" : nullptr;
    if (modeTag) ui::text(modeTag, 64, 92, 20, ui::kGold, ui::Align::Left, true, 4.0f);
    // step indicator (the steps that exist in this mode)
    const char* labels[3];
    Step ids[3];
    int stepCount = 0;
    labels[stepCount] = gs.versus() ? "PLAYER 1" : exh ? "RED" : "FIGHTER";
    ids[stepCount++] = Step::Player;
    if (!champ) {
        labels[stepCount] = gs.versus() ? "PLAYER 2" : exh ? "BLUE" : "OPPONENT";
        ids[stepCount++] = Step::Opponent;
    }
    if (!gs.versus() && !gs.training()) {
        labels[stepCount] = exh ? "AI LEVEL" : "DIFFICULTY";
        ids[stepCount++] = Step::Difficulty;
    }
    const char* const* steps = labels;
    for (int i = 0; i < stepCount; ++i) {
        float sx = kVirtualWidth - 60 - (stepCount - i) * 230.0f;
        bool on = static_cast<int>(ids[i]) <= static_cast<int>(step_);
        ui::slantRect(sx, 40, 210, 44, 14, on ? ui::kRed : ui::kPanelLight);
        ui::text(std::to_string(i + 1) + "  " + steps[i], sx + 112, 48, 26, on ? ui::kWhite : ui::kGray,
                 ui::Align::Center, true);
    }

    drawCards();

    // footer
    DrawRectangle(0, kVirtualHeight - 50, kVirtualWidth, 50, ui::fade(BLACK, 0.85f));
    float fx = 60;
    auto hint = [&](const char* key, const char* label) {
        ui::keyCap(fx, kVirtualHeight - 44, key, 34);
        fx += ui::measure(key, 20, true).x + 40;
        ui::text(label, fx, kVirtualHeight - 40, 22, ui::kGray);
        fx += ui::measure(label, 22).x + 40;
    };
    hint("A/D", "BROWSE");
    hint("ENTER", "CONFIRM");
    hint("ESC", "BACK");
    ui::text(R[cursor_].styleDesc, kVirtualWidth - 60, kVirtualHeight - 40, 22, ui::kGray, ui::Align::Right);

    if (step_ == Step::Difficulty) drawDifficulty();
}
