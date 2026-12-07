#include "RaylibCanvas.h"
#include "ResourceManager.h"
#include <utility>

void RaylibCanvas::triangle(Vec2 a, Vec2 b, Vec2 c, RGBA k) {
    // raylib fills counter-clockwise triangles only (screen y down): same swap as the 2.3.0 painter.
    const float cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (cross > 0) std::swap(b, c);
    DrawTriangle(v(a), v(b), v(c), color(k));
}
void RaylibCanvas::circle(Vec2 centre, float radius, RGBA k) { DrawCircleV(v(centre), radius, color(k)); }
void RaylibCanvas::line(Vec2 a, Vec2 b, float thickness, RGBA k) { DrawLineEx(v(a), v(b), thickness, color(k)); }
void RaylibCanvas::ellipse(Vec2 c, float rx, float ry, RGBA k) {
    DrawEllipse(static_cast<int>(c.x), static_cast<int>(c.y), rx, ry, color(k));
}
void RaylibCanvas::rect(RectF r, RGBA k) { DrawRectangleRec(Rectangle{r.x, r.y, r.w, r.h}, color(k)); }
void RaylibCanvas::rectGradientV(RectF r, RGBA top, RGBA bottom) {
    DrawRectangleGradientV(static_cast<int>(r.x), static_cast<int>(r.y), static_cast<int>(r.w), static_cast<int>(r.h),
                           color(top), color(bottom));
}
bool RaylibCanvas::image(const std::string& key, RectF src, RectF dst, RGBA tint, bool additive) {
    const Texture2D* t = res_.texture(key);
    if (!t) return false;
    if (additive) BeginBlendMode(BLEND_ADDITIVE);
    DrawTexturePro(*t, Rectangle{src.x, src.y, src.w, src.h}, Rectangle{dst.x, dst.y, dst.w, dst.h}, Vector2{0, 0}, 0.0f,
                   color(tint));
    if (additive) EndBlendMode();
    return true;
}
bool RaylibCanvas::imageSize(const std::string& key, int& width, int& height) {
    const Texture2D* t = res_.texture(key);
    if (!t) return false;
    width = t->width; height = t->height;
    return true;
}
