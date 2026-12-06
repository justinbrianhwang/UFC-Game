#include "ResultScreen.h"
#include "FighterFactory.h"
#include "Game.h"
#include "Match.h"
#include "PlaytestLog.h"
#include "UI.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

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
    recordFight();
}

// The match to show: the live session match, or the replayed one (--replay).
const Match* ResultScreen::shownMatch() const {
    const GameSession& s = game_.session();
    if (s.replaying()) return &s.replay->match();
    return s.match.get();
}

void ResultScreen::recordFight() {
    GameSession& s = game_.session();
    if (s.replaying()) return;   // replays never touch the profile, playtest log or achievements
    Match* m = s.match.get();
    if (recorded_ || !m || !m->isOver() || s.training()) return;
    recorded_ = true;
    playtest::logFight(game_, *m, "finished");
    PlayerProfile& pr = game_.profile();
    const MatchResult& r = m->result();
    bool tournamentWon = false;

    // ---- tournament bracket (fought or watched bout)
    Tournament& tour = pr.tournament;
    if (s.tournament() && tour.active() && s.tournamentBout >= 0 && s.tournamentBout == tour.currentBout()) {
        int winSide = r.winner;
        FinishMethod method = r.method;
        if (winSide < 0) {   // a bracket needs a winner: judges' tiebreak on landed strikes
            winSide = m->stats(0).landedStrikes() >= m->stats(1).landedStrikes() ? 0 : 1;
            method = FinishMethod::Decision;
        }
        const int winner = winSide == 0 ? s.playerIndex : s.cpuIndex;
        const int bout = s.tournamentBout;
        tour.record(bout, winner, method, r.endRound, false);
        const auto& R = FighterFactory::roster();
        if (bout == Tournament::kBouts - 1) {
            const bool mine = winner == tour.playerFighter();
            champMessage_ = mine ? "TOURNAMENT CHAMPION!" : R[winner].shortName + " WINS THE TOURNAMENT";
            if (mine) {
                pr.recordTournamentWin(winner);
                tournamentWon = becameChampion_ = true;
            }
        } else if (!s.spectating) {
            champMessage_ = winner == tour.playerFighter() ? std::string("ADVANCES TO THE ") +
                                                                 (bout >= 4 ? "FINAL" : "SEMI-FINALS")
                                                           : "ELIMINATED";
        } else {
            champMessage_ = R[winner].shortName + " ADVANCES";
        }
        s.tournamentBout = -1;
    }

    AchievementContext ctx;
    ctx.spectated = s.spectating;
    ctx.versus = s.versus();
    ctx.tournamentWon = tournamentWon;
    if (s.spectating) {   // exhibition / watched bout: no personal record
        newAchievements_ = pr.evaluateAchievements(ctx);
        game_.saveProfile();
        return;
    }
    if (s.versus()) {
        pr.recordVersusMatch();
        newAchievements_ = pr.evaluateAchievements(ctx);
        game_.saveProfile();
        return;
    }
    FightReport rep;
    rep.fighter = fighter_ = s.playerIndex;
    rep.opponent = s.cpuIndex;
    rep.outcome = r.winner == 0 ? 1 : r.winner == 1 ? -1 : 0;
    rep.method = r.method;
    rep.round = r.endRound;
    rep.difficulty = m->difficulty();
    rep.seconds = r.totalSeconds;
    rep.stats = &m->stats(0);
    ChampionshipLadder& lad = pr.championship;
    const bool champBout = s.championship() && lad.active() && !lad.isChampion();
    if (champBout) {
        rep.championship = true;
        rep.titleFight = lad.currentBout().titleFight;
    }
    xpBefore_ = pr.career(fighter_).xp;
    gain_ = pr.recordFight(rep);
    xpAfter_ = pr.career(fighter_).xp;
    showXp_ = true;

    if (champBout) {
        if (rep.outcome > 0) {
            lad.recordWin();
            if (lad.isChampion()) {
                pr.recordTitle(fighter_);
                becameChampion_ = true;
                champMessage_ = "AND NEW CHAMPION!";
            } else {
                const ChampionshipBout& next = lad.currentBout();
                champMessage_ = std::string(next.titleFight ? "TITLE SHOT: " : "NEXT: ") +
                                FighterFactory::roster()[next.opponent].shortName;
            }
        } else {
            lad.recordLoss();
            champMessage_ = rep.outcome < 0 ? "LOST  |  RETRY THE BOUT" : "DRAW  |  RETRY THE BOUT";
        }
    }
    ctx.report = &rep;
    ctx.own = &m->stats(0);
    ctx.opponent = &m->stats(1);
    ctx.knockdownsSuffered = m->fighter(0).knockdownsSuffered();
    ctx.adaptiveOpponent = m->config().adaptiveAI;
    ctx.championshipWon = champBout && becameChampion_;
    newAchievements_ = pr.evaluateAchievements(ctx);
    game_.saveProfile();
}

