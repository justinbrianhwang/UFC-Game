#include "BattleScreen.h"
#include "SceneRenderer.h"
#include "FighterFactory.h"
#include "ReplayTrace.h"
#include "Game.h"
#include "LiveServer.h"
#include "CornerAdvisor.h"
#include "PlaytestLog.h"
#include "UI.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

namespace {
std::mt19937& rng() {
    static std::mt19937 r(12345);
    return r;
}
float frand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng()); }

std::string clockText(int secs) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", secs / 60, secs % 60);
    return buf;
}

bool isKick(AttackType t) {
    return t == AttackType::LowKick || t == AttackType::MiddleKick || t == AttackType::HighKick ||
           t == AttackType::Clinch;
}

Color damageColor(float d) {   // body part damage 0..100 -> green / yellow / red
    if (d < 35) return ui::lerpColor(Color{70, 200, 90, 255}, Color{240, 200, 40, 255}, d / 35.0f);
    return ui::lerpColor(Color{240, 200, 40, 255}, Color{230, 30, 30, 255}, std::min(1.0f, (d - 35) / 45.0f));
}
}  // namespace

void BattleScreen::onEnter() {
    GameSession& s = game_.session();
    replay_ = s.replaying() ? s.replay.get() : nullptr;
    live_ = s.mode == GameMode::Live ? game_.live() : nullptr;
    spectateSpeed_ = replay_ ? std::max(0.25f, game_.options().replaySpeed) : 1.0f;
    // Replay and live mode draw a match owned elsewhere (TracePlayer / LiveServer session). This screen
    // never calls a mutating Match method then (no update/restart/drainEvents); the const_cast only
    // lets the shared drawing code use the same pointer.
    match_ = live_ ? nullptr : replay_ ? const_cast<Match*>(&replay_->match()) : s.match.get();
    liveSession_.clear(); liveEpisode_ = -1; liveStep_ = 0;
    resetPresentation();
    {
        const PlayerProfile& p = game_.profile();
        commentary_.reset(match_ ? match_->config().seed ^ 0x9E3779B9u : 1u);   // own stream, never the match's
        commentary_.setEnabled(p.commentary != 0);
        commentary_.setMinGap(p.commentary == 2 ? Commentary::kMinGap * 0.5f : Commentary::kMinGap);
    }
    game_.audio().playMusic("battle_music", 0.28f);   // optional track (assets/sounds/battle_music.*)
    game_.audio().playAmbience("crowd", 0.4f);
}

void BattleScreen::resetPresentation() {
    for (auto& a : anim_) a.reset();
    commentaryLines_.clear();
    hlLog_.clear(); hlOverflow_ = false; hlMatch_.reset(); hlIndex_ = hlEnd_ = 0; hlState_ = 0; hlClock_ = 0.0f;
    for (auto& s : simple_) s.reset();
    demoAI_.reset();
    demoAI2_.reset();
    popups_.clear();
    particles_.clear();
    rings_.clear();
    comboText_ = {};
    comboTimer_ = {0, 0};
    banner_ = {};
    notice_.clear();
    noticeTimer_ = 0.0f;
    time_ = shake_ = slowmoTimer_ = hitstop_ = 0.0f;
    shakeOffset_ = {0, 0};
    timeScale_ = camZoom_ = 1.0f;
    camX_ = kVirtualWidth * 0.5f;
    paused_ = leaving_ = false;
    pauseSel_ = 0;
    replayAcc_ = 0.0;
    replayEndTimer_ = 0.0f;
    replayReported_ = false;
    if (replay_) game_.replayStatus().started();   // a new replay run: until it finishes it counts as interrupted
    lastReadText_.clear();
    readFlash_ = 0.0f;
    adviceRound_ = -1;
    advice_ = {};
    cam_.offset = {kVirtualWidth * 0.5f, 600};
    cam_.target = {kVirtualWidth * 0.5f, 600};
    cam_.zoom = 1.0f;
    if (match_) {
        hpGhost_ = {match_->fighter(0).getHealth(), match_->fighter(1).getHealth()};
        camX_ = (match_->fighter(0).getX() + match_->fighter(1).getX()) * 0.5f;
        if (game_.options().demo && !match_->isSpectate()) {
            demoAI_ = std::make_unique<AIController>(match_->fighter(0).profile().style, Difficulty::Hard, 99u);
            if (match_->isVersus())
                demoAI2_ = std::make_unique<AIController>(match_->fighter(1).profile().style, Difficulty::Hard, 77u);
        }
    }
}

// Command for a human-controlled side this frame (or the demo AI standing in for it).
FighterCommand BattleScreen::playerCommand(int side, float dt) {
    const Fighter& self = match_->fighter(side);
    const Fighter& other = match_->fighter(1 - side);
    if (side == 0 && game_.options().capture && game_.captureTag() == "masher") {
        // capture only: a predictable jab-masher so the adaptive AI has a habit to read
        static float t = 0.0f;
        t += dt;
        PadState pad;
        const float dist = std::abs(other.getX() - self.getX());
        if (dist > 120.0f) (self.getFacing() > 0 ? pad.right : pad.left) = true;
        if (std::fmod(t, 0.22f) < dt) pad.punch = true;
        return simple_[0].translate(pad, self.getFacing(), dt);
    }
    if (game_.options().capture && game_.captureTag() == "pads" && match_->isVersus()) {
        // capture only: scripted pads for BOTH players through the real advanced control translation
        static float t[2] = {0.0f, 0.0f};
        t[side] += dt;
        const float s = t[side];
        PadState pad;
        const bool toward = other.getX() > self.getX();
        const float dist = std::abs(other.getX() - self.getX());
        const AdvancedControlContext ctx = AdvancedControlContext::from(match_->advanced(), side);
        if (dist > 110.0f) (toward ? pad.right : pad.left) = true;
        auto every = [&](float period, float phase) { return std::fmod(s + phase, period) < dt; };
        if (side == 0) {                                     // a wrestler: shots, advances, ground strikes, submissions
            if (ctx.position == CombatPosition::Standing) { pad.grapple = every(1.7f, 0.0f); pad.punch = every(0.5f, 0.2f); }
            else if (ctx.position == CombatPosition::Clinch) { pad.grapple = every(0.9f, 0.0f); (toward ? pad.right : pad.left) = pad.grapple; }
            else {
                pad.punch = every(0.45f, 0.0f);
                pad.grapple = every(1.3f, 0.3f);
                pad.grappleHeld = std::fmod(s, 4.0f) > 2.5f;
                (toward ? pad.right : pad.left) = pad.grapple && std::fmod(s, 3.0f) < 1.5f;
                pad.up = pad.grapple && std::fmod(s, 3.0f) >= 1.5f;
            }
        } else {                                             // a striker: jabs, feints, a stance switch, sprawls, escapes
            pad.punch = every(0.4f, 0.1f);
            pad.dash = every(2.3f, 0.0f);
            pad.kick = every(1.9f, 0.7f);
            if (std::fmod(s, 6.0f) > 5.0f) { pad.guard = true; pad.down = true; }   // sprawl window
            if (every(7.0f, 4.0f)) { pad.guard = true; pad.grapple = true; pad.punch = false; }   // stance switch
            if (ctx.position == CombatPosition::Ground) { pad.grapple = every(0.8f, 0.0f); pad.grappleHeld = true; }
        }
        return simple_[side].translateAdvanced(pad, self.getFacing(), dt, ctx);
    }
    if (side == 0 && demoAI_) return demoAI_->update(self, other, dt);
    if (side == 1 && demoAI2_) return demoAI2_->update(self, other, dt);
    InputManager& in = game_.input();
    const bool advanced = match_->advancedRules();
    const AdvancedControlContext ctx = AdvancedControlContext::from(match_->advanced(), side);
    if (match_->isVersus()) {
        KeyLayout layout = side == 0 ? KeyLayout::VersusP1 : KeyLayout::VersusP2;
        if (advanced) return simple_[side].translateAdvanced(in.pad(layout, side), self.getFacing(), dt, ctx);
        return simple_[side].translate(in.pad(layout, side), self.getFacing(), dt);
    }
    if (game_.profile().controls == ControlScheme::Simple) {
        if (advanced) return simple_[0].translateAdvanced(in.pad(KeyLayout::Solo, 0), self.getFacing(), dt, ctx);
        return simple_[0].translate(in.pad(KeyLayout::Solo, 0), self.getFacing(), dt);
    }
    // Pro keyboard layout; a gamepad still works with the simple mapping
    FighterCommand c = in.proCommand();
    FighterCommand g = simple_[0].translate(in.pad(KeyLayout::None, 0), self.getFacing(), dt);
    if (c.moveDir == 0.0f) c.moveDir = g.moveDir;
    c.fastStep |= g.fastStep;
    c.guard |= g.guard;
    c.slip |= g.slip;
    c.duck |= g.duck;
    c.special |= g.special;
    if (!c.hasAttack && g.hasAttack) {
        c.hasAttack = true;
        c.attack = g.attack;
    }
    if (advanced) {
        PadState pro = in.proAdvancedPad();
        const PadState pad = in.pad(KeyLayout::None, 0);       // a gamepad keeps the SIMPLE mapping
        pro.left |= pad.left; pro.right |= pad.right; pro.up |= pad.up; pro.down |= pad.down;
        pro.grappleHeld |= pad.grappleHeld; pro.grapple |= pad.grapple; pro.guard |= pad.guard;
        pro.punch |= pad.punch; pro.kick |= pad.kick;
        SimpleControls::advancedOverlay(pro, self.getFacing(), ctx, c);
    }
    return c;
}

