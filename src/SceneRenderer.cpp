#include "SceneRenderer.h"
#include "FigureArt.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace scene {
void drawArena(Canvas& canvas) {
    int w = 0, h = 0;
    if (canvas.imageSize("backgrounds/octagon.png", w, h)) {
        // the game draws the arena slightly oversized so camera shake never reveals edges
        canvas.image("backgrounds/octagon.png", RectF{0, 0, static_cast<float>(w), static_cast<float>(h)},
                     RectF{-20, -12, kVirtualWidth + 40.0f, kVirtualHeight + 24.0f}, kWhite, false);
        return;
    }
    canvas.rectGradientV(RectF{-20, -60, kVirtualWidth + 40.0f, 830}, RGBA{4, 4, 7, 255}, RGBA{22, 20, 26, 255});
    canvas.rectGradientV(RectF{-20, 770, kVirtualWidth + 40.0f, 400}, RGBA{58, 56, 60, 255}, RGBA{30, 29, 33, 255});
}
void drawArenaForeground(Canvas& canvas) {
    for (int side = 0; side < 2; ++side) {
        const float x = side == 0 ? 30.0f : kVirtualWidth - 30.0f;
        canvas.rect(RectF{static_cast<float>(static_cast<int>(x) - 34), 0, 68, static_cast<float>(kVirtualHeight)}, RGBA{6, 6, 8, 250});
        canvas.rect(RectF{static_cast<float>(static_cast<int>(x) - 26), 0, 6, static_cast<float>(kVirtualHeight)}, RGBA{50, 50, 58, 255});
    }
    canvas.rectGradientV(RectF{0, kVirtualHeight - 90.0f, static_cast<float>(kVirtualWidth), 90}, RGBA{0, 0, 0, 0}, RGBA{0, 0, 0, 170});
}
namespace {
// ---- advanced-ruleset presentation (game and RGB observations share it). Painted sprites exist only for
// standing techniques, so clinch, shots, sprawls and every ground position use the procedural figure art with
// a pose per position and role. Poses are in fighter-local space (+x toward the facing direction, feet at y 0).
Pose lyingPose(bool faceDown) {
    Pose p = AnimationController::stancePose();
    p.hip = {0, -160}; p.torsoLean = 0; p.headTilt = faceDown ? 10.0f : -10.0f;
    p.leadHand = {-20, 70}; p.rearHand = {10, 80};
    p.leadFoot = {16, 0}; p.rearFoot = {-10, -4};
    p.bodyRotation = faceDown ? 86.0f : -86.0f;
    p.offset = {faceDown ? 30.0f : -30.0f, 132};
    return p;
}
Pose topPose(GroundPosition g, float strike) {
    Pose p = AnimationController::stancePose();
    switch (g) {
    case GroundPosition::FullGuard: p.hip = {-5, -95}; p.torsoLean = 28; p.leadFoot = {24, 0}; p.rearFoot = {-58, 0};
        p.leadHand = {44, 36}; p.rearHand = {36, 30}; break;
    case GroundPosition::HalfGuard: p.hip = {-5, -88}; p.torsoLean = 42; p.leadFoot = {30, 0}; p.rearFoot = {-62, 0};
        p.leadHand = {40, 52}; p.rearHand = {30, 46}; break;
    case GroundPosition::SideControl: p.hip = {-10, -78}; p.torsoLean = 72; p.leadFoot = {10, 0}; p.rearFoot = {-80, 0};
        p.leadHand = {30, 84}; p.rearHand = {12, 78}; break;
    case GroundPosition::Mount: p.hip = {0, -64}; p.torsoLean = 6; p.leadFoot = {36, 0}; p.rearFoot = {-44, 0};
        p.leadHand = {42, -6}; p.rearHand = {34, -14}; break;
    case GroundPosition::BackControl: p.hip = {-20, -80}; p.torsoLean = 58; p.leadFoot = {30, -10}; p.rearFoot = {-40, 0};
        p.leadHand = {50, 30}; p.rearHand = {44, 20}; break;
    default: break;
    }
    if (strike > 0) {                       // ground-and-pound wind-up then the punch down
        const float t = std::clamp(strike, 0.0f, 1.0f);
        p.rearHand = t < 0.6f ? Vec2{-10, -40} : Vec2{66, 96};
        p.rearElbowUp = t < 0.6f ? 1.0f : 0.0f;
    }
    return p;
}
Pose bottomPose(GroundPosition g) {
    Pose p = lyingPose(g == GroundPosition::BackControl);
    if (g == GroundPosition::FullGuard || g == GroundPosition::HalfGuard) {   // legs up around the opponent
        p.leadFoot = {70, -30}; p.rearFoot = {g == GroundPosition::FullGuard ? 64.0f : 10.0f, -50};
        p.leadHand = {40, 40};
    }
    return p;
}

struct Drawn { int side; Pose pose; float x, y; int facing; bool figure; };

bool advancedLayout(const Match& match, std::vector<Drawn>& out) {
    const AdvancedState& s = match.advanced();
    const Fighter& f0 = match.fighter(0);
    const Fighter& f1 = match.fighter(1);
    const auto shotPose = [](float t) {
        Pose p = AnimationController::stancePose();
        p.hip = {-5, -158 + 58 * t}; p.torsoLean = 8 + 40 * t;
        p.leadHand = {50, -20 + 60 * t}; p.rearHand = {40, -24 + 60 * t};
        p.leadFoot = {38 + 30 * t, 0}; p.rearFoot = {-48 - 30 * t, 0};
        return p;
    };
    if (s.position == CombatPosition::Standing) {
        bool any = false;
        for (int i = 0; i < 2; ++i) {
            const Fighter& f = match.fighter(i);
            const auto& at = s.attempt[i];
            if (at.action == GrappleAction::Takedown) {
                out.push_back({i, shotPose(at.duration > 0 ? std::min(1.0f, at.elapsed / at.duration) : 1.0f), f.getX(), kFloorY, f.getFacing(), true});
                any = true;
            } else if (s.held[i] == GrappleAction::DefendTakedown && s.attempt[1 - i].action == GrappleAction::Takedown) {
                Pose p = AnimationController::stancePose();   // sprawl: hips back, legs out
                p.hip = {-34, -112}; p.torsoLean = 62; p.leadFoot = {-40, 0}; p.rearFoot = {-96, 0};
                p.leadHand = {36, 64}; p.rearHand = {26, 60};
                out.push_back({i, p, f.getX(), kFloorY, f.getFacing(), true});
                any = true;
            }
        }
        if (!any) return false;
        for (int i = 0; i < 2; ++i)                   // the other fighter keeps its normal (sprite) look
            if (std::none_of(out.begin(), out.end(), [&](const Drawn& d) { return d.side == i; }))
                out.push_back({i, Pose{}, match.fighter(i).getX(), kFloorY, match.fighter(i).getFacing(), false});
        return true;
    }
    if (s.position == CombatPosition::Clinch) {
        for (int i = 0; i < 2; ++i) {
            const Fighter& f = match.fighter(i);
            const float own = i == 0 ? s.clinchControl : -s.clinchControl;
            Pose p = AnimationController::stancePose();
            p.torsoLean = 14 + 10 * own; p.headTilt = 8;
            p.leadHand = {64, -36}; p.rearHand = {58, -26}; p.leadElbowUp = 1;
            p.leadFoot = {30, 0}; p.rearFoot = {-52, 0};
            if (f.attackPhase() == AttackPhase::Active || f.attackPhase() == AttackPhase::Startup) {
                if (f.currentAttack().type == AttackType::Clinch) p.rearFoot = {36, -92};     // knee
                else p.rearHand = {60, -50};
            }
            out.push_back({i, p, f.getX(), kFloorY, f.getFacing(), true});
        }
        (void)f0; (void)f1;
        return true;
    }
    // ground: the bottom fighter lies on the floor, the top fighter is drawn over the bottom fighter's body
    const int top = s.top, bottom = 1 - s.top;
    const Fighter& ft = match.fighter(top);
    const Fighter& fb = match.fighter(bottom);
    const float mid = (ft.getX() + fb.getX()) * 0.5f;
    const int bottomFacing = ft.getX() >= fb.getX() ? 1 : -1;            // lies with the head away from the top fighter
    Pose bp = bottomPose(s.ground);
    float strike = 0.0f;
    if (s.attempt[top].action == GrappleAction::GroundStrike && s.attempt[top].duration > 0)
        strike = std::min(1.0f, s.attempt[top].elapsed / s.attempt[top].duration);
    Pose tp = topPose(s.ground, strike);
    if (s.submission.active()) {
        const bool topAttacks = s.submission.attacker == top;
        if (s.submission.kind == SubmissionKind::Choke) {
            Pose& a = topAttacks ? tp : bp;
            a.leadHand = {18, -46}; a.rearHand = {10, -40}; a.leadElbowUp = a.rearElbowUp = 1;
        } else {                                                       // armbar: legs across, arm extended
            Pose& a = topAttacks ? tp : bp;
            a.leadFoot = {60, -40}; a.rearFoot = {40, -70};
            Pose& d = topAttacks ? bp : tp;
            d.leadHand = {80, -10};
        }
    }
    out.push_back({bottom, bp, mid - bottomFacing * 30.0f, kFloorY, bottomFacing, true});
    out.push_back({top, tp, mid + bottomFacing * 25.0f, kFloorY, -bottomFacing, true});
    return true;
}
}  // namespace

