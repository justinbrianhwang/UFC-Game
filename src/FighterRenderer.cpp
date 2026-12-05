#include "FighterRenderer.h"
#include "ResourceManager.h"
#include "UI.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace {

constexpr float kDeg = 3.14159265f / 180.0f;

Vector2 add(Vector2 a, Vector2 b) { return {a.x + b.x, a.y + b.y}; }
Vector2 sub(Vector2 a, Vector2 b) { return {a.x - b.x, a.y - b.y}; }
Vector2 mul(Vector2 a, float s) { return {a.x * s, a.y * s}; }
float len(Vector2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
Vector2 norm(Vector2 a) {
    float l = len(a);
    return l > 1e-4f ? Vector2{a.x / l, a.y / l} : Vector2{0, 1};
}
Vector2 rot(Vector2 v, float deg) {
    float c = std::cos(deg * kDeg), s = std::sin(deg * kDeg);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

Color toColor(RGBA c) { return Color{c.r, c.g, c.b, c.a}; }
Color shade(Color c, float f) {
    auto ch = [f](unsigned char v) {
        return static_cast<unsigned char>(std::clamp(v * f, 0.0f, 255.0f));
    };
    return Color{ch(c.r), ch(c.g), ch(c.b), c.a};
}

// Two-bone IK. Returns the middle joint. `pickHigh`: choose the solution with smaller y,
// `pickForward`: choose the solution with larger x (knees). Exactly one criterion is used.
Vector2 solveIK(Vector2 root, Vector2 target, float l1, float l2, bool useForward, bool pickHigh) {
    Vector2 d = sub(target, root);
    float dist = std::clamp(len(d), 1.0f, l1 + l2 - 0.5f);
    float base = std::atan2(d.y, d.x);
    float cosA = std::clamp((l1 * l1 + dist * dist - l2 * l2) / (2 * l1 * dist), -1.0f, 1.0f);
    float a = std::acos(cosA);
    Vector2 j1 = add(root, Vector2{std::cos(base + a) * l1, std::sin(base + a) * l1});
    Vector2 j2 = add(root, Vector2{std::cos(base - a) * l1, std::sin(base - a) * l1});
    if (useForward) return j1.x > j2.x ? j1 : j2;
    if (pickHigh) return j1.y < j2.y ? j1 : j2;
    return j1.y > j2.y ? j1 : j2;
}

// Everything is built in fighter-local space and mapped to the screen through this.
struct Mapper {
    float x, y, scale;
    int facing;
    Vector2 hip;       // rotation pivot
    float rotation;
    Vector2 offset;
    Vector2 operator()(Vector2 p) const {
        if (rotation != 0.0f) p = add(rot(sub(p, hip), rotation), hip);
        p = add(p, offset);
        return Vector2{x + p.x * facing * scale, y + p.y * scale};
    }
};

struct Painter {
    const Mapper& M;
    float flash;
    float alpha;

    Color col(Color c) const {
        Color r = flash > 0 ? ui::lerpColor(c, WHITE, flash) : c;
        r.a = static_cast<unsigned char>(r.a * alpha);
        return r;
    }
    static void tri(Vector2 a, Vector2 b, Vector2 c, Color k) {
        float cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (cross > 0) std::swap(b, c);
        DrawTriangle(a, b, c, k);
    }
    // Filled polygon in local space (fan from centroid; fine for our near-convex shapes).
    void poly(const std::vector<Vector2>& pts, Color c) const {
        if (pts.size() < 3) return;
        Vector2 ctr{0, 0};
        for (auto& p : pts) ctr = add(ctr, p);
        ctr = mul(ctr, 1.0f / pts.size());
        Vector2 C = M(ctr);
        Color k = col(c);
        for (size_t i = 0; i < pts.size(); ++i)
            tri(C, M(pts[i]), M(pts[(i + 1) % pts.size()]), k);
    }
    void circle(Vector2 p, float r, Color c) const { DrawCircleV(M(p), r * M.scale, col(c)); }
    void line(Vector2 a, Vector2 b, float t, Color c) const {
        DrawLineEx(M(a), M(b), t * M.scale, col(c));
    }
    // Tapered limb segment with rounded ends.
    void limb(Vector2 a, Vector2 b, float ta, float tb, Color c) const {
        Vector2 n = norm(sub(b, a));
        Vector2 p{-n.y, n.x};
        Vector2 a1 = add(a, mul(p, ta * 0.5f)), a2 = sub(a, mul(p, ta * 0.5f));
        Vector2 b1 = add(b, mul(p, tb * 0.5f)), b2 = sub(b, mul(p, tb * 0.5f));
        Color k = col(c);
        tri(M(a1), M(a2), M(b2), k);
        tri(M(a1), M(b2), M(b1), k);
        DrawCircleV(M(a), ta * 0.5f * M.scale, k);
        DrawCircleV(M(b), tb * 0.5f * M.scale, k);
    }
    void outlinedLimb(Vector2 a, Vector2 b, float ta, float tb, Color c, Color outline) const {
        limb(a, b, ta + 5, tb + 5, outline);
        limb(a, b, ta, tb, c);
    }
    // Band between two radii on a circle, angles in degrees in the head frame.
    void band(Vector2 ctr, Vector2 fwd, Vector2 up, float r0, float r1, float a0, float a1,
              Color c, int steps = 14) const {
        Color k = col(c);
        auto P = [&](float r, float a) {
            float rad = a * kDeg;
            return M(add(ctr, add(mul(fwd, std::cos(rad) * r), mul(up, std::sin(rad) * r))));
        };
        for (int i = 0; i < steps; ++i) {
            float t0 = a0 + (a1 - a0) * i / steps, t1 = a0 + (a1 - a0) * (i + 1) / steps;
            Vector2 o0 = P(r1, t0), o1 = P(r1, t1), i0 = P(r0, t0), i1 = P(r0, t1);
            tri(o0, i0, i1, k);
            tri(o0, i1, o1, k);
        }
    }
};

struct Skeleton {
    Vector2 hip, neck, head, up, fwd, headUp, headFwd;
    Vector2 shL, shR, elL, elR, hdL, hdR;      // L = lead (far side), R = rear (near side)
    Vector2 hpL, hpR, knL, knR, ftL, ftR;
};

constexpr float kThigh = 88, kShin = 86, kUpperArm = 60, kForearm = 56, kTorso = 104;

Skeleton solve(const Pose& p) {
    Skeleton s;
    s.hip = p.hip;
    float lean = p.torsoLean * kDeg;
    s.up = Vector2{std::sin(lean), -std::cos(lean)};
    s.fwd = Vector2{std::cos(lean), std::sin(lean)};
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
    // clamp hands to reach
    auto reach = [](Vector2 sh, Vector2 el, Vector2 hd) {
        Vector2 d = sub(hd, el);
        return add(el, mul(norm(d), kForearm));
    };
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

void drawFoot(const Painter& P, Vector2 knee, Vector2 ankle, float bulk, Color skin, Color outline) {
    Vector2 shin = norm(sub(ankle, knee));
    Vector2 dir = rot(shin, -90);
    Vector2 toe = add(ankle, mul(dir, 24));
    P.limb(add(ankle, mul(dir, -4)), toe, 17 * bulk + 5, 11 + 5, outline);
    P.limb(add(ankle, mul(dir, -4)), toe, 17 * bulk, 11, skin);
}

void drawArm(const Painter& P, Vector2 sh, Vector2 el, Vector2 hd, float bulk, Color skin,
             Color glove, Color trim, Color outline, bool tattoo, Color ink, bool near) {
    P.outlinedLimb(sh, el, 27 * bulk, 22 * bulk, skin, outline);
    // biceps / deltoid bulge
    Vector2 mid = add(sh, mul(sub(el, sh), 0.38f));
    P.circle(mid, 13.5f * bulk, skin);
    P.circle(sh, 15.5f * bulk, skin);
    P.outlinedLimb(el, hd, 22 * bulk, 18 * bulk, skin, outline);
    if (tattoo) {
        Vector2 a = add(sh, mul(sub(el, sh), 0.25f));
        Vector2 b = add(sh, mul(sub(el, sh), 0.85f));
        P.line(a, b, 9 * bulk, ui::fade(ink, near ? 0.55f : 0.35f));
        Vector2 c = add(el, mul(sub(hd, el), 0.2f));
        Vector2 d = add(el, mul(sub(hd, el), 0.75f));
        P.line(c, d, 7 * bulk, ui::fade(ink, near ? 0.45f : 0.3f));
    }
    // highlight along the top of the arm
    Vector2 n = norm(sub(el, sh));
    Vector2 perp{-n.y, n.x};
    if (perp.y > 0) perp = mul(perp, -1);
    P.line(add(add(sh, mul(perp, 6 * bulk)), mul(n, 8)), add(el, mul(perp, 5 * bulk)), 3.0f,
           ui::fade(WHITE, near ? 0.16f : 0.08f));
    // MMA glove: wrist strap + padded fist
    Vector2 fd = norm(sub(hd, el));
    Vector2 wrist = sub(hd, mul(fd, 6));
    P.limb(sub(wrist, mul(fd, 4)), add(wrist, mul(fd, 2)), 20 * bulk, 20 * bulk, trim);
    P.circle(add(hd, mul(fd, 5)), 17.5f * bulk, outline);
    P.circle(add(hd, mul(fd, 5)), 15.0f * bulk, glove);
    P.circle(add(add(hd, mul(fd, 9)), Vector2{0, -4}), 6.0f * bulk, shade(glove, 1.6f));
}

void drawLeg(const Painter& P, Vector2 hp, Vector2 kn, Vector2 ft, float bulk, Color skin,
             Color outline) {
    P.outlinedLimb(hp, kn, 38 * bulk, 27 * bulk, skin, outline);
    P.outlinedLimb(kn, ft, 27 * bulk, 16 * bulk, skin, outline);
    // calf
    Vector2 n = norm(sub(ft, kn));
    Vector2 back = rot(n, 90);
    P.circle(add(add(kn, mul(n, 26)), mul(back, 5)), 13.0f * bulk, skin);
    P.circle(kn, 14.5f * bulk, skin);
    drawFoot(P, kn, ft, bulk, skin, outline);
}

}  // namespace

FighterRenderer::FighterRenderer(ResourceManager& res) : res_(res) {}

FighterRenderer::~FighterRenderer() {
    for (auto& [k, t] : generated_) UnloadTexture(t);
}

void FighterRenderer::drawShadow(float x, float y, float scale, float alpha) const {
    for (int i = 0; i < 4; ++i) {
        float w = (150 - i * 22) * scale, h = (26 - i * 4) * scale;
        DrawEllipse(static_cast<int>(x), static_cast<int>(y), w * 0.5f, h * 0.5f,
                    Color{0, 0, 0, static_cast<unsigned char>((40 + i * 28) * alpha)});
    }
}

void FighterRenderer::drawFigure(const FighterProfile& prof, const Pose& pose, float x, float y,
                                 int facing, float scale, float flash, float alpha) {
    const FighterLook& L = prof.look;
    Skeleton s = solve(pose);
    Mapper M{x, y, scale, facing, pose.hip, pose.bodyRotation, pose.offset};
    Painter P{M, std::clamp(flash, 0.0f, 1.0f), alpha};

    float bulk = L.bulk;
    Color skin = toColor(L.skin);
    Color skinFar = shade(skin, 0.78f);
    Color outline = shade(skin, 0.35f);
    outline.a = 255;
    Color trunks = toColor(L.trunks);
    Color trim = toColor(L.trunksTrim);
    Color glove = toColor(L.gloves);
    Color hair = toColor(L.hair);
    Color ink{28, 44, 58, 255};

    // ---- far side (lead arm & lead leg), darker
    drawArm(P, s.shL, s.elL, s.hdL, bulk, skinFar, shade(glove, 0.8f), shade(trim, 0.8f), outline,
            L.tattoos, ink, false);
    drawLeg(P, s.hpL, s.knL, s.ftL, bulk, skinFar, outline);
    // lead thigh shorts
    P.limb(s.hpL, add(s.hpL, mul(sub(s.knL, s.hpL), 0.55f)), 46 * bulk, 42 * bulk, shade(trunks, 0.78f));

    // ---- torso
    Vector2 u = s.up, f = s.fwd;
    float b = bulk;
    std::vector<Vector2> torso = {
        add(s.neck, add(mul(f, -20 * b), mul(u, 6))),     // upper back
        add(s.neck, add(mul(f, 14 * b), mul(u, 4))),      // collar front
        add(s.neck, add(mul(f, 28 * b), mul(u, -22))),    // pec
        add(s.neck, add(mul(f, 25 * b), mul(u, -46))),    // under pec
        add(s.hip, add(mul(f, 22 * b), mul(u, 30))),      // belly
        add(s.hip, add(mul(f, 22 * b), mul(u, 2))),       // lower abs
        add(s.hip, add(mul(f, -27 * b), mul(u, 0))),      // glute
        add(s.hip, add(mul(f, -22 * b), mul(u, 44))),     // lower back
        add(s.neck, add(mul(f, -26 * b), mul(u, -30))),   // lats
    };
    std::vector<Vector2> torsoOutline;
    for (auto& pnt : torso) {
        Vector2 c = add(s.hip, mul(u, kTorso * 0.5f));
        torsoOutline.push_back(add(pnt, mul(norm(sub(pnt, c)), 3.0f)));
    }
    P.poly(torsoOutline, outline);
    P.poly(torso, skin);
    // muscle definition
    Color def = ui::fade(outline, 0.45f);
    P.line(add(s.neck, add(mul(f, 26 * b), mul(u, -24))), add(s.neck, add(mul(f, 10 * b), mul(u, -44))), 2.5f, def);
    for (int i = 0; i < 3; ++i) {
        Vector2 a = add(s.hip, add(mul(f, 21 * b), mul(u, 52 - i * 15)));
        P.line(a, add(a, mul(f, -9)), 2.0f, ui::fade(def, 0.7f));
    }
    P.line(add(s.neck, add(mul(f, -6), mul(u, -20))), add(s.hip, add(mul(f, -4), mul(u, 40))), 3.0f,
           ui::fade(def, 0.35f));   // oblique line
    // chest highlight
    P.circle(add(s.neck, add(mul(f, 16 * b), mul(u, -24))), 10 * b, ui::fade(WHITE, 0.08f));
    if (L.tattoos) {
        P.band(add(s.neck, add(mul(f, 10 * b), mul(u, -26))), f, u, 8, 13, 200, 330, ui::fade(ink, 0.5f), 8);
        P.line(add(s.neck, add(mul(f, -14), mul(u, -16))), add(s.neck, add(mul(f, -18), mul(u, -60))), 6,
               ui::fade(ink, 0.35f));
    }

    // ---- trunks (waist + seat)
    std::vector<Vector2> shorts = {
        add(s.hip, add(mul(f, 25 * b), mul(u, 22))),
        add(s.hip, add(mul(f, 26 * b), mul(u, -8))),
        add(s.hip, add(mul(f, -30 * b), mul(u, -10))),
        add(s.hip, add(mul(f, -25 * b), mul(u, 24))),
    };
    P.poly(shorts, trunks);
    P.line(add(s.hip, add(mul(f, 25 * b), mul(u, 20))), add(s.hip, add(mul(f, -25 * b), mul(u, 22))), 7,
           shade(trunks, 0.55f));   // waistband
    P.line(add(s.hip, add(mul(f, 18 * b), mul(u, 20))), add(s.hip, add(mul(f, -14 * b), mul(u, 21))), 3,
           trim);

    // ---- near side leg
    drawLeg(P, s.hpR, s.knR, s.ftR, bulk, skin, outline);
    Vector2 shortsEnd = add(s.hpR, mul(sub(s.knR, s.hpR), 0.58f));
    P.limb(s.hpR, shortsEnd, 48 * bulk, 44 * bulk, trunks);
    // side stripe on trunks
    Vector2 ln = norm(sub(shortsEnd, s.hpR));
    P.line(add(s.hpR, mul(ln, -8)), sub(shortsEnd, mul(ln, 4)), 6, trim);
    P.line(sub(shortsEnd, mul(ln, 2)), shortsEnd, 0.1f, trim);

    // ---- neck + head
    Vector2 hu = s.headUp, hf = s.headFwd;
    P.outlinedLimb(add(s.neck, mul(u, -6)), add(s.neck, mul(hu, 20)), 30 * b, 26 * b, skin, outline);
    Vector2 H = s.head;
    const float R = 24.0f;
    P.circle(H, R + 2.5f, outline);
    P.circle(H, R, skin);
    Vector2 jaw = add(H, add(mul(hf, 9), mul(hu, -13)));
    P.circle(jaw, 16.5f, outline);
    P.circle(jaw, 14.5f, skin);
    P.circle(H, R - 1.5f, skin);   // smooth the seam
    // ear
    P.circle(add(H, add(mul(hf, -5), mul(hu, -2))), 6.5f, shade(skin, 0.8f));
    P.circle(add(H, add(mul(hf, -5), mul(hu, -2))), 3.5f, shade(skin, 0.6f));

    // hair styles
    switch (L.hairStyle) {
        case 0: P.band(H, hf, hu, R - 5, R + 2, 30, 205, hair); break;                 // buzz
        case 1:                                                                          // short
            P.band(H, hf, hu, R - 6, R + 6, 25, 210, hair);
            P.circle(add(H, add(mul(hf, 10), mul(hu, 20))), 9, hair);
            break;
        case 2:                                                                          // slick back
            P.band(H, hf, hu, R - 6, R + 7, 35, 215, hair);
            P.circle(add(H, add(mul(hf, -14), mul(hu, 14))), 11, hair);
            P.line(add(H, add(mul(hf, 12), mul(hu, 26))), add(H, add(mul(hf, -16), mul(hu, 22))), 2,
                   shade(hair, 1.8f));
            break;
        case 3:                                                                          // bald
            P.circle(add(H, add(mul(hf, 2), mul(hu, 14))), 8, ui::fade(WHITE, 0.18f));
            break;
        case 4:                                                                          // curly top
            P.band(H, hf, hu, R - 6, R + 4, 30, 210, hair);
            for (int i = 0; i < 6; ++i) {
                float a = (50 + i * 22) * kDeg;
                P.circle(add(H, add(mul(hf, std::cos(a) * (R + 3)), mul(hu, std::sin(a) * (R + 3)))), 7, hair);
            }
            break;
        default: break;
    }
    // beard
    if (L.beard > 0) {
        Color bc = L.beard == 1 ? ui::fade(hair, 0.45f) : hair;
        P.band(H, hf, hu, R - 9, R + (L.beard == 2 ? 3 : 0.5f), 190, 300, bc);
        P.band(jaw, hf, hu, 6, 15.5f + (L.beard == 2 ? 3 : 0), 190, 345, bc);
        if (L.beard == 2) P.line(add(H, add(mul(hf, 17), mul(hu, -9))), add(H, add(mul(hf, 26), mul(hu, -9))), 4, hair);
    }
    // face: brow, eye, nose, mouth
    P.line(add(H, add(mul(hf, 12), mul(hu, 8))), add(H, add(mul(hf, 22), mul(hu, 6))), 3.5f, shade(hair, 0.9f));
    P.circle(add(H, add(mul(hf, 17), mul(hu, 2))), 2.6f, Color{25, 20, 20, 255});
    std::vector<Vector2> nose = {add(H, add(mul(hf, 22), mul(hu, 3))), add(H, add(mul(hf, 29), mul(hu, -8))),
                                 add(H, add(mul(hf, 22), mul(hu, -9)))};
    P.poly(nose, shade(skin, 0.92f));
    P.line(add(H, add(mul(hf, 18), mul(hu, -17))), add(H, add(mul(hf, 24), mul(hu, -16))), 2.0f,
           shade(skin, 0.55f));

    // ---- near side arm (in front of everything)
    drawArm(P, s.shR, s.elR, s.hdR, bulk, skin, glove, trim, outline, L.tattoos, ink, true);
}

namespace {
// Sprites are normalised by tools/slice_sprites.py: the standing pose is kSpriteRef px tall and
// the anchor (under the hips) is the bottom-centre pixel of every image.
constexpr float kSpriteRef = 440.0f;
constexpr float kSpriteWorldHeight = 350.0f;   // on-screen height of the standing pose

// Fallback chain for poses that have no dedicated sprite.
std::string fallbackFor(const std::string& s) {
    // animation frame "<key>_<n>" -> its key pose "<key>"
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
}  // namespace

const Texture2D* FighterRenderer::sprite(const FighterProfile& p, std::string name) {
    std::string base = "fighters/" + p.id + "/";
    for (int guard = 0; guard < 6; ++guard) {
        if (const Texture2D* t = res_.texture(base + name + ".png")) return t;
        if (name == "idle") return nullptr;
        name = fallbackFor(name);
    }
    return nullptr;
}

bool FighterRenderer::hasSprites(const FighterProfile& p) {
    return res_.texture("fighters/" + p.id + "/idle.png") != nullptr;
}

void FighterRenderer::drawSpriteTex(const Texture2D& t, float x, float y, int facing, float scale,
                                    float flash, float alpha, float squash) {
    float k = kSpriteWorldHeight / kSpriteRef * scale;
    float w = t.width * k, h = t.height * k * squash;
    Rectangle src{0, 0, static_cast<float>(t.width) * facing, static_cast<float>(t.height)};
    Rectangle dst{x - w * 0.5f, y - h, w, h};
    DrawTexturePro(t, src, dst, Vector2{0, 0}, 0.0f, ui::fade(WHITE, alpha));
    if (flash > 0.05f) {
        BeginBlendMode(BLEND_ADDITIVE);
        DrawTexturePro(t, src, dst, Vector2{0, 0}, 0.0f, ui::fade(WHITE, flash * 0.7f * alpha));
        EndBlendMode();
    }
}

bool FighterRenderer::drawSprite(const Fighter& f, const AnimationController& anim, float x,
                                 float y, float scale, float flash) {
    const FighterProfile& p = f.profile();
    if (!hasSprites(p)) return false;
    const Texture2D* cur = sprite(p, anim.spriteName());
    if (!cur) return false;
    int facing = f.getFacing();

    // Small procedural motion on top of the key poses so single frames feel alive.
    float dx = 0.0f, squash = 1.0f;
    float st = f.stateTime();
    switch (f.getState()) {
        case FighterState::Idle:
        case FighterState::Guarding:
            squash = 1.0f + 0.008f * std::sin(st * 3.2f);       // breathing
            break;
        case FighterState::Walking:
            squash = 1.0f - 0.012f * std::abs(std::sin(anim.walkCycle()));
            break;
        case FighterState::Attacking: {
            float t = f.attackPhaseProgress();
            if (f.attackPhase() == AttackPhase::Startup) dx = -6.0f * t;
            else if (f.attackPhase() == AttackPhase::Active) dx = 14.0f;
            else if (f.attackPhase() == AttackPhase::Recovery) dx = 14.0f * (1.0f - t);
            break;
        }
        case FighterState::HitStun:
            dx = -14.0f * std::max(0.0f, 1.0f - st / 0.3f);
            break;
        case FighterState::Dodging:
            squash = 1.0f - 0.05f * std::sin(std::min(1.0f, st / 0.35f) * 3.14159f);
            break;
        default: break;
    }
    x += dx * facing * scale;

    float blend = anim.spriteBlend();
    if (blend < 1.0f) {
        if (const Texture2D* prev = sprite(p, anim.previousSprite()))
            if (prev != cur) drawSpriteTex(*prev, x, y, facing, scale, flash, 1.0f - blend, squash);
    }
    drawSpriteTex(*cur, x, y, facing, scale, flash, blend < 1.0f ? std::max(0.35f, blend) : 1.0f, squash);
    return true;
}

void FighterRenderer::draw(const Fighter& f, const AnimationController& anim, float x, float y,
                           float scale) {
    float flash = f.hitFlashTimer() > 0 ? std::min(1.0f, f.hitFlashTimer() / 0.12f) * 0.85f : 0.0f;
    if (drawSprite(f, anim, x, y, scale, flash)) return;
    drawFigure(f.profile(), anim.pose(), x, y, f.getFacing(), scale, flash);
}

bool FighterRenderer::hasPhoto(const FighterProfile& p) {
    return res_.texture("portraits/" + p.id + ".png") != nullptr;
}

const Texture2D* FighterRenderer::portrait(const FighterProfile& p) {
    if (const Texture2D* photo = res_.texture("portraits/" + p.id + ".png")) return photo;
    auto it = generated_.find(p.id);
    return it != generated_.end() ? &it->second : nullptr;
}

void FighterRenderer::pregenerate(const std::vector<FighterProfile>& roster) {
    const int W = 600, H = 800;
    RenderTexture2D rt = LoadRenderTexture(W, H);
    for (const FighterProfile& p : roster) {
        if (generated_.count(p.id)) continue;
        BeginTextureMode(rt);
        ClearBackground(Color{14, 14, 18, 255});
        DrawRectangleGradientV(0, 0, W, H, Color{40, 40, 48, 255}, Color{8, 8, 10, 255});
        DrawCircleGradient(W / 2, 300, 360, ui::fade(ui::kRed, 0.30f), ui::fade(ui::kRed, 0.0f));
        if (const Texture2D* idle = sprite(p, "idle")) {
            // upper-body crop of the painted idle sprite
            float k = (H * 1.75f) / idle->height;
            float w = idle->width * k, h = idle->height * k;
            DrawTexturePro(*idle, {0, 0, (float)idle->width, (float)idle->height},
                           {W * 0.5f - w * 0.5f, 40.0f, w, h}, {0, 0}, 0, WHITE);
        } else {
            Pose pose = AnimationController::stancePose();
            pose.leadHand = {34, -10};
            pose.rearHand = {24, -6};
            pose.torsoLean = 2;
            pose.headTilt = 4;
            drawFigure(p, pose, W * 0.47f, H + 520.0f, 1, 3.7f);
        }
        DrawRectangleGradientV(0, H - 220, W, 220, ui::fade(BLACK, 0.0f), ui::fade(BLACK, 0.85f));
        EndTextureMode();

        Image img = LoadImageFromTexture(rt.texture);
        ImageFlipVertical(&img);
        Texture2D tex = LoadTextureFromImage(img);
        UnloadImage(img);
        GenTextureMipmaps(&tex);
        SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
        generated_[p.id] = tex;
    }
    UnloadRenderTexture(rt);
}