std::string BattleScreen::specialKey(int side) const {
    const InputManager& in = game_.input();
    if (match_->isVersus()) return in.keyLabel(side == 0 ? KeyLayout::VersusP1 : KeyLayout::VersusP2, PadAction::Special);
    if (game_.profile().controls == ControlScheme::Pro) return "O";
    return in.keyLabel(KeyLayout::Solo, PadAction::Special);
}

void BattleScreen::cycleSpeed() {
    spectateSpeed_ = spectateSpeed_ >= 4.0f ? 1.0f : spectateSpeed_ * 2.0f;
    notify("SPEED x" + std::to_string(static_cast<int>(spectateSpeed_)), ui::kGold);
    game_.audio().play("ui_move", 0.6f);
}

void BattleScreen::onExit() {
    game_.audio().stopMusic();
    game_.audio().stopAmbience();
}

void BattleScreen::banner(const std::string& text, const std::string& sub, float life, Color c,
                          float size) {
    banner_ = Banner{text, sub, 0.0f, life, c, size};
}

void BattleScreen::notify(const std::string& text, Color c) {
    notice_ = text;
    noticeColor_ = c;
    noticeTimer_ = 1.6f;
}

void BattleScreen::spawnSparks(Vector2 at, int dir, Color c, int count, float power) {
    for (int i = 0; i < count; ++i) {
        float ang = frand(-1.1f, 1.1f);
        float sp = frand(260.0f, 760.0f) * power;
        Vector2 v{std::cos(ang) * sp * dir, std::sin(ang) * sp - frand(60, 200)};
        float life = frand(0.18f, 0.42f);
        particles_.push_back({at, v, life, life, c, frand(2.5f, 5.5f) * power});
    }
    rings_.push_back({at, 0.0f, 0.22f, c, 70.0f * power});
}

void BattleScreen::handleEvent(const MatchEvent& e) {
    AudioManager& au = game_.audio();
    Vector2 at{e.x, e.y};
    int dir = e.fighter == 0 ? match_->fighter(0).getFacing() : match_->fighter(1).getFacing();
    using T = MatchEvent::Type;
    switch (e.type) {
        case T::AttackStarted:
            // SIMPLE controls advance their Jab-Cross-Hook chain only on attacks that really started
            if (e.fighter == 0 || e.fighter == 1) simple_[e.fighter].onAttackStarted(e.attack);
            au.play("whoosh", isKick(e.attack) ? 0.45f : 0.25f, frand(0.9f, 1.15f));
            break;
        case T::CounterHit:
            // Match emits CounterHit *instead of* Hit, so add the counter flair and then
            // fall through to the normal impact (sound, sparks, damage number).
            popups_.push_back({"COUNTER HIT", {at.x, at.y - 80}, 0, 0.9f, ui::kRed, 48});
            notify("COUNTER HIT", ui::kRed);
            shake_ = std::max(shake_, 12.0f);
            [[fallthrough]];
        case T::Hit: {
            bool heavy = e.heavy || e.magnitude >= 14.0f;
            au.play(isKick(e.attack) ? "kick" : (heavy ? "punch_heavy" : "punch"), heavy ? 1.0f : 0.8f,
                    frand(0.92f, 1.08f));
            spawnSparks(at, dir, Color{255, 230, 160, 255}, heavy ? 22 : 12, heavy ? 1.3f : 0.9f);
            if (heavy) {
                shake_ = std::max(shake_, 9.0f + e.magnitude * 0.5f);
                hitstop_ = 0.06f;
            } else {
                shake_ = std::max(shake_, 3.0f);
            }
            popups_.push_back({std::to_string(static_cast<int>(std::round(e.magnitude))),
                               {at.x, at.y - 30}, 0, 0.6f, ui::kWhite, heavy ? 40.0f : 30.0f});
            break;
        }
        case T::Blocked:
            au.play("block", 0.8f, frand(0.95f, 1.05f));
            spawnSparks(at, dir, Color{150, 200, 255, 255}, 7, 0.6f);
            popups_.push_back({"BLOCKED", {at.x, at.y - 40}, 0, 0.55f, Color{170, 200, 255, 255}, 28});
            break;
        case T::Missed:
            popups_.push_back({"MISS", {at.x, at.y - 40}, 0, 0.5f, ui::kGray, 26});
            break;
        case T::Dodged:
            popups_.push_back({"DODGE", {at.x, at.y - 40}, 0, 0.55f, Color{170, 230, 255, 255}, 30});
            break;
        case T::PerfectDodge:
            popups_.push_back({"PERFECT DODGE", {at.x, at.y - 70}, 0, 0.9f, ui::kGold, 44});
            notify("PERFECT DODGE", ui::kGold);
            slowmoTimer_ = 0.35f;
            break;
        case T::Combo:
            comboText_[e.fighter] = e.text;
            comboTimer_[e.fighter] = 1.4f;
            if (e.text.find("HIT") == std::string::npos) notify(e.text, ui::kGold);
            break;
        case T::Special:
            au.play("special", 0.9f);
            notify(e.text, e.fighter == 0 ? ui::kRed : ui::kBlue);
            popups_.push_back({e.text, {at.x, at.y - 150}, 0, 1.1f, ui::kGold, 40});
            break;
        case T::Knockdown:
            au.play("punch_heavy", 1.0f, 0.8f);
            au.play("crowd_cheer", 0.9f);
            banner("KNOCKDOWN!", match_->fighter(e.fighter).getName() + " scores the knockdown", 1.6f, ui::kRed, 140);
            shake_ = 24.0f;
            slowmoTimer_ = 0.6f;
            break;
        case T::KO:
        case T::TKO:
        case T::Submission: {
            au.play("knockout", 1.0f);
            au.play("crowd_cheer", 1.0f);
            au.play("bell", 0.9f);
            const char* t = e.type == T::KO ? "K.O." : e.type == T::TKO ? "T.K.O." : "SUBMISSION";
            banner(t, match_->fighter(e.fighter).profile().name + " WINS", 3.5f, ui::kRed, 220);
            shake_ = 30.0f;
            slowmoTimer_ = 1.4f;
            break;
        }
        case T::RoundStart: banner(e.text.empty() ? "ROUND" : e.text, "", 1.4f, ui::kWhite, 170); break;
        case T::Fight:
            banner("FIGHT!", "", 0.9f, ui::kRed, 200);
            au.play("crowd_cheer", 0.5f);
            break;
        case T::Bell: au.play("bell", 0.9f); break;
        case T::RoundEnd: banner(e.text.empty() ? "TIME!" : e.text, "", 1.6f, ui::kWhite, 160); break;
        case T::Decision:
            banner(e.text.empty() ? "DECISION" : e.text, "", 3.0f, ui::kGold, 150);
            au.play("crowd_cheer", 0.9f);
            break;
    }
}

void BattleScreen::updatePause() {
    InputManager& in = game_.input();
    const int n = live_ ? 2 : 3;
    if (in.navDown()) pauseSel_ = (pauseSel_ + 1) % n;
    if (in.navUp()) pauseSel_ = (pauseSel_ + n - 1) % n;
    if (in.pausePressed() || in.back()) {
        paused_ = false;
        return;
    }
    int activate = -1;
    if (in.confirm()) activate = pauseSel_;
    for (int i = 0; i < n; ++i) {
        Rectangle r{kVirtualWidth * 0.5f - 300, 430 + i * 120.0f, 600, 96};
        if (in.hover(r)) {
            if (in.mouseMoved()) pauseSel_ = i;
            if (in.clicked()) activate = i;
        }
    }
    if (activate < 0) return;
    game_.audio().play("ui_select", 0.8f);
    if (live_) {   // RESUME / QUIT VIEWER (quitting stops the in-process server)
        if (activate == 0) paused_ = false;
        else game_.requestExit();
        return;
    }
    switch (activate) {
        case 0: paused_ = false; break;
        case 1:
            if (replay_) {   // restart the replay from step 0 with a fresh TracePlayer
                GameSession& s = game_.session();
                s.replay = std::make_unique<TracePlayer>(replay_->trace());
                replay_ = s.replay.get();
                match_ = const_cast<Match*>(&replay_->match());
                resetPresentation();
                break;
            }
            if (!match_->isOver()) playtest::logFight(game_, *match_, "restarted");
            match_->restart();
            resetPresentation();
            break;
        case 2:
            if (!replay_ && !match_->isOver()) playtest::logFight(game_, *match_, "abandoned");
            leaving_ = true;
            game_.screens().change(ScreenId::MainMenu);
            break;
        default: break;
    }
}

