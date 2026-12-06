#include "RecordsScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "UI.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
void drawCropped(const Texture2D& t, Rectangle dst, Color tint) {
    float sw = (float)t.width, sh = (float)t.height;
    float scale = std::max(dst.width / sw, dst.height / sh);
    float cw = dst.width / scale, ch = dst.height / scale;
    Rectangle src{(sw - cw) * 0.5f, 0, cw, ch};
    DrawTexturePro(t, src, dst, {0, 0}, 0, tint);
}

void panel(float x, float y, float w, float h, const char* title) {
    ui::slantRect(x, y, w, h, 0, ui::fade(ui::kPanel, 0.92f));
    DrawRectangle((int)x, (int)y, (int)w, 6, ui::kRed);
    ui::text(title, x + 30, y + 22, 30, ui::kWhite, ui::Align::Left, true, 4.0f);
}

const char* methodShort(FinishMethod m) {
    switch (m) {
        case FinishMethod::KO: return "KO";
        case FinishMethod::TKO: return "TKO";
        case FinishMethod::Submission: return "SUB";
        case FinishMethod::Decision: return "DEC";
        case FinishMethod::Draw: return "DRAW";
        case FinishMethod::None: break;
    }
    return "-";
}
}  // namespace

void RecordsScreen::onEnter() {
    game_.audio().playMusic("menu_music", 0.45f);
    if (game_.options().capture && game_.captureTag() == "achievements") page_ = 1;
}

void RecordsScreen::update(float dt) {
    time_ += dt;
    InputManager& in = game_.input();
    const int n = FighterFactory::count();
    if (in.pressed(KEY_TAB) || in.pressed(KEY_Q) || in.pressed(KEY_E) ||
        IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_TRIGGER_1) || IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_TRIGGER_1)) {
        page_ = 1 - page_;
        game_.audio().play("ui_move", 0.6f);
    }
    if (in.navRight()) cursor_ = (cursor_ + 1) % n;
    if (in.navLeft()) cursor_ = (cursor_ + n - 1) % n;
    if (in.navDown() || in.navUp()) cursor_ = (cursor_ + 4) % n;
    if (in.back() || (time_ > 0.3f && in.confirm())) game_.screens().change(ScreenId::MainMenu);
}

void RecordsScreen::drawCareer(float x, float y, float w, float h) {
    const PlayerProfile& p = game_.profile();
    panel(x, y, w, h, "CAREER RECORD");
    // big W-L-D
    char rec[64];
    std::snprintf(rec, sizeof(rec), "%d-%d-%d", p.totalWins(), p.totalLosses(), p.totalDraws());
    ui::textShadow(rec, x + 30, y + 74, 110, ui::kWhite);
    ui::text("WINS - LOSSES - DRAWS", x + 34, y + 192, 20, ui::kGray, ui::Align::Left, true, 3.0f);

    int fights = p.totalFights();
    int finishRate = p.totalWins() > 0 ? (int)std::round(100.0 * p.totalFinishes() / p.totalWins()) : 0;
    struct Cell { std::string value; const char* label; Color c; };
    Cell cells[] = {
        {std::to_string(fights), "FIGHTS", ui::kWhite},
        {std::to_string(p.totalFinishes()), "FINISHES", ui::kRed},
        {std::to_string(finishRate) + "%", "FINISH RATE", ui::kWhite},
        {std::to_string(p.totalTitles()), "TITLES", ui::kGold},
        {std::to_string(p.versusMatches()), "VERSUS", ui::kBlue},
    };
    float cw = (w - 60) / 5.0f;
    for (int i = 0; i < 5; ++i) {
        float cx = x + 30 + i * cw;
        DrawRectangle((int)cx, (int)(y + 232), 2, 70, ui::fade(ui::kWhite, 0.12f));
        ui::text(cells[i].value, cx + 16, y + 230, 44, cells[i].c, ui::Align::Left, true);
        ui::text(cells[i].label, cx + 16, y + 280, 18, ui::kGray, ui::Align::Left, true, 2.0f);
    }
}