const char* ResultScreen::buttonLabel(int i) const {
    static const char* normal[] = {"REMATCH", "FIGHTER SELECT", "MAIN MENU"};
    static const char* champ[] = {"CONTINUE", "RECORDS", "MAIN MENU"};
    static const char* replay[] = {"WATCH AGAIN", "MAIN MENU", "QUIT"};
    const GameSession& gs = game_.session();
    if (gs.replaying()) return replay[i];
    return (gs.championship() || gs.tournament() ? champ : normal)[i];
}

void ResultScreen::onExit() {
    GameSession& s = game_.session();
    if (rematch_ && s.match) {
        // A result may have raised mastery; the next fight needs the new bonus.
        MatchConfig cfg = s.match->config();
        if (!cfg.versus) cfg.staminaRegenBonus[0] = game_.profile().staminaRegenBonus(s.playerIndex);
        s.match = std::make_unique<Match>(FighterFactory::create(s.playerIndex),
                                        FighterFactory::create(s.cpuIndex), cfg);
    }
}

void ResultScreen::activate(int i) {
    if (game_.screens().isTransitioning()) return;
    game_.audio().play("ui_select", 0.8f);
    if (game_.session().replaying()) {
        GameSession& s = game_.session();
        switch (i) {
            case 0:
                s.replay = std::make_unique<TracePlayer>(s.replay->trace());
                game_.screens().change(ScreenId::Battle);
                break;
            case 1:
                s.mode = GameMode::VsCpu;
                s.replay.reset();
                game_.screens().change(ScreenId::MainMenu);
                break;
            default: game_.requestExit(); break;
        }
        return;
    }
    if (game_.session().championship() || game_.session().tournament()) {
        switch (i) {
            case 0:
                game_.screens().change(game_.session().tournament() ? ScreenId::Tournament : ScreenId::Championship);
                break;
            case 1: game_.screens().change(ScreenId::Records); break;
            case 2: game_.screens().change(ScreenId::MainMenu); break;
            default: break;
        }
        return;
    }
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
    if (gain_.leveledUp() && time_ > 1.6f && time_ - dt <= 1.6f) game_.audio().play("special", 0.8f);
    if (!newAchievements_.empty() && time_ > 1.0f && time_ - dt <= 1.0f) game_.audio().play("crowd_cheer", 0.6f);
    if (in.navRight() || in.navDown()) {
        selected_ = (selected_ + 1) % 3;
        game_.audio().play("ui_move", 0.6f);
    }
    if (in.navLeft() || in.navUp()) {
        selected_ = (selected_ + 2) % 3;
        game_.audio().play("ui_move", 0.6f);
    }
    if (time_ > 0.4f && in.confirm()) activate(selected_);
    if (in.back()) activate(2);
}

void ResultScreen::draw() {
    game_.art().drawMenuBackdrop(time_);
    const Match* m = shownMatch();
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
    const bool vs = m->isVersus();
    const bool rep = game_.session().replaying();
    const char* tag = win < 0 ? "DRAW" : rep ? (win == 0 ? "SIDE 0 WINS" : "SIDE 1 WINS")
                      : !vs ? "WINNER" : win == 0 ? "PLAYER 1 WINS" : "PLAYER 2 WINS";
    float tagW = std::max(250.0f, ui::measure(tag, 44, true, 4.0f).x + 70);
    ui::slantRect(px + 30, py + ph - 330, tagW, 56, 16, wc);
    ui::text(tag, px + 30 + tagW / 2, py + ph - 324, 44, ui::kWhite, ui::Align::Center, true, 4.0f);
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
    ui::slantRect(sx, sy, sw, 680, 0, ui::fade(ui::kPanel, 0.92f));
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
        ry += 52;
    }

    drawProgressStrip(sx, 752, sw);

    // ---- buttons
    for (int i = 0; i < 3; ++i) {
        Rectangle br{sx + 10 + i * 365.0f, 840, 340, 96};
        if (game_.input().hover(br) && game_.input().mouseMoved()) selected_ = i;
        if (ui::menuButton(game_, br, buttonLabel(i), selected_ == i)) activate(i);
    }
    drawAchievementToasts();
    (void)W;
}