// Replay: advance the recorded trace in whole control steps (header.controlDt) using an accumulator
// fed by real time x playback speed. Rendering, slow motion and hit-stop only change how fast steps
// are consumed, never what a step does.
void BattleScreen::updateReplay(float dt, float playbackScale) {
    const double controlDt = replay_->trace().header.controlDt > 0 ? replay_->trace().header.controlDt : 1.0 / 60.0;
    replayAcc_ += static_cast<double>(dt) * playbackScale * spectateSpeed_;
    int steps = 0;
    while (replayAcc_ >= controlDt && !replay_->done() && steps < 64) {
        replayAcc_ -= controlDt;
        replay_->stepOnce();
        ++steps;
        for (const MatchEvent& e : replay_->lastEvents()) handleEvent(e);
    }
    if (replay_->done()) replayAcc_ = 0.0;
    const float simAdvanced = static_cast<float>(steps * controlDt);
    for (int i = 0; i < 2; ++i) anim_[i].update(match_->fighter(i), simAdvanced, match_->isOver());
    updateEffects(dt);

    if (replay_->done()) {
        if (!replayReported_) {
            replayReported_ = true;
            const bool ok = replay_->verified() && replay_->stepIndex() == replay_->stepCount();
            TraceLog(ok ? LOG_INFO : LOG_WARNING, "REPLAY: finished %d/%d steps, verified=%d, mismatch_at=%d, over=%d",
                     replay_->stepIndex(), replay_->stepCount(), replay_->verified() ? 1 : 0, replay_->mismatchAt(),
                     match_->isOver() ? 1 : 0);
            game_.replayStatus().finished(replay_->stepIndex(), replay_->stepCount(), replay_->verified());
        }
        replayEndTimer_ += dt;
        if (replayEndTimer_ > (match_->isOver() ? 4.2f : 2.0f)) {
            if (game_.options().replayExit) {
                game_.requestExit();
            } else {
                leaving_ = true;
                game_.screens().change(match_->isOver() ? ScreenId::Result : ScreenId::MainMenu);
            }
        }
    }
}

// Live: show whatever the authoritative session currently is. The pointer is fetched again every
// frame because FightEnv::reset() rebuilds the Match and a closed session disappears. Effects come
// from the events of the steps applied since the last frame; animation advances by the simulated
// time of those steps, so a slow or fast policy changes only how quickly the picture moves.
void BattleScreen::updateLive(float dt) {
    const LiveSession* s = live_->protocol().viewSession();
    if (!s) { match_ = nullptr; liveSession_.clear(); return; }
    const bool newEpisode = s->id != liveSession_ || s->episode != liveEpisode_ || s->step < liveStep_;
    match_ = const_cast<Match*>(&s->env->match());   // read-only use, see onEnter()
    if (newEpisode) {
        liveSession_ = s->id; liveEpisode_ = s->episode; liveStep_ = 0;
        resetPresentation();
        hpGhost_ = {match_->fighter(0).getHealth(), match_->fighter(1).getHealth()};
    }
    const long long advanced = s->step - liveStep_;
    liveStep_ = s->step;
    for (const MatchEvent& e : live_->protocol().drainViewerEvents(s->id)) handleEvent(e);
    const float simAdvanced = static_cast<float>(advanced) / 60.0f;
    for (int i = 0; i < 2; ++i) anim_[i].update(match_->fighter(i), simAdvanced, match_->isOver());
    updateEffects(dt);
}

void BattleScreen::updateEffects(float dt) {
    for (int i = 0; i < 2; ++i) {
        float hp = match_->fighter(i).getHealth();
        if (hp > hpGhost_[i]) hpGhost_[i] = hp;
        else hpGhost_[i] = std::max(hp, hpGhost_[i] - 22.0f * dt);
        comboTimer_[i] = std::max(0.0f, comboTimer_[i] - dt);
    }
    // effects (same as live play)
    for (auto& p : particles_) {
        p.life -= dt;
        p.p.x += p.v.x * dt;
        p.p.y += p.v.y * dt;
        p.v.y += 1400.0f * dt;
    }
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(), [](const Particle& p) { return p.life <= 0; }),
                     particles_.end());
    for (auto& r : rings_) r.t += dt;
    rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [](const Ring& r) { return r.t >= r.life; }), rings_.end());
    for (auto& p : popups_) p.t += dt;
    popups_.erase(std::remove_if(popups_.begin(), popups_.end(), [](const Popup& p) { return p.t >= p.life; }),
                  popups_.end());
    banner_.t += dt;
    noticeTimer_ = std::max(0.0f, noticeTimer_ - dt);
    if (slowmoTimer_ > 0) slowmoTimer_ -= dt;
    shake_ = std::max(0.0f, shake_ - dt * 60.0f);
    shakeOffset_ = {frand(-1, 1) * shake_, frand(-1, 1) * shake_ * 0.6f};
    updateCamera(dt);
}

void BattleScreen::updateCamera(float dt) {
    float x0 = match_->fighter(0).getX(), x1 = match_->fighter(1).getX();
    float mid = (x0 + x1) * 0.5f;
    float dist = std::abs(x1 - x0);
    // frame both fighters: close range -> tight broadcast shot, far apart -> wide shot
    float targetZoom = std::clamp(1450.0f / (dist + 620.0f), 1.0f, 1.38f);
    if (match_->isOver()) targetZoom = std::min(1.45f, targetZoom + 0.1f);
    float k = 1.0f - std::exp(-4.0f * dt);
    camZoom_ += (targetZoom - camZoom_) * k;
    camX_ += (mid - camX_) * k;
    float half = kVirtualWidth * 0.5f / camZoom_;
    float cx = std::clamp(camX_, half - 10.0f, kVirtualWidth - half + 10.0f);
    cam_.zoom = camZoom_;
    // keep the floor line at ~y=950 on screen whatever the zoom
    cam_.target = {cx, kFloorY - 350.0f / camZoom_};
}

