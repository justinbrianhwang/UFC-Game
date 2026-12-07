#pragma once
// Backend-independent 2D drawing used by the shared scene and figure art (FigureArt, SceneRenderer).
// The game implements it with raylib (RaylibCanvas, GPU); the research SDK with a CPU rasterizer
// (SoftwareCanvas) for RGB observations. Both draw the same shapes from the same code, in the same
// virtual 1920x1080 coordinates. No raylib here: the core library and its tests build without it.

#include "Types.h"
#include <algorithm>
#include <string>

struct Vec2 { float x = 0.0f, y = 0.0f; };
struct RectF { float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; };

// Colour helpers with exactly the arithmetic of the game's ui::fade / ui::lerpColor / shade.
inline RGBA fadeRGBA(RGBA c, float a) {
    a = std::clamp(a, 0.0f, 1.0f);
    return RGBA{c.r, c.g, c.b, static_cast<unsigned char>(c.a * a)};
}
inline RGBA lerpRGBA(RGBA a, RGBA b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto l = [t](unsigned char x, unsigned char y) { return static_cast<unsigned char>(x + (y - x) * t); };
    return RGBA{l(a.r, b.r), l(a.g, b.g), l(a.b, b.b), l(a.a, b.a)};
}
inline RGBA shadeRGBA(RGBA c, float f) {
    auto ch = [f](unsigned char v) { return static_cast<unsigned char>(std::clamp(v * f, 0.0f, 255.0f)); };
    return RGBA{ch(c.r), ch(c.g), ch(c.b), c.a};
}
inline constexpr RGBA kWhite{255, 255, 255, 255};
inline constexpr RGBA kBlack{0, 0, 0, 255};

class Canvas {
public:
    virtual ~Canvas() = default;
    // Filled shapes in virtual coordinates; colours are straight (non-premultiplied) RGBA, alpha-blended.
    virtual void triangle(Vec2 a, Vec2 b, Vec2 c, RGBA color) = 0;          // any winding
    virtual void circle(Vec2 centre, float radius, RGBA color) = 0;
    virtual void line(Vec2 a, Vec2 b, float thickness, RGBA color) = 0;
    virtual void ellipse(Vec2 centre, float rx, float ry, RGBA color) = 0;
    virtual void rect(RectF r, RGBA color) = 0;
    virtual void rectGradientV(RectF r, RGBA top, RGBA bottom) = 0;
    // An image from the asset library ("fighters/<id>/idle.png", "backgrounds/octagon.png"). `src` is in
    // image pixels; a negative width mirrors horizontally. `tint` multiplies, `additive` adds the result
    // (hit flash). Returns false if the image is not available (callers fall back to drawn art).
    virtual bool image(const std::string& key, RectF src, RectF dst, RGBA tint, bool additive) = 0;
    virtual bool imageSize(const std::string& key, int& width, int& height) = 0;
};