// "ACHIEVEMENT UNLOCKED" cards sliding in from the right, one after another.
void ResultScreen::drawAchievementToasts() {
    if (newAchievements_.empty()) return;
    const auto& list = achievementList();
    for (size_t i = 0; i < newAchievements_.size() && i < 4; ++i) {
        const AchievementDef* def = nullptr;
        for (const auto& d : list)
            if (newAchievements_[i] == d.id) def = &d;
        if (!def) continue;
        float t0 = 1.0f + 0.6f * i;
        float k = std::clamp((time_ - t0) / 0.35f, 0.0f, 1.0f);
        k = 1.0f - std::pow(1.0f - k, 3.0f);
        if (k <= 0) continue;
        float w = 560, h = 86;
        float x = kVirtualWidth - (w + 40) * k, y = 70 + i * (h + 12.0f);
        DrawRectangle((int)x, (int)y, (int)w, (int)h, ui::fade(BLACK, 0.92f));
        DrawRectangle((int)x, (int)y, 8, (int)h, ui::kGold);
        ui::text("ACHIEVEMENT UNLOCKED", x + 28, y + 10, 18, ui::kGold, ui::Align::Left, true, 3.0f);
        ui::text(def->title, x + 28, y + 32, 30, ui::kWhite, ui::Align::Left, true);
        ui::text(def->description, x + w - 20, y + 62, 18, ui::kGray, ui::Align::Right);
    }
}

void ResultScreen::drawProgressStrip(float x, float y, float w) {
    const float h = 70;
    const GameSession& s = game_.session();
    const Match* m = shownMatch();
    if (!m || s.training()) return;
    ui::slantRect(x, y, w, h, 0, ui::fade(ui::kPanel, 0.92f));
    DrawRectangle((int)x, (int)y, 6, (int)h, ui::kGold);
    if (game_.session().replaying()) {
        const TracePlayer& tp = *game_.session().replay;
        char t[128];
        std::snprintf(t, sizeof(t), "SDK REPLAY  |  %d STEPS  |  SEED %u", tp.stepCount(), tp.trace().header.nativeSeed);
        ui::text(t, x + 34, y + 20, 28, ui::kWhite, ui::Align::Left, true, 2.0f);
        ui::text(tp.verified() ? "TRAJECTORY VERIFIED" : "TRAJECTORY MISMATCH", x + w - 30, y + 22, 26,
                 tp.verified() ? ui::kGreen : ui::kRed, ui::Align::Right, true, 2.0f);
        return;
    }
    if (m->isVersus()) {
        std::string t = "LOCAL VERSUS  |  MATCH #" + std::to_string(game_.profile().versusMatches());
        ui::text(t, x + 34, y + 20, 30, ui::kWhite, ui::Align::Left, true, 2.0f);
        ui::text("VERSUS RESULTS DO NOT AFFECT MASTERY", x + w - 30, y + 24, 22, ui::kGray, ui::Align::Right, true);
        return;
    }
    if (!showXp_) {   // spectated bout (exhibition / tournament)
        ui::text(m->isSpectate() ? "AI VS AI" : "", x + 34, y + 20, 30, ui::kWhite, ui::Align::Left, true, 2.0f);
        if (!champMessage_.empty())
            ui::text(champMessage_, x + w - 30, y + 22, 26, becameChampion_ ? ui::kGold : ui::kWhite, ui::Align::Right,
                     true, 1.5f);
        return;
    }
    const PlayerProfile& pr = game_.profile();
    // animated XP count-up (starts after the panels slid in)
    float k = std::clamp((time_ - 0.5f) / 1.1f, 0.0f, 1.0f);
    k = 1.0f - std::pow(1.0f - k, 3.0f);
    int xp = xpBefore_ + static_cast<int>(std::round((xpAfter_ - xpBefore_) * k));
    int lv = 1;
    while (lv < PlayerProfile::kMaxLevel && xp >= pr.xpForLevel(lv + 1)) ++lv;
    float prog = 1.0f;
    if (lv < PlayerProfile::kMaxLevel) {
        int lo = pr.xpForLevel(lv), hi = pr.xpForLevel(lv + 1);
        prog = hi > lo ? float(xp - lo) / float(hi - lo) : 1.0f;
    }
    const FighterProfile& fp = FighterFactory::roster()[fighter_];
    ui::text(fp.shortName + " MASTERY", x + 34, y + 10, 22, ui::kGray, ui::Align::Left, true, 3.0f);
    ui::text("LV " + std::to_string(lv) + "  " + PlayerProfile::rankName(lv), x + 34, y + 34, 28, ui::kGold,
             ui::Align::Left, true);
    float bx = x + 360, bw = 260;
    DrawRectangle((int)bx, (int)(y + 44), (int)bw, 10, Color{45, 45, 52, 255});
    DrawRectangle((int)bx, (int)(y + 44), (int)(bw * prog), 10, ui::kGold);
    ui::text("+" + std::to_string(gain_.xp) + " XP", bx, y + 12, 26, ui::kWhite, ui::Align::Left, true);
    if (gain_.leveledUp() && time_ > 1.6f) {
        float a = std::min(1.0f, (time_ - 1.6f) / 0.25f);
        ui::text("LEVEL UP!", bx + bw, y + 10, 26, ui::fade(ui::kGold, a), ui::Align::Right, true, 2.0f);
    }
    if (!champMessage_.empty()) {
        Color c = becameChampion_ ? ui::kGold : ui::kWhite;
        ui::text(champMessage_, x + w - 30, y + 22, 26, c, ui::Align::Right, true, 1.5f);
    }
}