void BattleScreen::update(float dt) {
    if (live_ && !leaving_) {
        time_ += dt;
        if (paused_) { updatePause(); return; }    // viewer menu only: the session keeps its own state
        if (game_.input().pausePressed()) { paused_ = true; pauseSel_ = 0; return; }
        updateLive(dt);
        return;
    }
    if (!match_ || leaving_) return;
    time_ += dt;
    InputManager& in = game_.input();

    if (paused_) {
        updatePause();
        return;
    }
    if (in.pausePressed() && !match_->isOver()) {
        paused_ = true;
        pauseSel_ = 0;
        game_.audio().play("ui_move", 0.6f);
        return;
    }

    // slow motion (KO / perfect dodge) and hit-stop for weight
    if (slowmoTimer_ > 0) {
        slowmoTimer_ -= dt;
        timeScale_ = 0.35f;
    } else {
        timeScale_ = std::min(1.0f, timeScale_ + dt * 3.0f);
    }
    float sim = dt * timeScale_;
    if (replay_) {
        if (in.pressed(KEY_TAB) || IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_TRIGGER_1)) cycleSpeed();
        updateReplay(dt, timeScale_ * (hitstop_ > 0 ? 0.1f : 1.0f));
        if (hitstop_ > 0) hitstop_ -= dt;
        return;
    }
    if (match_->isSpectate()) {
        if (in.pressed(KEY_TAB) || IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_TRIGGER_1)) cycleSpeed();
        sim *= spectateSpeed_;
    }
    if (hitstop_ > 0) {
        hitstop_ -= dt;
        sim *= 0.1f;
    }

    FighterCommand p1 = playerCommand(0, sim);
    FighterCommand p2 = match_->isVersus() ? playerCommand(1, sim) : FighterCommand{};
    if (hlState_ == 1) { updateHighlight(dt); return; }
    // every update is recorded (also the post-finish ones, so the verification compares the same state)
    if (hlState_ == 0 && !hlOverflow_) {
        if (hlLog_.size() < 60u * 60u * 30u) hlLog_.push_back({sim, p1, p2});
        else hlOverflow_ = true;                     // bounded memory: very long fights get no highlight
    }
    match_->update(sim, p1, p2);
    const std::vector<MatchEvent> events = match_->drainEvents();
    for (const MatchEvent& e : events) handleEvent(e);
    {   // post-match analysis: one sample per fight second and the important events, from the match itself
        auto& an = game_.session().analysis;
        const float t = match_->fightSeconds();
        if (an.trend.size() < 3600 && t >= static_cast<float>(an.trend.size()))
            an.trend.push_back({match_->fighter(0).getHealth(), match_->fighter(0).getStamina(),
                                match_->fighter(1).getHealth(), match_->fighter(1).getStamina()});
        for (const MatchEvent& e : events)
            if (Commentary::priority(e.type) >= 3 && an.keyEvents.size() < 200) {
                using T = MatchEvent::Type;
                char clock[16]; std::snprintf(clock, sizeof clock, "%d:%02d", static_cast<int>(t) / 60, static_cast<int>(t) % 60);
                std::string what;
                switch (e.type) {
                    case T::KO: what = "KO"; break;
                    case T::TKO: what = "TKO"; break;
                    case T::Submission: what = "SUBMISSION WIN"; break;
                    case T::Decision: what = "DECISION"; break;
                    case T::Knockdown: what = "KNOCKDOWN"; break;
                    case T::TakedownLanded: what = "TAKEDOWN"; break;
                    case T::Sweep: what = "SWEEP / REVERSAL"; break;
                    case T::SubmissionAttempt: what = "SUBMISSION ATTEMPT" + (e.text.empty() ? std::string() : " (" + e.text + ")"); break;
                    case T::SubmissionEscaped: what = "SUBMISSION ESCAPE"; break;
                    case T::RoundEnd: what = "END OF ROUND"; break;
                    default: what = e.text; break;
                }
                const bool neutral = e.type == T::RoundEnd || e.type == T::Decision;
                const std::string who = !neutral && e.fighter >= 0 && e.fighter <= 1 ? match_->fighter(e.fighter).getName() + ": " : "";
                an.keyEvents.push_back(std::string(clock) + "  " + who + what);
            }
    }
    for (auto& line : commentary_.onEvents(events, match_->fightSeconds(),
                                           {match_->fighter(0).getName(), match_->fighter(1).getName()})) {
        commentaryLines_.push_back(line);
        if (commentaryLines_.size() > 2) commentaryLines_.pop_front();
    }
    for (int i = 0; i < 2; ++i) {
        anim_[i].update(match_->fighter(i), sim, match_->isOver());
        float hp = match_->fighter(i).getHealth();
        if (hp > hpGhost_[i]) hpGhost_[i] = hp;
        else hpGhost_[i] = std::max(hp, hpGhost_[i] - 22.0f * dt);
        comboTimer_[i] = std::max(0.0f, comboTimer_[i] - dt);
    }

    // effects
    for (auto& p : particles_) {
        p.life -= dt;
        p.p.x += p.v.x * dt;
        p.p.y += p.v.y * dt;
        p.v.y += 1400.0f * dt;
    }
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(),
                                    [](const Particle& p) { return p.life <= 0; }),
                     particles_.end());
    for (auto& r : rings_) r.t += dt;
    rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [](const Ring& r) { return r.t >= r.life; }),
                 rings_.end());
    for (auto& p : popups_) p.t += dt;
    popups_.erase(std::remove_if(popups_.begin(), popups_.end(),
                                 [](const Popup& p) { return p.t >= p.life; }),
                  popups_.end());
    banner_.t += dt;
    noticeTimer_ = std::max(0.0f, noticeTimer_ - dt);
    readFlash_ = std::max(0.0f, readFlash_ - dt);

    // adaptive AI: announce a new strongest read once
    for (int side = 0; side < 2; ++side) {
        const AIController* ai = match_->ai(side);
        if (!ai || !ai->adaptive() || match_->isSpectate()) continue;
        auto reads = ai->activeReads();
        std::string top = reads.empty() ? "" : reads.front().text;
        if (!top.empty() && top != lastReadText_) {
            notify("CPU READS: " + top, ui::kBlue);
            readFlash_ = 1.2f;
            game_.audio().play("ui_move", 0.5f, 0.8f);
        }
        lastReadText_ = top;
    }

    // corner advice, computed once per break
    const RoundManager& rmb = match_->rounds();
    if (rmb.phase() == RoundManager::Phase::Break && !match_->isOver() && adviceRound_ != rmb.round()) {
        adviceRound_ = rmb.round();
        for (int i = 0; i < 2; ++i) advice_[i] = cornerAdvice(*match_, i, 2);
    }

    shake_ = std::max(0.0f, shake_ - dt * 60.0f);
    shakeOffset_ = {frand(-1, 1) * shake_, frand(-1, 1) * shake_ * 0.6f};
    updateCamera(dt);

    if (match_->isOver() && !match_->isTraining() && hlState_ == 0 && match_->timeSinceEnd() > 2.2f) {
        hlState_ = prepareHighlight() ? 1 : 2;
        if (hlState_ == 1) return;
    }
    if (match_->isOver() && !match_->isTraining() && match_->timeSinceEnd() > 4.2f && hlState_ != 1) {
        leaving_ = true;
        game_.screens().change(ScreenId::Result);
    }
}

// ------------------------------------------------------------------------------------ drawing

void BattleScreen::drawWorld() {
    Camera2D cam = cam_;
    cam.target.x -= shakeOffset_.x / cam.zoom;
    cam.target.y -= shakeOffset_.y / cam.zoom;
    BeginMode2D(cam);
    game_.art().drawArena(time_, {0, 0});

    // shadows and fighters (defender first): shared with the SDK's RGB observations (SceneRenderer)
    scene::drawFighters(game_.renderer().canvas(), *match_, anim_.data());
    for (int i : {0, 1}) {
        const Fighter& f = match_->fighter(i);
        // corner marker above the head (lower when the fight is on the ground)
        if (!f.isDown()) {
            const bool ground = match_->advancedRules() && match_->advanced().position == CombatPosition::Ground;
            float hx = f.getX(), hy = ground ? kFloorY - 230.0f : kFloorY - kFighterHeight - 46;
            Color c = i == 0 ? ui::kRed : ui::kBlue;
            DrawTriangle({hx - 12, hy}, {hx, hy + 14}, {hx + 12, hy}, c);
            const char* tag = externallyDriven() ? (i == 0 ? "SIDE 0" : "SIDE 1")
                              : match_->isSpectate() ? "AI" : i == 0 ? "P1" : match_->isVersus() ? "P2" : "CPU";
            ui::text(tag, hx, hy - 30, 24, c, ui::Align::Center, true);
        }
    }

    // particles & impact rings (additive)
    BeginBlendMode(BLEND_ADDITIVE);
    for (const Ring& r : rings_) {
        float k = r.t / r.life;
        DrawRing(r.p, r.radius * k * 0.8f, r.radius * k, 0, 360, 32, ui::fade(r.color, 1.0f - k));
    }
    for (const Particle& p : particles_) {
        float a = p.life / p.max;
        Vector2 tail{p.p.x - p.v.x * 0.02f, p.p.y - p.v.y * 0.02f};
        DrawLineEx(tail, p.p, p.size, ui::fade(p.color, a));
    }
    EndBlendMode();

    // floating combat text
    for (const Popup& p : popups_) {
        float k = p.t / p.life;
        float rise = 50.0f * k;
        float pop = k < 0.15f ? 0.6f + k / 0.15f * 0.4f : 1.0f;
        ui::textShadow(p.text, p.pos.x, p.pos.y - rise, p.size * pop, ui::fade(p.color, 1.0f - k * k),
                       ui::Align::Center);
    }
    EndMode2D();
    game_.art().drawArenaForeground(time_, shakeOffset_);
}

void BattleScreen::drawBodyMeter(int i, float x, float y) {
    const Fighter& f = match_->fighter(i);
    // tiny body silhouette: head / torso / legs coloured by accumulated damage
    DrawCircle((int)x + 14, (int)y + 10, 9, damageColor(f.getHeadDamage()));
    DrawRectangleRounded({x + 4, y + 22, 20, 26}, 0.35f, 4, damageColor(f.getBodyDamage()));
    DrawRectangleRounded({x + 5, y + 50, 8, 26}, 0.4f, 4, damageColor(f.getLegDamage()));
    DrawRectangleRounded({x + 15, y + 50, 8, 26}, 0.4f, 4, damageColor(f.getLegDamage()));
}

