// Moved from FighterRenderer.cpp (2.3.0) onto the Canvas interface; geometry, colours and draw order are
// unchanged. Triangle winding is handled by each Canvas backend.
#include "FigureArt.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <vector>

namespace {

constexpr float kDeg = 3.14159265f / 180.0f;

Vec2 add(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
Vec2 sub(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
Vec2 mul(Vec2 a, float s) { return {a.x * s, a.y * s}; }
float len(Vec2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
Vec2 norm(Vec2 a) {
    float l = len(a);
    return l > 1e-4f ? Vec2{a.x / l, a.y / l} : Vec2{0, 1};
}
Vec2 rot(Vec2 v, float deg) {
    float c = std::cos(deg * kDeg), s = std::sin(deg * kDeg);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

Vec2 solveIK(Vec2 root, Vec2 target, float l1, float l2, bool useForward, bool pickHigh) {
    Vec2 d = sub(target, root);
    float dist = std::clamp(len(d), 1.0f, l1 + l2 - 0.5f);
    float base = std::atan2(d.y, d.x);
    float cosA = std::clamp((l1 * l1 + dist * dist - l2 * l2) / (2 * l1 * dist), -1.0f, 1.0f);
    float a = std::acos(cosA);
    Vec2 j1 = add(root, Vec2{std::cos(base + a) * l1, std::sin(base + a) * l1});
    Vec2 j2 = add(root, Vec2{std::cos(base - a) * l1, std::sin(base - a) * l1});
    if (useForward) return j1.x > j2.x ? j1 : j2;
    if (pickHigh) return j1.y < j2.y ? j1 : j2;
    return j1.y > j2.y ? j1 : j2;
}

struct Mapper {
    float x, y, scale;
    int facing;
    Vec2 hip;
    float rotation;
    Vec2 offset;
    Vec2 operator()(Vec2 p) const {
        if (rotation != 0.0f) p = add(rot(sub(p, hip), rotation), hip);
        p = add(p, offset);
        return Vec2{x + p.x * facing * scale, y + p.y * scale};
    }
};

struct Painter {
    Canvas& C;
    const Mapper& M;
    float flash;
    float alpha;

    RGBA col(RGBA c) const {
        RGBA r = flash > 0 ? lerpRGBA(c, kWhite, flash) : c;
        r.a = static_cast<unsigned char>(r.a * alpha);
        return r;
    }
    void poly(const std::vector<Vec2>& pts, RGBA c) const {
        if (pts.size() < 3) return;
        Vec2 ctr{0, 0};
        for (auto& p : pts) ctr = add(ctr, p);
        ctr = mul(ctr, 1.0f / pts.size());
        Vec2 centre = M(ctr);
        RGBA k = col(c);
        for (size_t i = 0; i < pts.size(); ++i) C.triangle(centre, M(pts[i]), M(pts[(i + 1) % pts.size()]), k);
    }
    void circle(Vec2 p, float r, RGBA c) const { C.circle(M(p), r * M.scale, col(c)); }
    void line(Vec2 a, Vec2 b, float t, RGBA c) const { C.line(M(a), M(b), t * M.scale, col(c)); }
    void limb(Vec2 a, Vec2 b, float ta, float tb, RGBA c) const {
        Vec2 n = norm(sub(b, a));
        Vec2 p{-n.y, n.x};
        Vec2 a1 = add(a, mul(p, ta * 0.5f)), a2 = sub(a, mul(p, ta * 0.5f));
        Vec2 b1 = add(b, mul(p, tb * 0.5f)), b2 = sub(b, mul(p, tb * 0.5f));
        RGBA k = col(c);
        C.triangle(M(a1), M(a2), M(b2), k);
        C.triangle(M(a1), M(b2), M(b1), k);
        C.circle(M(a), ta * 0.5f * M.scale, k);
        C.circle(M(b), tb * 0.5f * M.scale, k);
    }
    void outlinedLimb(Vec2 a, Vec2 b, float ta, float tb, RGBA c, RGBA outline) const {
        limb(a, b, ta + 5, tb + 5, outline);
        limb(a, b, ta, tb, c);
    }
    void band(Vec2 ctr, Vec2 fwd, Vec2 up, float r0, float r1, float a0, float a1, RGBA c, int steps = 14) const {
        RGBA k = col(c);
        auto P = [&](float r, float a) {
            float rad = a * kDeg;
            return M(add(ctr, add(mul(fwd, std::cos(rad) * r), mul(up, std::sin(rad) * r))));
        };
        for (int i = 0; i < steps; ++i) {
            float t0 = a0 + (a1 - a0) * i / steps, t1 = a0 + (a1 - a0) * (i + 1) / steps;
            Vec2 o0 = P(r1, t0), o1 = P(r1, t1), i0 = P(r0, t0), i1 = P(r0, t1);
            C.triangle(o0, i0, i1, k);
            C.triangle(o0, i1, o1, k);
        }
    }
};

struct Skeleton {
    Vec2 hip, neck, head, up, fwd, headUp, headFwd;
    Vec2 shL, shR, elL, elR, hdL, hdR;
    Vec2 hpL, hpR, knL, knR, ftL, ftR;
};

constexpr float kThigh = 88, kShin = 86, kUpperArm = 60, kForearm = 56, kTorso = 104;

Skeleton solve(const Pose& p) {
    Skeleton s;
    s.hip = p.hip;
    float lean = p.torsoLean * kDeg;
    s.up = Vec2{std::sin(lean), -std::cos(lean)};
    s.fwd = Vec2{std::cos(lean), std::sin(lean)};
    s.neck = add(s.hip, mul(s.up, kTorso));
    s.headUp = rot(s.up, p.headTilt);
    s.headFwd = rot(s.fwd, p.headTilt);
    s.head = add(s.neck, mul(s.headUp, 34));
    s.shL = add(s.neck, add(mul(s.fwd, 7), mul(s.up, -10)));
    s.shR = add(s.neck, add(mul(s.fwd, -5), mul(s.up, -8)));
    s.hdL = add(s.shL, p.leadHand);
    s.hdR = add(s.shR, p.rearHand);
    s.elL = solveIK(s.shL, s.hdL, kUpperArm, kForearm, false, p.leadElbowUp > 0.5f);
    s.elR = solveIK(s.shR, s.hdR, kUpperArm, kForearm, false, p.rearElbowUp > 0.5f);
    auto reach = [](Vec2, Vec2 el, Vec2 hd) { return add(el, mul(norm(sub(hd, el)), kForearm)); };
    s.hdL = reach(s.shL, s.elL, s.hdL);
    s.hdR = reach(s.shR, s.elR, s.hdR);
    s.hpL = add(s.hip, mul(s.fwd, 6));
    s.hpR = add(s.hip, mul(s.fwd, -6));
    s.ftL = p.leadFoot;
    s.ftR = p.rearFoot;
    s.knL = solveIK(s.hpL, s.ftL, kThigh, kShin, true, false);
    s.knR = solveIK(s.hpR, s.ftR, kThigh, kShin, true, false);
    s.ftL = add(s.knL, mul(norm(sub(s.ftL, s.knL)), kShin));
    s.ftR = add(s.knR, mul(norm(sub(s.ftR, s.knR)), kShin));
    return s;
}

void drawFoot(const Painter& P, Vec2 knee, Vec2 ankle, float bulk, RGBA skin, RGBA outline) {
    Vec2 shin = norm(sub(ankle, knee));
    Vec2 dir = rot(shin, -90);
    Vec2 toe = add(ankle, mul(dir, 24));
    P.limb(add(ankle, mul(dir, -4)), toe, 17 * bulk + 5, 11 + 5, outline);
    P.limb(add(ankle, mul(dir, -4)), toe, 17 * bulk, 11, skin);
}

void drawArm(const Painter& P, Vec2 sh, Vec2 el, Vec2 hd, float bulk, RGBA skin, RGBA glove, RGBA trim, RGBA outline,
             bool tattoo, RGBA ink, bool near) {
    P.outlinedLimb(sh, el, 27 * bulk, 22 * bulk, skin, outline);
    Vec2 mid = add(sh, mul(sub(el, sh), 0.38f));
    P.circle(mid, 13.5f * bulk, skin);
    P.circle(sh, 15.5f * bulk, skin);
    P.outlinedLimb(el, hd, 22 * bulk, 18 * bulk, skin, outline);
    if (tattoo) {
        Vec2 a = add(sh, mul(sub(el, sh), 0.25f));
        Vec2 b = add(sh, mul(sub(el, sh), 0.85f));
        P.line(a, b, 9 * bulk, fadeRGBA(ink, near ? 0.55f : 0.35f));
        Vec2 c = add(el, mul(sub(hd, el), 0.2f));
        Vec2 d = add(el, mul(sub(hd, el), 0.75f));
        P.line(c, d, 7 * bulk, fadeRGBA(ink, near ? 0.45f : 0.3f));
    }
    Vec2 n = norm(sub(el, sh));
    Vec2 perp{-n.y, n.x};
    if (perp.y > 0) perp = mul(perp, -1);
    P.line(add(add(sh, mul(perp, 6 * bulk)), mul(n, 8)), add(el, mul(perp, 5 * bulk)), 3.0f,
           fadeRGBA(kWhite, near ? 0.16f : 0.08f));
    Vec2 fd = norm(sub(hd, el));
    Vec2 wrist = sub(hd, mul(fd, 6));
    P.limb(sub(wrist, mul(fd, 4)), add(wrist, mul(fd, 2)), 20 * bulk, 20 * bulk, trim);
    P.circle(add(hd, mul(fd, 5)), 17.5f * bulk, outline);
    P.circle(add(hd, mul(fd, 5)), 15.0f * bulk, glove);
    P.circle(add(add(hd, mul(fd, 9)), Vec2{0, -4}), 6.0f * bulk, shadeRGBA(glove, 1.6f));
}

void drawLeg(const Painter& P, Vec2 hp, Vec2 kn, Vec2 ft, float bulk, RGBA skin, RGBA outline) {
    P.outlinedLimb(hp, kn, 38 * bulk, 27 * bulk, skin, outline);
    P.outlinedLimb(kn, ft, 27 * bulk, 16 * bulk, skin, outline);
    Vec2 n = norm(sub(ft, kn));
    Vec2 back = rot(n, 90);
    P.circle(add(add(kn, mul(n, 26)), mul(back, 5)), 13.0f * bulk, skin);
    P.circle(kn, 14.5f * bulk, skin);
    drawFoot(P, kn, ft, bulk, skin, outline);
}

std::string fallbackFor(const std::string& s) {
    if (s.size() > 2 && s[s.size() - 2] == '_' && std::isdigit(static_cast<unsigned char>(s.back())))
        return s.substr(0, s.size() - 2);
    if (s == "walk_backward") return "walk_forward";
    if (s == "body_punch") return "hook";
    if (s == "grapple") return "dodge";
    if (s == "kick") return "cross";
    if (s == "guard" || s == "dodge" || s == "hit" || s == "victory" || s == "walk_forward") return "idle";
    if (s == "knockdown") return "hit";
    if (s == "hook" || s == "uppercut") return "cross";
    if (s == "cross") return "jab";
    return "idle";
}

void drawSpriteImage(Canvas& c, const std::string& key, float x, float y, int facing, float scale, float flash,
                     float alpha, float squash) {
    int tw = 0, th = 0;
    if (!c.imageSize(key, tw, th)) return;
    float k = figure::kSpriteWorldHeight / figure::kSpriteRef * scale;
    float w = tw * k, h = th * k * squash;
    RectF src{0, 0, static_cast<float>(tw) * facing, static_cast<float>(th)};
    RectF dst{x - w * 0.5f, y - h, w, h};
    c.image(key, src, dst, fadeRGBA(kWhite, alpha), false);
    if (flash > 0.05f) c.image(key, src, dst, fadeRGBA(kWhite, flash * 0.7f * alpha), true);
}

bool drawSprite(Canvas& c, const Fighter& f, const AnimationController& anim, float x, float y, float scale, float flash) {
    const FighterProfile& p = f.profile();
    if (!figure::hasSprites(c, p)) return false;
    const std::string cur = figure::spriteKey(c, p, anim.spriteName());
    if (cur.empty()) return false;
    int facing = f.getFacing();
    float dx = 0.0f, squash = 1.0f;
    float st = f.stateTime();
    switch (f.getState()) {
        case FighterState::Idle:
        case FighterState::Guarding: squash = 1.0f + 0.008f * std::sin(st * 3.2f); break;
        case FighterState::Walking: squash = 1.0f - 0.012f * std::abs(std::sin(anim.walkCycle())); break;
        case FighterState::Attacking: {
            float t = f.attackPhaseProgress();
            if (f.attackPhase() == AttackPhase::Startup) dx = -6.0f * t;
            else if (f.attackPhase() == AttackPhase::Active) dx = 14.0f;
            else if (f.attackPhase() == AttackPhase::Recovery) dx = 14.0f * (1.0f - t);
            break;
        }
        case FighterState::HitStun: dx = -14.0f * std::max(0.0f, 1.0f - st / 0.3f); break;
        case FighterState::Dodging: squash = 1.0f - 0.05f * std::sin(std::min(1.0f, st / 0.35f) * 3.14159f); break;
        default: break;
    }
    x += dx * facing * scale;
    float blend = anim.spriteBlend();
    if (blend < 1.0f) {
        const std::string prev = figure::spriteKey(c, p, anim.previousSprite());
        if (!prev.empty() && prev != cur) drawSpriteImage(c, prev, x, y, facing, scale, flash, 1.0f - blend, squash);
    }
    drawSpriteImage(c, cur, x, y, facing, scale, flash, blend < 1.0f ? std::max(0.35f, blend) : 1.0f, squash);
    return true;
}

}  // namespace

namespace figure {

bool hasSprites(Canvas& canvas, const FighterProfile& p) {
    int w = 0, h = 0;
    return canvas.imageSize("fighters/" + p.id + "/idle.png", w, h);
}

std::string spriteKey(Canvas& canvas, const FighterProfile& p, std::string name) {
    const std::string base = "fighters/" + p.id + "/";
    int w = 0, h = 0;
    for (int guard = 0; guard < 6; ++guard) {
        if (canvas.imageSize(base + name + ".png", w, h)) return base + name + ".png";
        if (name == "idle") return {};
        name = fallbackFor(name);
    }
    return {};
}

void drawShadow(Canvas& canvas, float x, float y, float scale, float alpha) {
    for (int i = 0; i < 4; ++i) {
        float w = (150 - i * 22) * scale, h = (26 - i * 4) * scale;
        // raylib's DrawEllipse took integer centres; keep that rounding so both backends agree
        canvas.ellipse(Vec2{static_cast<float>(static_cast<int>(x)), static_cast<float>(static_cast<int>(y))}, w * 0.5f,
                       h * 0.5f, RGBA{0, 0, 0, static_cast<unsigned char>((40 + i * 28) * alpha)});
    }
}

void drawFigure(Canvas& canvas, const FighterProfile& prof, const Pose& pose, float x, float y, int facing, float scale,
                float flash, float alpha) {
    const FighterLook& L = prof.look;
    Skeleton s = solve(pose);
    Mapper M{x, y, scale, facing, pose.hip, pose.bodyRotation, pose.offset};
    Painter P{canvas, M, std::clamp(flash, 0.0f, 1.0f), alpha};

    float bulk = L.bulk;
    RGBA skin = L.skin;
    RGBA skinFar = shadeRGBA(skin, 0.78f);
    RGBA outline = shadeRGBA(skin, 0.35f);
    outline.a = 255;
    RGBA trunks = L.trunks, trim = L.trunksTrim, glove = L.gloves, hair = L.hair;
    RGBA ink{28, 44, 58, 255};

    drawArm(P, s.shL, s.elL, s.hdL, bulk, skinFar, shadeRGBA(glove, 0.8f), shadeRGBA(trim, 0.8f), outline, L.tattoos, ink, false);
    drawLeg(P, s.hpL, s.knL, s.ftL, bulk, skinFar, outline);
    P.limb(s.hpL, add(s.hpL, mul(sub(s.knL, s.hpL), 0.55f)), 46 * bulk, 42 * bulk, shadeRGBA(trunks, 0.78f));

    Vec2 u = s.up, f = s.fwd;
    float b = bulk;
    std::vector<Vec2> torso = {
        add(s.neck, add(mul(f, -20 * b), mul(u, 6))),
        add(s.neck, add(mul(f, 14 * b), mul(u, 4))),
        add(s.neck, add(mul(f, 28 * b), mul(u, -22))),
        add(s.neck, add(mul(f, 25 * b), mul(u, -46))),
        add(s.hip, add(mul(f, 22 * b), mul(u, 30))),
        add(s.hip, add(mul(f, 22 * b), mul(u, 2))),
        add(s.hip, add(mul(f, -27 * b), mul(u, 0))),
        add(s.hip, add(mul(f, -22 * b), mul(u, 44))),
        add(s.neck, add(mul(f, -26 * b), mul(u, -30))),
    };
    std::vector<Vec2> torsoOutline;
    for (auto& pnt : torso) {
        Vec2 c = add(s.hip, mul(u, kTorso * 0.5f));
        torsoOutline.push_back(add(pnt, mul(norm(sub(pnt, c)), 3.0f)));
    }
    P.poly(torsoOutline, outline);
    P.poly(torso, skin);
    RGBA def = fadeRGBA(outline, 0.45f);
    P.line(add(s.neck, add(mul(f, 26 * b), mul(u, -24))), add(s.neck, add(mul(f, 10 * b), mul(u, -44))), 2.5f, def);
    for (int i = 0; i < 3; ++i) {
        Vec2 a = add(s.hip, add(mul(f, 21 * b), mul(u, 52 - i * 15)));
        P.line(a, add(a, mul(f, -9)), 2.0f, fadeRGBA(def, 0.7f));
    }
    P.line(add(s.neck, add(mul(f, -6), mul(u, -20))), add(s.hip, add(mul(f, -4), mul(u, 40))), 3.0f, fadeRGBA(def, 0.35f));
    P.circle(add(s.neck, add(mul(f, 16 * b), mul(u, -24))), 10 * b, fadeRGBA(kWhite, 0.08f));
    if (L.tattoos) {
        P.band(add(s.neck, add(mul(f, 10 * b), mul(u, -26))), f, u, 8, 13, 200, 330, fadeRGBA(ink, 0.5f), 8);
        P.line(add(s.neck, add(mul(f, -14), mul(u, -16))), add(s.neck, add(mul(f, -18), mul(u, -60))), 6, fadeRGBA(ink, 0.35f));
    }

    std::vector<Vec2> shorts = {
        add(s.hip, add(mul(f, 25 * b), mul(u, 22))),
        add(s.hip, add(mul(f, 26 * b), mul(u, -8))),
        add(s.hip, add(mul(f, -30 * b), mul(u, -10))),
        add(s.hip, add(mul(f, -25 * b), mul(u, 24))),
    };
    P.poly(shorts, trunks);
    P.line(add(s.hip, add(mul(f, 25 * b), mul(u, 20))), add(s.hip, add(mul(f, -25 * b), mul(u, 22))), 7, shadeRGBA(trunks, 0.55f));
    P.line(add(s.hip, add(mul(f, 18 * b), mul(u, 20))), add(s.hip, add(mul(f, -14 * b), mul(u, 21))), 3, trim);

    drawLeg(P, s.hpR, s.knR, s.ftR, bulk, skin, outline);
    Vec2 shortsEnd = add(s.hpR, mul(sub(s.knR, s.hpR), 0.58f));
    P.limb(s.hpR, shortsEnd, 48 * bulk, 44 * bulk, trunks);
    Vec2 ln = norm(sub(shortsEnd, s.hpR));
    P.line(add(s.hpR, mul(ln, -8)), sub(shortsEnd, mul(ln, 4)), 6, trim);
    P.line(sub(shortsEnd, mul(ln, 2)), shortsEnd, 0.1f, trim);

    Vec2 hu = s.headUp, hf = s.headFwd;
    P.outlinedLimb(add(s.neck, mul(u, -6)), add(s.neck, mul(hu, 20)), 30 * b, 26 * b, skin, outline);
    Vec2 H = s.head;
    const float R = 24.0f;
    P.circle(H, R + 2.5f, outline);
    P.circle(H, R, skin);
    Vec2 jaw = add(H, add(mul(hf, 9), mul(hu, -13)));
    P.circle(jaw, 16.5f, outline);
    P.circle(jaw, 14.5f, skin);
    P.circle(H, R - 1.5f, skin);
    P.circle(add(H, add(mul(hf, -5), mul(hu, -2))), 6.5f, shadeRGBA(skin, 0.8f));
    P.circle(add(H, add(mul(hf, -5), mul(hu, -2))), 3.5f, shadeRGBA(skin, 0.6f));

    switch (L.hairStyle) {
        case 0: P.band(H, hf, hu, R - 5, R + 2, 30, 205, hair); break;
        case 1:
            P.band(H, hf, hu, R - 6, R + 6, 25, 210, hair);
            P.circle(add(H, add(mul(hf, 10), mul(hu, 20))), 9, hair);
            break;
        case 2:
            P.band(H, hf, hu, R - 6, R + 7, 35, 215, hair);
            P.circle(add(H, add(mul(hf, -14), mul(hu, 14))), 11, hair);
            P.line(add(H, add(mul(hf, 12), mul(hu, 26))), add(H, add(mul(hf, -16), mul(hu, 22))), 2, shadeRGBA(hair, 1.8f));
            break;
        case 3: P.circle(add(H, add(mul(hf, 2), mul(hu, 14))), 8, fadeRGBA(kWhite, 0.18f)); break;
        case 4:
            P.band(H, hf, hu, R - 6, R + 4, 30, 210, hair);
            for (int i = 0; i < 6; ++i) {
                float a = (50 + i * 22) * kDeg;
                P.circle(add(H, add(mul(hf, std::cos(a) * (R + 3)), mul(hu, std::sin(a) * (R + 3)))), 7, hair);
            }
            break;
        default: break;
    }
    if (L.beard > 0) {
        RGBA bc = L.beard == 1 ? fadeRGBA(hair, 0.45f) : hair;
        P.band(H, hf, hu, R - 9, R + (L.beard == 2 ? 3 : 0.5f), 190, 300, bc);
        P.band(jaw, hf, hu, 6, 15.5f + (L.beard == 2 ? 3 : 0), 190, 345, bc);
        if (L.beard == 2) P.line(add(H, add(mul(hf, 17), mul(hu, -9))), add(H, add(mul(hf, 26), mul(hu, -9))), 4, hair);
    }
    P.line(add(H, add(mul(hf, 12), mul(hu, 8))), add(H, add(mul(hf, 22), mul(hu, 6))), 3.5f, shadeRGBA(hair, 0.9f));
    P.circle(add(H, add(mul(hf, 17), mul(hu, 2))), 2.6f, RGBA{25, 20, 20, 255});
    std::vector<Vec2> nose = {add(H, add(mul(hf, 22), mul(hu, 3))), add(H, add(mul(hf, 29), mul(hu, -8))),
                              add(H, add(mul(hf, 22), mul(hu, -9)))};
    P.poly(nose, shadeRGBA(skin, 0.92f));
    P.line(add(H, add(mul(hf, 18), mul(hu, -17))), add(H, add(mul(hf, 24), mul(hu, -16))), 2.0f, shadeRGBA(skin, 0.55f));

    drawArm(P, s.shR, s.elR, s.hdR, bulk, skin, glove, trim, outline, L.tattoos, ink, true);
}

void drawFighter(Canvas& canvas, const Fighter& f, const AnimationController& anim, float x, float y, float scale) {
    float flash = f.hitFlashTimer() > 0 ? std::min(1.0f, f.hitFlashTimer() / 0.12f) * 0.85f : 0.0f;
    if (drawSprite(canvas, f, anim, x, y, scale, flash)) return;
    drawFigure(canvas, f.profile(), anim.pose(), x, y, f.getFacing(), scale, flash);
}

}  // namespace figure