void RecordsScreen::drawHistory(float x, float y, float w, float h) {
    const PlayerProfile& p = game_.profile();
    const auto& R = FighterFactory::roster();
    panel(x, y, w, h, "RECENT FIGHTS");
    const auto& hist = p.history();
    if (hist.empty()) {
        ui::text("No fights yet. Pick FIGHT NOW or CHAMPIONSHIP on the main menu.", x + 30, y + 90, 24, ui::kGray);
        return;
    }
    // how long fights last and how they end (playtest data at a glance)
    {
        float avg = p.averageFightSeconds();
        char sum[96];
        std::snprintf(sum, sizeof(sum), "AVG %d:%02d  |  DECISIONS %d / %d", (int)avg / 60, (int)avg % 60,
                      p.decisionsInHistory(), (int)hist.size());
        ui::text(sum, x + w - 30, y + 30, 20, ui::kGold, ui::Align::Right, true, 1.5f);
    }
    float ry = y + 76;
    const float rowH = 44;
    int shown = 0;
    for (const FightHistoryEntry& e : hist) {
        if (ry + rowH > y + h - 8) break;
        Color badge = e.outcome > 0 ? ui::kGreen : e.outcome < 0 ? ui::kRed : ui::kGray;
        const char* res = e.outcome > 0 ? "W" : e.outcome < 0 ? "L" : "D";
        if (shown % 2 == 0) DrawRectangle((int)x + 20, (int)ry - 4, (int)w - 40, (int)rowH, ui::fade(WHITE, 0.03f));
        DrawRectangle((int)x + 30, (int)ry, 38, 36, badge);
        ui::text(res, x + 49, ry + 2, 30, ui::kBlack, ui::Align::Center, true);
        bool valid = e.fighter >= 0 && e.fighter < (int)R.size() && e.opponent >= 0 && e.opponent < (int)R.size();
        std::string vs = valid ? R[e.fighter].shortName + "  vs  " + R[e.opponent].shortName : "?";
        ui::text(vs, x + 88, ry + 4, 26, ui::kWhite, ui::Align::Left, true);
        char m[48];
        if (e.seconds > 0.5f)
            std::snprintf(m, sizeof(m), "%s R%d %d:%02d", methodShort(e.method), e.round, (int)e.seconds / 60,
                          (int)e.seconds % 60);
        else
            std::snprintf(m, sizeof(m), "%s  R%d", methodShort(e.method), e.round);
        ui::text(m, x + w - 300, ry + 6, 22, ui::kGray, ui::Align::Left, true);
        if (e.titleFight) ui::text("TITLE", x + w - 140, ry + 6, 22, ui::kGold, ui::Align::Left, true);
        else if (e.championship) ui::text("CHAMP", x + w - 140, ry + 6, 22, ui::fade(ui::kGold, 0.6f), ui::Align::Left, true);
        ui::text(toString(e.difficulty), x + w - 30, ry + 6, 20, ui::kDim, ui::Align::Right, true);
        ry += rowH;
        ++shown;
    }
}

void RecordsScreen::drawMastery(float x, float y, float w, float h) {
    const PlayerProfile& p = game_.profile();
    const auto& R = FighterFactory::roster();
    panel(x, y, w, h, "FIGHTER MASTERY");
    ui::text("+1 % STAMINA RECOVERY PER LEVEL VS THE COMPUTER", x + w - 30, y + 30, 20, ui::kGold, ui::Align::Right,
             true, 2.0f);
    const int cols = 4;
    const float gap = 16, top = y + 76;
    const float cw = (w - 60 - gap * (cols - 1)) / cols;
    const float ch = (h - 96 - gap) / 2;
    InputManager& in = game_.input();
    for (int i = 0; i < (int)R.size(); ++i) {
        float cx = x + 30 + (i % cols) * (cw + gap);
        float cy = top + (i / cols) * (ch + gap);
        Rectangle r{cx, cy, cw, ch};
        if (in.hover(r) && in.mouseMoved()) cursor_ = i;
        const bool cur = i == cursor_;
        const FighterCareer& c = p.career(i);
        DrawRectangleRec(r, ui::kPanelLight);
        float ph = ch - 150;
        if (const Texture2D* t = game_.renderer().portrait(R[i]))
            drawCropped(*t, Rectangle{cx, cy, cw, ph}, c.fights > 0 || cur ? WHITE : Color{110, 110, 120, 255});
        DrawRectangleGradientV((int)cx, (int)(cy + ph - 90), (int)cw, 90, ui::fade(BLACK, 0.0f), ui::fade(BLACK, 0.9f));
        ui::textShadow(R[i].shortName, cx + 14, cy + ph - 50, 38, ui::kWhite);
        // titles as small gold belts
        for (int k = 0; k < std::min(c.titles, 5); ++k)
            ui::slantRect(cx + cw - 30 - k * 24, cy + 12, 18, 30, 4, ui::kGold);

        int lv = p.level(i);
        float iy = cy + ph + 10;
        ui::text("LV " + std::to_string(lv), cx + 14, iy, 30, ui::kGold, ui::Align::Left, true);
        ui::text(PlayerProfile::rankName(lv), cx + 84, iy + 6, 20, ui::kGold, ui::Align::Left, true, 1.5f);
        float prog = p.levelProgress(i);
        DrawRectangle((int)cx + 14, (int)(iy + 42), (int)(cw - 28), 8, Color{45, 45, 52, 255});
        DrawRectangle((int)cx + 14, (int)(iy + 42), (int)((cw - 28) * prog), 8, ui::kGold);
        char rec[64];
        std::snprintf(rec, sizeof(rec), "%d-%d-%d", c.wins, c.losses, c.draws);
        ui::text(rec, cx + 14, iy + 60, 30, ui::kWhite, ui::Align::Left, true);
        std::string xp = lv >= PlayerProfile::kMaxLevel ? "MAX" : std::to_string(c.xp) + " XP";
        ui::text(xp, cx + cw - 14, iy + 66, 20, ui::kGray, ui::Align::Right, true);
        if (cur) {
            DrawRectangleLinesEx(r, 3, ui::kWhite);
            // detail line for the highlighted fighter
            char d[128];
            float acc = c.strikesThrown > 0 ? 100.0f * c.strikesLanded / c.strikesThrown : 0.0f;
            std::snprintf(d, sizeof(d), "%s  |  FINISHES %d  |  KNOCKDOWNS %d  |  ACCURACY %.0f%%  |  DAMAGE %.0f",
                          R[i].name.c_str(), c.finishes, c.knockdowns, acc, c.damage);
            ui::text(d, x + 30, y + h + 14, 22, ui::kGray, ui::Align::Left, true, 1.5f);
        }
    }
}