void BattleScreen::drawFighterPanel(int i) {
    const Fighter& f = match_->fighter(i);
    bool left = i == 0;
    float W = kVirtualWidth;
    Color corner = left ? ui::kRed : ui::kBlue;
    float barW = 640;
    float px = left ? 40.0f : W - 40.0f - 120;

    // portrait thumbnail
    DrawRectangle((int)px - 4, 26, 128, 128, corner);
    if (const Texture2D* t = game_.renderer().portrait(f.profile())) {
        float s = (float)t->width;
        Rectangle src{0, 0, left ? s : -s, s};
        DrawTexturePro(*t, src, {px, 30, 120, 120}, {0, 0}, 0, WHITE);
    }

    // name plate
    float nx = left ? 176.0f : W - 176.0f;
    ui::Align al = left ? ui::Align::Left : ui::Align::Right;
    ui::textShadow(f.profile().name, nx, 22, 40, ui::kWhite, al);
    ui::text(f.profile().styleName, left ? nx + ui::measure(f.profile().name, 40, true).x + 16
                                         : nx - ui::measure(f.profile().name, 40, true).x - 16,
             38, 20, ui::kGray, al);

    // HP gauge
    float gx = left ? 176.0f : W - 176.0f - barW;
    float hp = f.getHealth() / 100.0f;
    Color hpCol = hp > 0.5f ? Color{250, 210, 40, 255}
                            : ui::lerpColor(Color{230, 40, 30, 255}, Color{250, 210, 40, 255}, hp * 2);
    ui::gauge({gx, 74, barW, 32}, hp, hpGhost_[i] / 100.0f, hpCol, !left, left ? 14.0f : -14.0f);

    // stamina gauge
    float sw = 470;
    float sx = left ? 176.0f : W - 176.0f - sw;
    float st = f.getStamina() / 100.0f;
    Color stCol = st < 0.2f ? (std::fmod(time_, 0.5f) < 0.25f ? ui::kRed : Color{120, 30, 30, 255})
                            : Color{60, 190, 230, 255};
    ui::gauge({sx, 118, sw, 14}, st, st, stCol, !left, left ? 6.0f : -6.0f);
    ui::text("ST", left ? sx + sw + 14 : sx - 14, 112, 22, ui::kGray, al, true);

    // special meter
    float cd = f.specialCooldownLeft(), total = std::max(0.01f, f.specialCooldownTotal());
    float ready = 1.0f - std::clamp(cd / total, 0.0f, 1.0f);
    float mx = left ? 176.0f : W - 176.0f - 300;
    DrawRectangle((int)mx, 146, 300, 8, Color{40, 40, 46, 255});
    DrawRectangle(left ? (int)mx : (int)(mx + 300 * (1 - ready)), 146, (int)(300 * ready), 8,
                  ready >= 1 ? ui::kGold : ui::fade(ui::kGold, 0.45f));
    const bool human = !externallyDriven() && !match_->isSpectate() && (i == 0 || match_->isVersus());
    std::string sp = ready >= 1 && human ? f.profile().specialName + "  [" + specialKey(i) + "] READY"
                     : ready >= 1        ? f.profile().specialName + "  READY"
                                         : f.profile().specialName;
    ui::text(sp, left ? mx : mx + 300, 160, 20, ready >= 1 ? ui::kGold : ui::kDim, al, true);

    // body damage meter
    drawBodyMeter(i, left ? 40.0f + 40 : W - 40.0f - 80, 170);

    // combo counter on the fighter's side
    if (comboTimer_[i] > 0 && !comboText_[i].empty()) {
        float a = std::min(1.0f, comboTimer_[i] / 0.3f);
        float cx = left ? 60.0f : W - 60.0f;
        ui::textShadow(comboText_[i], cx, 300, 54, ui::fade(ui::kGold, a), al);
    }
}

void BattleScreen::drawClock() {
    float cx = kVirtualWidth * 0.5f;
    const RoundManager& rm = match_->rounds();
    ui::slantRect(cx - 120, 20, 240, 132, 0, ui::fade(ui::kBlack, 0.92f));
    DrawRectangle((int)(cx - 120), 20, 240, 34, ui::kRed);
    if (match_->isTraining()) {
        ui::text("TRAINING", cx, 24, 26, ui::kWhite, ui::Align::Center, true, 3.0f);
        ui::text("--:--", cx, 62, 76, ui::kWhite, ui::Align::Center, true);
        return;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "ROUND %d OF %d", rm.round(), rm.maxRounds());
    ui::text(buf, cx, 24, 26, ui::kWhite, ui::Align::Center, true, 2.0f);
    int secs = rm.displaySeconds();
    bool urgent = rm.phase() == RoundManager::Phase::Fighting && rm.timeLeft() <= 10.0f;
    Color c = urgent && std::fmod(time_, 0.6f) < 0.3f ? ui::kRed : ui::kWhite;
    ui::text(clockText(secs), cx, 58, 80, c, ui::Align::Center, true);
    // billing under the clock
    const GameSession& s = game_.session();
    const ChampionshipLadder& lad = game_.profile().championship;
    std::string tag = match_->isVersus() && !externallyDriven() ? "VERSUS" : "";
    if (s.exhibition()) tag = "EXHIBITION";
    if (s.tournament() && s.tournamentBout >= 0) tag = std::string("TOURNAMENT ") + Tournament::stageName(s.tournamentBout);
    if (s.championship() && lad.active() && !lad.isChampion()) tag = lad.currentBout().billing;
    const bool title = tag == "TITLE FIGHT";
    if (match_->advancedRules()) tag = tag.empty() ? "ADVANCED RULES" : tag + "  |  ADVANCED RULES";
    if (!tag.empty()) {
        float w = ui::measure(tag, 22, true, 3.0f).x + 40;
        ui::slantRect(cx - w / 2, 156, w, 32, 10, title ? ui::kGold : ui::fade(ui::kBlack, 0.85f));
        ui::text(tag, cx, 160, 22, title ? ui::kBlack : ui::kGold, ui::Align::Center, true, 3.0f);
    }
}

void BattleScreen::drawCommentary() {
    if (!commentary_.enabled() || commentaryLines_.empty()) return;
    float y = 332.0f;
    for (auto it = commentaryLines_.rbegin(); it != commentaryLines_.rend(); ++it) {
        const float age = match_->fightSeconds() - it->time;
        const float alpha = match_->isOver() ? 1.0f : std::clamp(1.0f - (age - 3.0f) / 1.0f, 0.0f, 1.0f);
        if (alpha <= 0) continue;
        ui::textShadow(it->text, kVirtualWidth * 0.5f, y, it->priority >= 4 ? 30.0f : 24.0f,
                       ui::fade(it->priority >= 4 ? ui::kGold : ui::kWhite, alpha * (y > 332.0f ? 0.7f : 1.0f)), ui::Align::Center);
        y += 36;
    }
}

bool BattleScreen::prepareHighlight() {
    const MatchResult& r = match_->result();
    if (replay_ || live_ || hlOverflow_ || hlLog_.empty() || match_->config().seed == 0) return false;
    if (game_.profile().highlight == 0) return false;
    if (r.method != FinishMethod::KO && r.method != FinishMethod::TKO && r.method != FinishMethod::Submission) return false;
    int index[2] = {-1, -1};
    for (int i = 0; i < 2; ++i)
        for (int k = 0; k < FighterFactory::count(); ++k)
            if (FighterFactory::roster()[static_cast<std::size_t>(k)].id == match_->fighter(i).profile().id) index[i] = k;
    if (index[0] < 0 || index[1] < 0) return false;
    auto build = [&]() { return std::make_unique<Match>(FighterFactory::create(index[0]), FighterFactory::create(index[1]), match_->config()); };
    // 1) verify: the recorded stream must reproduce the real final state exactly
    auto check = build();
    std::size_t finish = 0;                                  // index just after the update that ended the fight
    for (std::size_t i = 0; i < hlLog_.size(); ++i) {
        check->update(hlLog_[i].dt, hlLog_[i].a, hlLog_[i].b);
        if (!finish && check->isOver()) finish = i + 1;
    }
    const Observation real = FightEnv::observe(*match_), again = FightEnv::observe(*check);
    if (hashObservationV2(real, &match_->advanced()) != hashObservationV2(again, &check->advanced())) {
        TraceLog(LOG_WARNING, "highlight skipped: re-simulation differs from the match");
        return false;
    }
    // 2) re-simulate up to the start of the clip (1.8 s or 3.6 s of fight before the finish), then play the
    //    clip and a short moment after the finish slowly
    if (finish == 0) return false;
    float after = 0.0f;
    hlEnd_ = finish;
    while (hlEnd_ < hlLog_.size() && after < 0.6f) after += hlLog_[hlEnd_++].dt;
    float tail = 0.0f;
    std::size_t start = finish;
    const float length = game_.profile().highlight == 2 ? 3.6f : 1.8f;
    while (start > 0 && tail < length) tail += hlLog_[--start].dt;
    hlMatch_ = build();
    for (std::size_t i = 0; i < start; ++i) { hlMatch_->update(hlLog_[i].dt, hlLog_[i].a, hlLog_[i].b); hlMatch_->drainEvents(); }
    for (int i = 0; i < 2; ++i) { hlAnim_[i] = AnimationController{}; hlAnim_[i].update(hlMatch_->fighter(i), 1.0f, false); }
    hlIndex_ = start; hlClock_ = 0.0f;
    hlTitle_ = r.method == FinishMethod::KO ? "KO" : r.method == FinishMethod::TKO ? "TKO" : "SUBMISSION";
    TraceLog(LOG_INFO, "HIGHLIGHT: verified re-simulation, playing steps %d..%d of %d", (int)start, (int)hlEnd_, (int)hlLog_.size());
    return true;
}