void drawFighters(Canvas& canvas, const Match& match, const AnimationController* anim) {
    if (match.advancedRules()) {
        std::vector<Drawn> layout;
        if (advancedLayout(match, layout)) {
            for (const Drawn& d : layout) figure::drawShadow(canvas, d.x, kFloorY + 4, d.figure && d.pose.bodyRotation != 0 ? 1.3f : 1.0f);
            for (const Drawn& d : layout) {
                const Fighter& f = match.fighter(d.side);
                if (!d.figure) { figure::drawFighter(canvas, f, anim[d.side], f.getX(), kFloorY); continue; }
                const float flash = f.hitFlashTimer() > 0 ? std::min(1.0f, f.hitFlashTimer() / 0.12f) * 0.85f : 0.0f;
                figure::drawFigure(canvas, f.profile(), d.pose, d.x, d.y, d.facing, 1.0f, flash);
            }
            return;
        }
    }
    int first = 0, second = 1;
    if (match.fighter(0).getState() == FighterState::Attacking && match.fighter(1).getState() != FighterState::Attacking) {
        first = 1; second = 0;
    }
    for (int i : {first, second}) figure::drawShadow(canvas, match.fighter(i).getX(), kFloorY + 4, 1.0f);
    for (int i : {first, second}) {
        const Fighter& f = match.fighter(i);
        // advanced rules: a stance switch is shown as a short hop (painted sprites cannot show the lead side)
        const float hop = match.advancedRules() && f.isSwitchingStance() ? 18.0f * std::sin(f.stanceSwitchProgress() * 3.14159f) : 0.0f;
        figure::drawFighter(canvas, f, anim[i], f.getX(), kFloorY - hop);
    }
}
}  // namespace scene

