#pragma once
// Game backend of Canvas: raylib (GPU). Images come from the ResourceManager's textures.
#include "Canvas.h"
#include "raylib.h"

class ResourceManager;

class RaylibCanvas : public Canvas {
public:
    explicit RaylibCanvas(ResourceManager& res) : res_(res) {}
    void triangle(Vec2 a, Vec2 b, Vec2 c, RGBA color) override;
    void circle(Vec2 centre, float radius, RGBA color) override;
    void line(Vec2 a, Vec2 b, float thickness, RGBA color) override;
    void ellipse(Vec2 centre, float rx, float ry, RGBA color) override;
    void rect(RectF r, RGBA color) override;
    void rectGradientV(RectF r, RGBA top, RGBA bottom) override;
    bool image(const std::string& key, RectF src, RectF dst, RGBA tint, bool additive) override;
    bool imageSize(const std::string& key, int& width, int& height) override;

    static Color color(RGBA c) { return Color{c.r, c.g, c.b, c.a}; }
    static Vector2 v(Vec2 p) { return Vector2{p.x, p.y}; }

private:
    ResourceManager& res_;
};