void BattleScreen::updateHighlight(float dt) {
    InputManager& in = game_.input();
    hlClock_ += dt;
    const bool scriptedSkip = game_.options().capture && game_.captureTag() == "skip_replay";   // capture only
    if ((hlClock_ > 0.3f && (in.confirm() || in.back() || scriptedSkip)) || hlIndex_ >= hlEnd_) {
        TraceLog(LOG_INFO, "HIGHLIGHT: %s at step %d of %d", hlIndex_ >= hlEnd_ ? "finished" : "skipped", (int)hlIndex_, (int)hlEnd_);
        hlState_ = 2;                                        // skipped or finished; the real match is untouched
        hlMatch_.reset();
        return;
    }
    // slow motion: 0.35x of the recorded time
    float budget = dt * 0.35f;
    while (budget > 0 && hlIndex_ < hlEnd_) {
        const auto& s = hlLog_[hlIndex_++];
        hlMatch_->update(s.dt, s.a, s.b); hlMatch_->drainEvents();
        for (int i = 0; i < 2; ++i) hlAnim_[i].update(hlMatch_->fighter(i), s.dt, hlMatch_->isOver());
        budget -= s.dt;
    }
}

void BattleScreen::drawHighlight() {
    game_.art().drawArena(time_, {0, 0});
    scene::drawFighters(game_.renderer().canvas(), *hlMatch_, hlAnim_.data());
    game_.art().drawArenaForeground(time_, {0, 0});
    DrawRectangle(0, 0, kVirtualWidth, 90, Color{0, 0, 0, 170});
    DrawRectangle(0, kVirtualHeight - 90, kVirtualWidth, 90, Color{0, 0, 0, 170});
    ui::textShadow("REPLAY - " + hlTitle_, kVirtualWidth * 0.5f, 26, 44, ui::kGold, ui::Align::Center);
    ui::text("verified re-simulation of the recorded fight  |  any key to skip", kVirtualWidth * 0.5f, kVirtualHeight - 60, 22,
             ui::kGray, ui::Align::Center);
}

// Advanced ruleset: position, stances, grappling progress, submission bar and context controls.
void BattleScreen::drawAdvancedHud() {
    const AdvancedState& s = match_->advanced();
    const float cx = kVirtualWidth * 0.5f;
    auto who = [&](int side) -> std::string {
        if (externallyDriven()) return side == 0 ? "SIDE 0" : "SIDE 1";
        if (match_->isSpectate()) return match_->fighter(side).getName();
        return side == 0 ? "P1" : match_->isVersus() ? "P2" : "CPU";
    };
    auto upper = [](std::string t) { for (char& c : t) c = c == '_' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(c))); return t; };
    std::string position = "STANDING";
    if (s.position == CombatPosition::Clinch) {
        const int ctl = s.clinchControl > 0.3f ? 0 : s.clinchControl < -0.3f ? 1 : -1;
        position = ctl < 0 ? "CLINCH - NEUTRAL" : "CLINCH - " + who(ctl) + " CONTROLS";
    } else if (s.position == CombatPosition::Ground) {
        position = "GROUND - " + who(s.top) + " ON TOP: " + upper(toString(s.ground));
    }
    ui::textShadow(position, cx, 196, 30, ui::kWhite, ui::Align::Center);
    for (int i = 0; i < 2; ++i) {
        const Fighter& f = match_->fighter(i);
        const float x = i == 0 ? 180.0f : kVirtualWidth - 180.0f;
        const ui::Align al = i == 0 ? ui::Align::Left : ui::Align::Right;
        std::string stance = upper(toString(f.stance()));
        if (f.isSwitchingStance()) stance += " (SWITCHING)";
        ui::text(stance, x, 214, 20, i == 0 ? ui::kRed : ui::kBlue, al, true);
        std::string effort;
        float progress = 0;
        if (s.attempt[i].active() && s.attempt[i].duration > 0) {
            effort = upper(toString(s.attempt[i].action)); progress = std::min(1.0f, s.attempt[i].elapsed / s.attempt[i].duration);
        } else if (s.progressAction[i] != GrappleAction::None) {
            effort = upper(toString(s.progressAction[i])); progress = std::min(1.0f, s.progress[i]);
        }
        if (!effort.empty()) {
            const float bx = i == 0 ? x : x - 220;
            DrawRectangle((int)bx, 244, 220, 10, Color{30, 30, 34, 220});
            DrawRectangle((int)bx, 244, (int)(220 * progress), 10, i == 0 ? ui::kRed : ui::kBlue);
            ui::text(effort, i == 0 ? bx : bx + 220, 258, 18, ui::kWhite, al, true);
        }
    }
    if (s.submission.active()) {
        const float w = 520, x = cx - w * 0.5f, y = 240;
        DrawRectangle((int)x - 4, (int)y - 4, (int)w + 8, 30, Color{0, 0, 0, 200});
        DrawRectangle((int)x, (int)y, (int)(w * std::min(1.0f, s.submission.progress)), 22, ui::kRed);
        ui::textShadow(upper(toString(s.submission.kind)) + " - " + who(s.submission.attacker) + " " +
                       std::to_string(static_cast<int>(s.submission.progress * 100)) + "%", cx, y + 30, 24, ui::kWhite, ui::Align::Center);
    }
    // context-sensitive controls for the solo human player (side 0); local versus shows the key strips only
    if (!externallyDriven() && !match_->isSpectate() && !match_->isVersus() && !replay_) {
        std::string hint;
        const bool top = s.top == 0;
        if (s.submission.active()) hint = s.submission.attacker == 0 ? "KEEP HOLDING GRAB TO FINISH" : "HOLD GRAB OR GUARD: DEFEND THE SUBMISSION";
        else if (s.position == CombatPosition::Clinch) hint = "HOLD GRAB: CONTROL  |  GRAB + BACK: BREAK  |  GRAB + FORWARD: TAKEDOWN  |  KICK: KNEE  |  PUNCH: SHORT PUNCH";
        else if (s.position == CombatPosition::Ground && top) hint = "HOLD GRAB: ADVANCE  |  + UP: CHOKE  |  + DOWN: ARMBAR  |  + BACK: STAND UP  |  PUNCH: GROUND STRIKE";
        else if (s.position == CombatPosition::Ground) hint = "HOLD GRAB: ESCAPE  |  GRAB + FORWARD: SWEEP  |  + BACK: STAND UP  |  + UP / DOWN: CHOKE / ARMBAR  |  GUARD: COVER";
        else hint = "GRAB: TAKEDOWN  |  GRAB + BACK: CLINCH  |  GUARD + DOWN: SPRAWL  |  GUARD + GRAB: SWITCH STANCE  |  DASH + STRIKE: FEINT";
        ui::text(hint, cx, kVirtualHeight - 84, 20, ui::kGold, ui::Align::Center, true);
    }
}

void BattleScreen::drawBottomBar() {
    float W = kVirtualWidth, H = kVirtualHeight;
    DrawRectangleGradientV(0, (int)H - 86, (int)W, 86, ui::fade(BLACK, 0.0f), ui::fade(BLACK, 0.9f));
    const InputManager& in = game_.input();
    auto hints = [&](KeyLayout l, bool full) {
        std::vector<KeyHint> k;
        k.push_back({in.keyLabel(l, PadAction::Left) + "/" + in.keyLabel(l, PadAction::Right), "MOVE"});
        k.push_back({in.keyLabel(l, PadAction::Punch), "PUNCH"});
        k.push_back({in.keyLabel(l, PadAction::Kick), "KICK"});
        k.push_back({in.keyLabel(l, PadAction::Grapple), "GRAB"});
        k.push_back({in.keyLabel(l, PadAction::Special), "SPECIAL"});
        k.push_back({in.keyLabel(l, PadAction::Guard), "GUARD"});
        if (full) {
            k.push_back({in.keyLabel(l, PadAction::Up), "SLIP"});
            k.push_back({in.keyLabel(l, PadAction::Down), "DUCK"});
            k.push_back({in.keyLabel(l, PadAction::Dash), "DASH"});
            k.push_back({"ESC", "PAUSE"});
        }
        return k;
    };
    if (replay_) {
        char sp[32];
        std::snprintf(sp, sizeof(sp), "SPEED x%g", spectateSpeed_);
        std::vector<KeyHint> k{{"TAB", sp}, {"ESC", "PAUSE"}};
        drawKeyStrip(k.data(), (int)k.size(), 40, H - 52, false);
        std::string label = replay_->trace().header.label.empty() ? "SDK REPLAY" : "REPLAY  |  " + replay_->trace().header.label;
        if (label.size() > 70) label = label.substr(0, 67) + "...";
        ui::text(label, W - 40, H - 46, 20, ui::kGold, ui::Align::Right, true, 2.0f);
    } else if (live_) {
        std::vector<KeyHint> k{{"ESC", "MENU"}};
        drawKeyStrip(k.data(), (int)k.size(), 40, H - 52, false);
        ui::text("LIVE  |  PYTHON-CONTROLLED  |  RENDERING NEVER ADVANCES THE SIMULATION", W - 40, H - 46, 20, ui::kGold,
                 ui::Align::Right, true, 2.0f);
    } else if (match_->isSpectate()) {
        std::vector<KeyHint> k{{"TAB", "SPEED x" + std::to_string(static_cast<int>(spectateSpeed_))}, {"ESC", "PAUSE"}};
        drawKeyStrip(k.data(), (int)k.size(), 40, H - 52, false);
        ui::text("EXHIBITION  |  AI VS AI", W - 40, H - 46, 20, ui::kGold, ui::Align::Right, true, 3.0f);
    } else if (match_->isVersus()) {
        auto p1 = hints(KeyLayout::VersusP1, false);
        auto p2 = hints(KeyLayout::VersusP2, false);
        drawKeyStrip(p1.data(), (int)p1.size(), 40, H - 52, false);
        drawKeyStrip(p2.data(), (int)p2.size(), W - 40, H - 52, true);
    } else if (game_.profile().controls == ControlScheme::Simple) {
        auto k = hints(KeyLayout::Solo, true);
        float end = drawKeyStrip(k.data(), (int)k.size(), 40, H - 52, false);
        const char* tip = "HOLD A DIRECTION FOR OTHER STRIKES";
        if (end + ui::measure(tip, 18, true).x + 20 < W - 40)
            ui::text(tip, W - 40, H - 46, 18, ui::kDim, ui::Align::Right, true);
    } else {
        static const KeyHint keys[] = {{"A/D", "MOVE"}, {"J", "JAB"},  {"K", "CROSS"},  {"L", "HOOK"},   {"U", "UPPER"},
                                       {"H", "BODY"},   {"N", "LOW"},  {"B", "MID"},    {"M", "HIGH"},   {"SPACE", "GUARD"},
                                       {"W", "SLIP"},   {"S", "DUCK"}, {"O", "SPECIAL"},{"T", "TKDN"},   {"ESC", "PAUSE"}};
        drawKeyStrip(keys, 15, 40, H - 52, false);
    }
    // notification feed (bottom centre, above the key strip)
    if (noticeTimer_ > 0 && !notice_.empty()) {
        float a = std::min(1.0f, noticeTimer_ / 0.3f);
        float w = ui::measure(notice_, 40, true).x + 80;
        ui::slantRect(W / 2 - w / 2, H - 150, w, 56, 16, ui::fade(ui::kBlack, 0.85f * a));
        DrawRectangle((int)(W / 2 - w / 2) + 8, (int)H - 150, 6, 56, ui::fade(noticeColor_, a));
        ui::text(notice_, W / 2 + 8, H - 144, 40, ui::fade(noticeColor_, a), ui::Align::Center, true);
    }
}