SceneRenderer::SceneRenderer(std::shared_ptr<ImageLibrary> images) : images_(std::move(images)) {}

void SceneRenderer::reset(const Match& match) {
    for (auto& a : anim_) a.reset();
    camZoom_ = 1.0f;
    camX_ = (match.fighter(0).getX() + match.fighter(1).getX()) * 0.5f;
}

void SceneRenderer::advance(const Match& match, float dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    for (int i = 0; i < 2; ++i) anim_[i].update(match.fighter(i), dt, match.isOver());
    // BattleScreen::updateCamera without screen shake
    const float x0 = match.fighter(0).getX(), x1 = match.fighter(1).getX();
    const float mid = (x0 + x1) * 0.5f, dist = std::abs(x1 - x0);
    float targetZoom = std::clamp(1450.0f / (dist + 620.0f), 1.0f, 1.38f);
    if (match.isOver()) targetZoom = std::min(1.45f, targetZoom + 0.1f);
    const float k = 1.0f - std::exp(-4.0f * dt);
    camZoom_ += (targetZoom - camZoom_) * k;
    camX_ += (mid - camX_) * k;
}

RectF SceneRenderer::cameraView(const Match&, const RenderOptions& o) const {
    // Camera2D{offset (960, 600), target (cx, floor - 350 / zoom), zoom}: the visible world rectangle.
    const float zoom = o.camera == RenderOptions::Camera::Broadcast ? camZoom_ : 1.0f;
    const float half = kVirtualWidth * 0.5f / zoom;
    const float cx = o.camera == RenderOptions::Camera::Broadcast
                         ? std::clamp(camX_, half - 10.0f, kVirtualWidth - half + 10.0f) : kVirtualWidth * 0.5f;
    const float ty = kFloorY - 350.0f / zoom;
    return RectF{cx - kVirtualWidth * 0.5f / zoom, ty - 600.0f / zoom, kVirtualWidth / zoom, kVirtualHeight / zoom};
}