void RecordsScreen::drawAchievements(float x, float y, float w, float h) {
    const PlayerProfile& p = game_.profile();
    const auto& list = achievementList();
    const int cols = 4;
    const int rows = (static_cast<int>(list.size()) + cols - 1) / cols;
    const float gap = 14;
    const float cw = (w - gap * (cols - 1)) / cols;
    const float ch = std::min(150.0f, (h - gap * (rows - 1)) / std::max(1, rows));
    for (size_t i = 0; i < list.size(); ++i) {
        float cx = x + (i % cols) * (cw + gap);
        float cy = y + (i / cols) * (ch + gap);
        const bool on = p.isUnlocked(list[i].id);
        DrawRectangle((int)cx, (int)cy, (int)cw, (int)ch, on ? ui::fade(ui::kPanel, 0.95f) : ui::fade(ui::kPanel, 0.6f));
        DrawRectangle((int)cx, (int)cy, 6, (int)ch, on ? ui::kGold : ui::kDim);
        ui::text(list[i].title, cx + 24, cy + 14, 28, on ? ui::kWhite : ui::kDim, ui::Align::Left, true);
        ui::text(list[i].description, cx + 24, cy + 54, 20, on ? ui::kGray : ui::kDim);
        if (on) {
            auto it = p.unlockedAchievements().find(list[i].id);
            ui::text("UNLOCKED " + (it != p.unlockedAchievements().end() ? it->second : std::string()), cx + 24,
                     cy + ch - 34, 18, ui::kGold, ui::Align::Left, true, 2.0f);
        } else {
            ui::text("LOCKED", cx + 24, cy + ch - 34, 18, ui::kDim, ui::Align::Left, true, 2.0f);
        }
    }
}

void RecordsScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const float W = kVirtualWidth, H = kVirtualHeight;
    if (page_ == 0) {
        drawCareer(40, 150, 720, 330);
        drawHistory(40, 500, 720, 470);
        drawMastery(790, 150, 1090, 780);
    } else {
        drawAchievements(40, 150, W - 80, 820);
    }

    DrawRectangle(0, 0, (int)W, 120, ui::fade(BLACK, 0.85f));
    DrawRectangle(0, 118, (int)W, 3, ui::kRed);
    ui::textShadow("RECORDS", 60, 28, 64, ui::kWhite);
    ui::text("FIGHTS AGAINST THE COMPUTER  |  SAVED AUTOMATICALLY", 64, 92, 20, ui::kGold, ui::Align::Left, true, 4.0f);

    DrawRectangle(0, (int)H - 50, (int)W, 50, ui::fade(BLACK, 0.85f));
    ui::keyCap(60, H - 44, "A/D", 34);
    ui::text("BROWSE FIGHTERS", 140, H - 40, 22, ui::kGray);
    ui::keyCap(400, H - 44, "TAB", 34);
    ui::text("SWITCH PAGE", 480, H - 40, 22, ui::kGray);
    ui::keyCap(680, H - 44, "ESC", 34);
    ui::text("BACK", 760, H - 40, 22, ui::kGray);
    // page tabs
    const char* tabs[] = {"CAREER", "ACHIEVEMENTS"};
    for (int i = 0; i < 2; ++i) {
        float tx = W - 660 + i * 310.0f;
        Rectangle r{tx, 40, 290, 46};
        ui::slantRect(tx, 40, 290, 46, 14, page_ == i ? ui::kRed : ui::kPanelLight);
        std::string label = i == 1 ? std::string(tabs[i]) + "  " + std::to_string(game_.profile().unlockedCount()) + "/" +
                                         std::to_string(achievementList().size())
                                   : tabs[i];
        ui::text(label, tx + 152, 48, 26, ui::kWhite, ui::Align::Center, true);
        if (game_.input().hover(r) && game_.input().clicked()) page_ = i;
    }
}