float BattleScreen::drawKeyStrip(const KeyHint* keys, int n, float x, float y, bool alignRight) {
    auto capW = [](const std::string& k) { return std::max(34.0f, ui::measure(k, 20, true).x + 18); };
    if (alignRight) {
        float total = 0;
        for (int i = 0; i < n; ++i) total += capW(keys[i].key) + 8 + ui::measure(keys[i].action, 20, true).x + 22;
        x -= total - 22;
    }
    for (int i = 0; i < n; ++i) {
        ui::keyCap(x, y, keys[i].key, 34);
        x += capW(keys[i].key) + 8;
        ui::text(keys[i].action, x, y + 6, 20, ui::kGray, ui::Align::Left, true);
        x += ui::measure(keys[i].action, 20, true).x + 22;
    }
    return x;
}

void BattleScreen::drawBanner() {
    if (banner_.t >= banner_.life || banner_.text.empty()) return;
    float k = banner_.t / banner_.life;
    float in = std::min(1.0f, banner_.t / 0.18f);
    float out = k > 0.8f ? 1.0f - (k - 0.8f) / 0.2f : 1.0f;
    float a = in * out;
    float scale = 1.6f - 0.6f * (1.0f - std::pow(1.0f - in, 3.0f));
    float cy = kVirtualHeight * 0.40f;
    // band behind the text
    DrawRectangle(0, (int)(cy - 20), kVirtualWidth, (int)(banner_.size * 1.05f + 40), ui::fade(BLACK, 0.45f * a));
    DrawRectangle(0, (int)(cy - 20), kVirtualWidth, 4, ui::fade(banner_.color, a));
    DrawRectangle(0, (int)(cy + banner_.size * 1.05f + 16), kVirtualWidth, 4, ui::fade(banner_.color, a));
    ui::textShadow(banner_.text, kVirtualWidth * 0.5f, cy, banner_.size * scale * 0.85f,
                   ui::fade(banner_.color, a), ui::Align::Center);
    if (!banner_.sub.empty())
        ui::text(banner_.sub, kVirtualWidth * 0.5f, cy + banner_.size * 0.95f + 34, 34,
                 ui::fade(ui::kWhite, a), ui::Align::Center, true, 3.0f);
}

void BattleScreen::drawRoundBreak() {
    const RoundManager& rm = match_->rounds();
    if (rm.phase() != RoundManager::Phase::Break || match_->isOver()) return;
    if (rm.phaseTime() < 1.2f) return;   // let the "TIME!" banner play first
    float W = kVirtualWidth;
    float a = std::min(1.0f, (rm.phaseTime() - 1.2f) / 0.3f);
    float w = 1100, h = 600, x = (W - w) / 2, y = 250;
    ui::slantRect(x, y, w, h, 0, ui::fade(ui::kPanel, 0.95f * a));
    DrawRectangle((int)x, (int)y, (int)w, 6, ui::fade(ui::kRed, a));
    char buf[48];
    std::snprintf(buf, sizeof(buf), "END OF ROUND %d", rm.round());
    ui::textShadow(buf, W / 2, y + 26, 56, ui::fade(ui::kWhite, a), ui::Align::Center);
    struct Row { const char* label; std::string a, b; };
    const FightStatistics& s0 = match_->stats(0);
    const FightStatistics& s1 = match_->stats(1);
    char d0[16], d1[16];
    std::snprintf(d0, sizeof(d0), "%.0f", s0.roundDamage());
    std::snprintf(d1, sizeof(d1), "%.0f", s1.roundDamage());
    Row rows[] = {
        {"STRIKES LANDED", std::to_string(s0.roundLanded()), std::to_string(s1.roundLanded())},
        {"DAMAGE", d0, d1},
        {"KNOCKDOWNS", std::to_string(s0.roundKnockdowns()), std::to_string(s1.roundKnockdowns())},
    };
    ui::text(match_->fighter(0).getName(), x + 60, y + 110, 34, ui::fade(ui::kRed, a), ui::Align::Left, true);
    ui::text(match_->fighter(1).getName(), x + w - 60, y + 110, 34, ui::fade(ui::kBlue, a), ui::Align::Right, true);
    for (int i = 0; i < 3; ++i) {
        float ry = y + 170 + i * 60.0f;
        ui::text(rows[i].label, W / 2, ry, 24, ui::fade(ui::kGray, a), ui::Align::Center, true, 3.0f);
        ui::text(rows[i].a, x + 60, ry - 6, 40, ui::fade(ui::kWhite, a), ui::Align::Left, true);
        ui::text(rows[i].b, x + w - 60, ry - 6, 40, ui::fade(ui::kWhite, a), ui::Align::Right, true);
    }
    drawCornerAdvice(x, y + 380, w, a);
    int next = static_cast<int>(std::ceil(rm.breakTimeLeft()));
    std::snprintf(buf, sizeof(buf), "ROUND %d STARTS IN %d", rm.round() + 1, std::max(0, next));
    ui::text(buf, W / 2, y + h - 56, 28, ui::fade(ui::kGold, a), ui::Align::Center, true, 3.0f);
}

void BattleScreen::drawCornerAdvice(float x, float y, float w, float a) {
    const bool both = match_->isVersus() || match_->isSpectate();
    DrawRectangle((int)x + 40, (int)y, (int)w - 80, 2, ui::fade(ui::kWhite, 0.12f * a));
    ui::text("FROM THE CORNER", x + w / 2, y + 12, 22, ui::fade(ui::kGold, a), ui::Align::Center, true, 4.0f);
    auto column = [&](int side, float cx, float cw, ui::Align al) {
        float lx = al == ui::Align::Left ? cx : cx + cw;
        float ly = y + 50;
        for (const std::string& line : advice_[side]) {
            ui::text("\"" + line + "\"", lx, ly, 24, ui::fade(ui::kWhite, a), al);
            ly += 36;
        }
    };
    if (both) {
        column(0, x + 60, (w - 120) / 2 - 20, ui::Align::Left);
        column(1, x + w / 2 + 20, (w - 120) / 2 - 20, ui::Align::Right);
    } else {
        column(0, x + 60, w - 120, ui::Align::Left);
    }
}