std::vector<unsigned char> SceneRenderer::renderRGB(const Match& match, int width, int height, const RenderOptions& o) const {
    width = std::max(1, width); height = std::max(1, height);
    RectF view = cameraView(match, o);
    int renderW = width, renderH = height, offsetY = 0, offsetX = 0;
    const float outAspect = static_cast<float>(width) / height, viewAspect = view.w / view.h;
    if (o.aspect == RenderOptions::Aspect::Crop) {
        if (outAspect < viewAspect) {        // narrower output: crop the sides around the fighters
            const float w = view.h * outAspect;
            const float mid = (match.fighter(0).getX() + match.fighter(1).getX()) * 0.5f;
            view.x = std::clamp(mid - w * 0.5f, view.x, view.x + view.w - w);
            view.w = w;
        } else {                             // wider output: crop top and bottom, keep the floor
            const float h = view.w / outAspect;
            view.y = std::clamp(view.y + (view.h - h) * 0.75f, view.y, view.y + view.h - h);
            view.h = h;
        }
    } else if (o.aspect == RenderOptions::Aspect::Pad) {
        if (outAspect < viewAspect) { renderH = std::max(1, static_cast<int>(std::lround(width / viewAspect))); offsetY = (height - renderH) / 2; }
        else { renderW = std::max(1, static_cast<int>(std::lround(height * viewAspect))); offsetX = (width - renderW) / 2; }
    }
    SoftwareCanvas canvas(renderW, renderH, view, images_);
    canvas.clear(RGBA{6, 6, 9, 255});
    const float sx = renderW / view.w, sy = renderH / view.h;
    if (o.background && o.camera == RenderOptions::Camera::Arena && std::abs(sx - sy) < 1e-6f * sx) {
        // Fast path: the arena drawn once at this scale, then the visible window copied (nearest pixel).
        std::lock_guard<std::mutex> lock(cacheMutex_);
        if (cachedScale_ != sx) {
            const RectF area{-20, -12, kVirtualWidth + 40.0f, kVirtualHeight + 24.0f};
            const int cw = static_cast<int>(std::ceil(area.w * sx)), ch = static_cast<int>(std::ceil(area.h * sx));
            SoftwareCanvas layer(cw, ch, RectF{area.x, area.y, cw / sx, ch / sx}, images_);
            layer.clear(RGBA{6, 6, 9, 255});
            scene::drawArena(layer);
            cachedArena_.width = cw; cachedArena_.height = ch; cachedArena_.pixels = layer.pixels();
            cachedScale_ = sx;
        }
        auto& dst = canvas.pixels();
        for (int y = 0; y < renderH; ++y) {
            const int by = static_cast<int>(std::floor((view.y + (y + 0.5f) / sy + 12.0f) * sx));
            if (by < 0 || by >= cachedArena_.height) continue;
            for (int x = 0; x < renderW; ++x) {
                const int bx = static_cast<int>(std::floor((view.x + (x + 0.5f) / sx + 20.0f) * sx));
                if (bx < 0 || bx >= cachedArena_.width) continue;
                std::memcpy(&dst[(static_cast<std::size_t>(y) * renderW + x) * 4],
                            &cachedArena_.pixels[(static_cast<std::size_t>(by) * cachedArena_.width + bx) * 4], 4);
            }
        }
    } else if (o.background) scene::drawArena(canvas);
    SoftwareCanvas* target = &canvas;
    scene::drawFighters(*target, match, anim_.data());
    if (o.background) scene::drawArenaForeground(*target);
    if (o.markers) {
        for (int i = 0; i < 2; ++i) {
            const Fighter& f = match.fighter(i);
            if (f.isDown()) continue;
            const bool ground = match.advancedRules() && match.advanced().position == CombatPosition::Ground;
            const float hx = f.getX(), hy = ground ? kFloorY - 230.0f : kFloorY - kFighterHeight - 46;
            target->triangle(Vec2{hx - 12, hy}, Vec2{hx, hy + 14}, Vec2{hx + 12, hy}, i == 0 ? RGBA{210, 10, 10, 255} : RGBA{20, 90, 210, 255});
        }
    }
    if (o.hud) {
        SoftwareCanvas screen(renderW, renderH, RectF{0, 0, static_cast<float>(renderW), static_cast<float>(renderH)}, nullptr);
        screen.pixels() = target->pixels();
        const float bw = renderW * 0.38f, bh = std::max(1.0f, renderH * 0.025f), pad = renderW * 0.04f;
        for (int i = 0; i < 2; ++i) {
            const Fighter& f = match.fighter(i);
            const float x = i == 0 ? pad : renderW - pad - bw;
            const float fillH = bw * f.getHealth() / 100.0f, fillS = bw * f.getStamina() / 100.0f;
            screen.rect(RectF{x, pad, bw, bh}, RGBA{40, 40, 40, 255});
            screen.rect(RectF{i == 0 ? x : x + bw - fillH, pad, fillH, bh}, RGBA{220, 40, 30, 255});
            screen.rect(RectF{x, pad + bh * 1.6f, bw, bh * 0.7f}, RGBA{40, 40, 40, 255});
            screen.rect(RectF{i == 0 ? x : x + bw - fillS, pad + bh * 1.6f, fillS, bh * 0.7f}, RGBA{240, 200, 40, 255});
        }
        target->pixels() = screen.pixels();
    }
    std::vector<unsigned char> rgb(static_cast<std::size_t>(width) * height * 3, 0);
    const auto& px = target->pixels();
    for (int y = 0; y < renderH; ++y)
        for (int x = 0; x < renderW; ++x) {
            const std::size_t s = (static_cast<std::size_t>(y) * renderW + x) * 4;
            const std::size_t d = (static_cast<std::size_t>(y + offsetY) * width + x + offsetX) * 3;
            rgb[d] = px[s]; rgb[d + 1] = px[s + 1]; rgb[d + 2] = px[s + 2];
        }
    return rgb;
}
