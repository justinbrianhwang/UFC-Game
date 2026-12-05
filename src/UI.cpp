#include "UI.h"
#include "Game.h"
#include "rlgl.h"
#include <algorithm>
#include <cmath>

namespace ui {

namespace {
const Font* gTitle = nullptr;
const Font* gBody = nullptr;

const Font& pick(bool title) {
    if (title && gTitle) return *gTitle;
    if (gBody) return *gBody;
    static Font def = GetFontDefault();
    return def;
}
}  // namespace

void init(Game& game) {
    gTitle = &game.resources().titleFont();
    gBody = &game.resources().uiFont();
}

Color fade(Color c, float a) {
    a = std::clamp(a, 0.0f, 1.0f);
    return Color{c.r, c.g, c.b, static_cast<unsigned char>(c.a * a)};
}

Color lerpColor(Color a, Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto l = [t](unsigned char x, unsigned char y) {
        return static_cast<unsigned char>(x + (y - x) * t);
    };
    return Color{l(a.r, b.r), l(a.g, b.g), l(a.b, b.b), l(a.a, b.a)};
}

Vector2 measure(const std::string& s, float size, bool title, float spacing) {
    return MeasureTextEx(pick(title), s.c_str(), size, spacing);
}

void text(const std::string& s, float x, float y, float size, Color c, Align a, bool title,
          float spacing) {
    const Font& f = pick(title);
    Vector2 m = MeasureTextEx(f, s.c_str(), size, spacing);
    if (a == Align::Center) x -= m.x * 0.5f;
    else if (a == Align::Right) x -= m.x;
    DrawTextEx(f, s.c_str(), Vector2{std::round(x), std::round(y)}, size, spacing, c);
}

void textShadow(const std::string& s, float x, float y, float size, Color c, Align a, bool title) {
    float o = std::max(2.0f, size * 0.045f);
    text(s, x + o, y + o, size, fade(BLACK, 0.75f * c.a / 255.0f), a, title);
    text(s, x, y, size, c, a, title);
}

void slantRect(float x, float y, float w, float h, float slant, Color c) {
    Vector2 tl{x + slant, y}, tr{x + w + slant, y}, bl{x, y + h}, br{x + w, y + h};
    // raylib triangles must be counter-clockwise
    DrawTriangle(tl, bl, br, c);
    DrawTriangle(tl, br, tr, c);
}

void slantRectLines(float x, float y, float w, float h, float slant, float thick, Color c) {
    Vector2 tl{x + slant, y}, tr{x + w + slant, y}, bl{x, y + h}, br{x + w, y + h};
    DrawLineEx(tl, tr, thick, c);
    DrawLineEx(tr, br, thick, c);
    DrawLineEx(br, bl, thick, c);
    DrawLineEx(bl, tl, thick, c);
}

void gradientV(float x, float y, float w, float h, Color top, Color bottom) {
    DrawRectangleGradientV(static_cast<int>(x), static_cast<int>(y), static_cast<int>(w),
                           static_cast<int>(h), top, bottom);
}

void vignette(float strength) {
    const float W = kVirtualWidth, H = kVirtualHeight;
    Color edge = fade(BLACK, strength);
    Color clear = fade(BLACK, 0.0f);
    DrawRectangleGradientV(0, 0, (int)W, (int)(H * 0.22f), edge, clear);
    DrawRectangleGradientV(0, (int)(H * 0.78f), (int)W, (int)(H * 0.22f) + 1, clear, edge);
    DrawRectangleGradientH(0, 0, (int)(W * 0.18f), (int)H, edge, clear);
    DrawRectangleGradientH((int)(W * 0.82f), 0, (int)(W * 0.18f) + 1, (int)H, clear, edge);
}

void scanlines(float alpha) {
    Color c = fade(BLACK, alpha);
    for (int y = 0; y < kVirtualHeight; y += 4) DrawRectangle(0, y, kVirtualWidth, 1, c);
}

bool menuButton(Game& game, Rectangle r, const std::string& label, bool selected,
                const std::string& sub) {
    InputManager& in = game.input();
    bool hovered = in.hover(r);
    bool active = hovered || selected;
    const float slant = 22.0f;

    // shadow + body
    slantRect(r.x + 6, r.y + 6, r.width, r.height, slant, fade(BLACK, 0.5f));
    slantRect(r.x, r.y, r.width, r.height, slant, active ? kRed : kPanel);
    if (active) {
        // white accent bar on the left edge
        slantRect(r.x - 14, r.y, 8, r.height, slant, kWhite);
    } else {
        slantRectLines(r.x, r.y, r.width, r.height, slant, 2.0f, fade(kWhite, 0.18f));
    }
    float ty = r.y + (sub.empty() ? (r.height - 44) * 0.5f : 10.0f);
    text(label, r.x + 40, ty, 44, kWhite, Align::Left, true, 2.0f);
    if (!sub.empty())
        text(sub, r.x + 42, r.y + r.height - 34, 22, active ? fade(kWhite, 0.85f) : kGray);
    if (active) text(">", r.x + r.width - 30, ty, 44, kWhite, Align::Right, true);

    bool click = !game.screens().isTransitioning() && hovered && in.clicked();
    if (click) game.audio().play("ui_select", 0.8f);
    return click;
}

void gauge(Rectangle r, float v, float ghost, Color fill, bool rtl, float slant) {
    v = std::clamp(v, 0.0f, 1.0f);
    ghost = std::clamp(ghost, v, 1.0f);
    slantRect(r.x - 4, r.y - 4, r.width + 8, r.height + 8, slant, fade(BLACK, 0.85f));
    slantRect(r.x, r.y, r.width, r.height, slant, Color{40, 40, 46, 255});
    auto part = [&](float from, float to, Color c) {
        float w = r.width * (to - from);
        if (w <= 0.5f) return;
        float x = rtl ? r.x + r.width * (1.0f - to) : r.x + r.width * from;
        slantRect(x, r.y, w, r.height, slant, c);
    };
    part(0.0f, ghost, Color{235, 235, 235, 200});           // recent damage (white ghost)
    part(0.0f, v, fill);
    // glossy highlight
    float hw = r.width * v;
    float hx = rtl ? r.x + r.width - hw : r.x;
    if (hw > 1) slantRect(hx, r.y, hw, r.height * 0.35f, slant * 0.35f, fade(WHITE, 0.18f));
}

void statBar(float x, float y, float w, const std::string& label, int value, Color c) {
    text(label, x, y, 22, kGray, Align::Left, false, 2.0f);
    text(std::to_string(value), x + w, y - 4, 30, kWhite, Align::Right, true);
    float by = y + 32;
    DrawRectangle((int)x, (int)by, (int)w, 8, Color{45, 45, 52, 255});
    DrawRectangle((int)x, (int)by, (int)(w * value / 100.0f), 8, c);
}

void keyCap(float x, float y, const std::string& key, float size) {
    Vector2 m = measure(key, size * 0.6f, true);
    float w = std::max(size, m.x + 18);
    DrawRectangleRounded(Rectangle{x, y + 3, w, size}, 0.25f, 6, Color{0, 0, 0, 160});
    DrawRectangleRounded(Rectangle{x, y, w, size}, 0.25f, 6, Color{235, 235, 240, 255});
    text(key, x + w * 0.5f, y + size * 0.18f, size * 0.6f, kBlack, Align::Center, true);
}

}  // namespace ui