void BattleScreen::drawAdaptiveReads() {
    if (match_->isSpectate() || match_->isTraining()) return;
    for (int side = 0; side < 2; ++side) {
        const AIController* ai = match_->ai(side);
        if (!ai || !ai->adaptive()) continue;
        auto reads = ai->activeReads();
        const bool right = side == 1;
        float pw = 470, px = right ? kVirtualWidth - 140 - pw : 140, py = 200;
        float glow = std::min(1.0f, readFlash_);
        ui::slantRect(px, py, pw, 30 + 30.0f * std::min<size_t>(reads.size(), 2), 0,
                      ui::fade(ui::kBlack, 0.55f + 0.25f * glow));
        DrawRectangle(right ? (int)(px + pw - 4) : (int)px, (int)py, 4, (int)(30 + 30 * std::min<size_t>(reads.size(), 2)),
                      ui::kBlue);
        float tx = right ? px + pw - 16 : px + 16;
        ui::Align al = right ? ui::Align::Right : ui::Align::Left;
        ui::text(reads.empty() ? "CPU IS STUDYING YOU..." : "CPU READS", tx, py + 6, 18,
                 ui::fade(ui::kBlue, 0.9f), al, true, 3.0f);
        for (size_t i = 0; i < reads.size() && i < 2; ++i) {
            float ly = py + 32 + 30.0f * i;
            ui::text(reads[i].text, tx, ly, 20, ui::kWhite, al, true);
            float bw = 60 * std::clamp(reads[i].strength, 0.0f, 1.0f);
            float bx = right ? px + 14 : px + pw - 74;
            DrawRectangle((int)bx, (int)ly + 8, 60, 6, Color{45, 45, 52, 255});
            DrawRectangle((int)bx, (int)ly + 8, (int)bw, 6, ui::kBlue);
        }
    }
}

// Replay status under the clock: progress and whether every step reproduced the recorded state hash.
void BattleScreen::drawReplayHud() {
    const float cx = kVirtualWidth * 0.5f;
    const bool ok = replay_->verified();
    char buf[96];
    if (ok)
        std::snprintf(buf, sizeof(buf), "REPLAY  |  STEP %d / %d  |  VERIFIED", replay_->stepIndex(), replay_->stepCount());
    else
        std::snprintf(buf, sizeof(buf), "REPLAY  |  MISMATCH AT STEP %d", replay_->mismatchAt());
    float w = ui::measure(buf, 22, true, 2.0f).x + 40;
    ui::slantRect(cx - w / 2, 192, w, 32, 10, ok ? ui::fade(ui::kBlack, 0.85f) : ui::kRed);
    ui::text(buf, cx, 196, 22, ok ? ui::kGreen : ui::kWhite, ui::Align::Center, true, 2.0f);
}

// Live status under the clock: session, step, throughput, policy wait, controllers and connection.
void BattleScreen::drawLiveHud() {
    const LiveSession* s = live_->protocol().viewSession();
    if (!s) return;
    const float cx = kVirtualWidth * 0.5f;
    const double now = LiveServer::monotonicSeconds();
    char buf[200];
    Color bg = ui::fade(ui::kBlack, 0.85f), fg = ui::kGreen;
    const int rate = static_cast<int>(s->stepTimes.size());
    if (s->paused) {
        std::snprintf(buf, sizeof(buf), "LIVE  |  %s  |  STEP %lld  |  PAUSED BY CLIENT", s->id.c_str(), s->step);
        fg = ui::kGold;
    } else if (s->category == "running" && s->waitingSince >= 0 && now - s->waitingSince > 0.25) {
        std::snprintf(buf, sizeof(buf), "LIVE  |  %s  |  STEP %lld  |  WAITING FOR POLICY %.1f s (SIMULATED TIME FROZEN)",
                      s->id.c_str(), s->step, now - s->waitingSince);
        fg = ui::kGold;
    } else if (s->category == "running") {
        std::snprintf(buf, sizeof(buf), "LIVE  |  %s  |  STEP %lld  |  %d STEPS/S", s->id.c_str(), s->step, rate);
    } else {
        std::snprintf(buf, sizeof(buf), "LIVE  |  %s  |  STEP %lld  |  %s%s%s", s->id.c_str(), s->step,
                      s->category == "natural" ? "FINISHED" : s->category == "truncated" ? "TRUNCATED (STEP BUDGET)"
                      : s->category == "failed" ? "FAILED: " : s->category.c_str(),
                      s->category == "failed" ? s->failure.c_str() : "", "");
        if (s->category == "failed") { bg = ui::kRed; fg = ui::kWhite; }
    }
    float w = ui::measure(buf, 22, true, 2.0f).x + 40;
    ui::slantRect(cx - w / 2, 192, w, 32, 10, bg);
    ui::text(buf, cx, 196, 22, fg, ui::Align::Center, true, 2.0f);
    for (int i = 0; i < 2; ++i) {
        const LiveController& c = s->controllers[i];
        const bool attached = !c.external || s->sideConn[i] >= 0;
        std::string who = (c.name.empty() ? std::string(c.external ? "external policy" : "native AI") : c.name);
        if (who.size() > 32) who = who.substr(0, 29) + "...";
        std::snprintf(buf, sizeof(buf), "SIDE %d: %s  [%s%s]", i, who.c_str(), c.spec.c_str(),
                      c.external ? (attached ? ", connected" : ", DISCONNECTED") : ", privileged reference");
        ui::text(buf, i == 0 ? 60.0f : kVirtualWidth - 60.0f, 236, 20, attached ? ui::kWhite : ui::kRed,
                 i == 0 ? ui::Align::Left : ui::Align::Right, true, 1.5f);
    }
    std::snprintf(buf, sizeof(buf), "SERVER %s:%d  |  CLIENTS %d  |  POLICY WAIT %.1f MS", live_->host().c_str(), live_->port(),
                  live_->protocol().connectionCount(), s->lastPolicySeconds * 1000.0);
    ui::text(buf, cx, 268, 18, ui::fade(ui::kWhite, 0.75f), ui::Align::Center, true, 1.5f);
}

void BattleScreen::drawLiveWaiting() {
    const float W = kVirtualWidth, H = kVirtualHeight;
    DrawRectangleGradientV(0, 0, (int)W, (int)H, Color{12, 14, 22, 255}, Color{30, 8, 12, 255});
    ui::textShadow("LIVE SIMULATION", W / 2, 230, 96, ui::kWhite, ui::Align::Center);
    char buf[160];
    std::snprintf(buf, sizeof(buf), "Listening on %s:%d  (protocol %d, local only)", live_->host().c_str(), live_->port(),
                  kLiveProtocolVersion);
    ui::text(buf, W / 2, 380, 34, ui::kGold, ui::Align::Center, true);
    std::snprintf(buf, sizeof(buf), "Connected clients: %d   |   waiting for a Python client to create a session",
                  live_->protocol().connectionCount());
    ui::text(buf, W / 2, 440, 26, ui::kWhite, ui::Align::Center, true);
    const char* lines[] = {
        "from ufc_env.client import SimulationClient",
        "client = SimulationClient(port=PORT)",
        "match = client.create_match(0, 1, controllers=(\"external\", \"native:Hard\"))",
        "observations = match.reset(seed=42)",
        "transition = match.step({\"fighter_0\": action})",
    };
    for (int i = 0; i < 5; ++i) ui::text(lines[i], W / 2 - 520, 540 + i * 44.0f, 26, ui::kGreen, ui::Align::Left, false);
    ui::text("The window only shows the authoritative session; simulation advances only on client requests.",
             W / 2, H - 120, 22, ui::fade(ui::kWhite, 0.7f), ui::Align::Center, true);
    ui::text("ESC: menu", W / 2, H - 80, 22, ui::fade(ui::kWhite, 0.7f), ui::Align::Center, true);
}

void BattleScreen::drawPause() {
    float W = kVirtualWidth, H = kVirtualHeight;
    DrawRectangle(0, 0, (int)W, (int)H, ui::fade(BLACK, 0.72f));
    ui::textShadow("PAUSED", W / 2, 260, 110, ui::kWhite, ui::Align::Center);
    const char* items[] = {"RESUME", live_ ? "QUIT VIEWER (STOPS SERVER)" : replay_ ? "RESTART REPLAY" : "RESTART FIGHT",
                           "MAIN MENU"};
    for (int i = 0; i < (live_ ? 2 : 3); ++i) {
        Rectangle r{W * 0.5f - 300, 430 + i * 120.0f, 600, 96};
        ui::menuButton(game_, r, items[i], pauseSel_ == i);
    }
}

void BattleScreen::draw() {
    if (live_ && !match_) {
        drawLiveWaiting();
        if (paused_) drawPause();
        return;
    }
    if (!match_) return;
    if (hlState_ == 1) { drawHighlight(); return; }
    drawWorld();
    drawCommentary();
    drawFighterPanel(0);
    drawFighterPanel(1);
    drawClock();
    drawBottomBar();
    if (!externallyDriven()) drawAdaptiveReads();
    if (match_->advancedRules()) drawAdvancedHud();
    drawRoundBreak();
    if (replay_) drawReplayHud();
    if (live_) drawLiveHud();
    drawBanner();
    if (match_->isTraining()) {
        ui::text("TRAINING MODE  |  the opponent never goes down  |  ESC for menu", kVirtualWidth * 0.5f,
                 166, 22, ui::kGold, ui::Align::Center, true, 2.0f);
    }
    if (paused_) drawPause();
}
