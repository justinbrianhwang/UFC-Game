#include "SceneArt.h"
#include "ResourceManager.h"
#include "Types.h"
#include "UI.h"
#include <cmath>
#include <random>

namespace {
constexpr int W = kVirtualWidth;
constexpr int H = kVirtualHeight;
constexpr float kFenceTop = 455.0f;    // top rail of the far fence
constexpr float kFenceBase = 770.0f;   // where the far fence meets the canvas

void drawChainLink(float x0, float y0, float x1, float y1, float cell, Color c) {
    // diagonal mesh, clipped to the rectangle
    for (float s = -(y1 - y0); s < (x1 - x0); s += cell) {
        float ax = x0 + s, ay = y0, bx = ax + (y1 - y0), by = y1;
        // clip both diagonals
        auto clipLine = [&](float px, float py, float qx, float qy) {
            if (px < x0) { py += (x0 - px) * (qy - py) / (qx - px); px = x0; }
            if (qx > x1) { qy -= (qx - x1) * (qy - py) / (qx - px); qx = x1; }
            if (px < qx) DrawLineEx({px, py}, {qx, qy}, 1.6f, c);
        };
        clipLine(ax, ay, bx, by);
        float cx = x0 + s, cy = y1, dx = cx + (y1 - y0), dy = y0;
        clipLine(cx, cy, dx, dy);
    }
}
}  // namespace

SceneArt::~SceneArt() {
    if (arenaOwned_) UnloadTexture(arena_);
}

void SceneArt::pregenerate() {
    if (const Texture2D* t = res_.texture("backgrounds/octagon.png")) {
        arena_ = *t;
        arenaOwned_ = false;
        return;
    }
    renderArena();
}

void SceneArt::renderArena() {
    RenderTexture2D rt = LoadRenderTexture(W, H);
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> U(0.0f, 1.0f);

    BeginTextureMode(rt);
    ClearBackground(Color{6, 6, 9, 255});

    // ---- arena darkness + overhead lighting rig glow
    DrawRectangleGradientV(0, 0, W, (int)kFenceBase, Color{4, 4, 7, 255}, Color{22, 20, 26, 255});
    DrawCircleGradient(W / 2, -120, 900, Color{80, 70, 60, 120}, Color{0, 0, 0, 0});

    // ---- crowd: tiers of silhouettes, brighter (closer, lit) toward the cage
    for (int row = 0; row < 22; ++row) {
        float y = 120 + row * 17.0f;
        float light = 0.10f + row / 22.0f * 0.45f;
        float size = 6.0f + row * 0.32f;
        float step = size * 2.1f;
        for (float x = -10 + U(rng) * step; x < W + 10; x += step * (0.85f + U(rng) * 0.3f)) {
            float l = light * (0.6f + U(rng) * 0.6f);
            unsigned char base = (unsigned char)(255 * l * 0.5f);
            Color shirt{(unsigned char)(base + U(rng) * 40 * l), (unsigned char)(base * 0.9f),
                        (unsigned char)(base + U(rng) * 30 * l), 255};
            if (U(rng) < 0.08f) shirt = Color{(unsigned char)(150 * l + 40), 20, 25, 255};  // red fan gear
            Color head{(unsigned char)(170 * l), (unsigned char)(130 * l), (unsigned char)(110 * l), 255};
            float yy = y + U(rng) * 4;
            DrawEllipse((int)x, (int)(yy + size * 1.4f), size * 1.05f, size * 0.9f, shirt);
            DrawCircle((int)x, (int)yy, size * 0.62f, head);
            if (U(rng) < 0.012f && row > 6)   // phone screens
                DrawRectangle((int)x - 2, (int)(yy - size), 4, 6, Color{200, 220, 255, 200});
        }
    }
    // haze over the crowd
    DrawRectangleGradientV(0, 0, W, 300, Color{0, 0, 0, 200}, Color{0, 0, 0, 0});
    DrawRectangleGradientV(0, 330, W, (int)(kFenceBase - 330), Color{30, 28, 34, 0}, Color{60, 58, 64, 90});

    // ---- hanging LED boards (kept out of the HUD area: only a faint rig silhouette)
    for (int i = 0; i < 0; ++i) {
        float x = i == 0 ? 340.0f : W - 340.0f - 360;
        DrawRectangle((int)x, 40, 360, 120, Color{12, 12, 16, 255});
        DrawRectangleLinesEx({x, 40, 360, 120}, 3, Color{50, 50, 60, 255});
        DrawRectangleGradientV((int)x + 8, 48, 344, 104, Color{120, 10, 14, 255}, Color{40, 4, 6, 255});
        ui::text("OCTAGON", x + 180, 66, 58, ui::fade(ui::kWhite, 0.85f), ui::Align::Center, true);
        DrawLine((int)x + 180, 0, (int)x + 180, 40, Color{40, 40, 46, 255});
    }

    // ---- far fence (black coated chain link) with padded posts
    DrawRectangleGradientV(0, (int)kFenceTop, W, (int)(kFenceBase - kFenceTop), Color{0, 0, 0, 40},
                           Color{0, 0, 0, 90});
    drawChainLink(0, kFenceTop + 14, (float)W, kFenceBase, 26.0f, Color{12, 12, 14, 190});
    drawChainLink(0, kFenceTop + 14, (float)W, kFenceBase, 26.0f, Color{120, 120, 130, 26});
    for (int i = 0; i < 6; ++i) {
        float x = 120.0f + i * 336.0f;
        DrawRectangle((int)x - 13, (int)kFenceTop, 26, (int)(kFenceBase - kFenceTop), Color{14, 14, 16, 255});
        DrawRectangle((int)x - 9, (int)kFenceTop, 4, (int)(kFenceBase - kFenceTop), Color{70, 70, 78, 255});
        // post pad with red stripe
        DrawRectangle((int)x - 16, (int)kFenceTop + 60, 32, 150, Color{20, 20, 24, 255});
        DrawRectangle((int)x - 16, (int)kFenceTop + 120, 32, 10, ui::kRed);
    }
    // top rail padding with sponsor-free branding band
    DrawRectangle(0, (int)kFenceTop - 8, W, 26, Color{12, 12, 14, 255});
    DrawRectangle(0, (int)kFenceTop - 8, W, 4, Color{80, 80, 90, 255});
    for (int i = 0; i < 8; ++i)
        ui::text("OCTAGON CHAMPIONSHIP", 120.0f + i * 250.0f, kFenceTop - 5, 18,
                 ui::fade(ui::kWhite, 0.55f), ui::Align::Center, true, 3.0f);
    // fence base apron (black padded skirt)
    DrawRectangle(0, (int)kFenceBase - 34, W, 34, Color{16, 16, 18, 255});
    for (int i = 0; i < 7; ++i)
        DrawRectangle(60 + i * 290, (int)kFenceBase - 28, 200, 22, Color{150, 8, 12, 255});

    // ---- canvas floor (perspective band) with centre logo
    DrawRectangleGradientV(0, (int)kFenceBase, W, H - (int)kFenceBase, Color{168, 170, 178, 255},
                           Color{214, 216, 222, 255});
    // canvas texture streaks
    for (int i = 0; i < 260; ++i) {
        float x = U(rng) * W, y = kFenceBase + U(rng) * (H - kFenceBase);
        DrawLineEx({x, y}, {x + 40 + U(rng) * 80, y + U(rng) * 2}, 1.0f, Color{120, 120, 130, 18});
    }
    // big painted ellipse logo in the centre of the canvas
    float cx = W * 0.5f, cy = 905.0f;
    DrawEllipse((int)cx, (int)cy, 520, 92, Color{150, 10, 14, 130});
    DrawEllipse((int)cx, (int)cy, 500, 84, Color{180, 182, 190, 255});
    DrawEllipse((int)cx, (int)cy, 470, 74, Color{20, 20, 24, 150});
    ui::text("OCTAGON", cx, cy - 46, 96, Color{235, 235, 240, 170}, ui::Align::Center, true, 18.0f);
    // octagon edge lines on the canvas (perspective)
    Color edge{60, 60, 70, 70};
    DrawLineEx({0, kFenceBase + 4}, {(float)W, kFenceBase + 4}, 3, edge);
    DrawLineEx({60, kFenceBase + 4}, {-200, (float)H}, 3, edge);
    DrawLineEx({W - 60.0f, kFenceBase + 4}, {W + 200.0f, (float)H}, 3, edge);
    // blood-free scuffs
    for (int i = 0; i < 18; ++i)
        DrawEllipse((int)(U(rng) * W), (int)(kFenceBase + 40 + U(rng) * 280), 30 + U(rng) * 60,
                    4 + U(rng) * 6, Color{90, 90, 100, 22});
    // floor shading toward the far fence and edges
    DrawRectangleGradientV(0, (int)kFenceBase, W, 80, Color{0, 0, 0, 110}, Color{0, 0, 0, 0});
    DrawRectangleGradientH(0, (int)kFenceBase, 360, H - (int)kFenceBase, Color{0, 0, 0, 120}, Color{0, 0, 0, 0});
    DrawRectangleGradientH(W - 360, (int)kFenceBase, 360, H - (int)kFenceBase, Color{0, 0, 0, 0}, Color{0, 0, 0, 120});
    EndTextureMode();

    Image img = LoadImageFromTexture(rt.texture);
    ImageFlipVertical(&img);
    arena_ = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(arena_, TEXTURE_FILTER_BILINEAR);
    arenaOwned_ = true;
    UnloadRenderTexture(rt);
}

void SceneArt::drawArena(float time, Vector2 shake) const {
    // draw slightly oversized so shake never reveals edges
    Rectangle src{0, 0, (float)arena_.width, (float)arena_.height};
    Rectangle dst{-20 + shake.x, -12 + shake.y, W + 40.0f, H + 24.0f};
    DrawTexturePro(arena_, src, dst, {0, 0}, 0, WHITE);

    // moving spotlight beams from the rig (additive) - only for the generated arena;
    // a painted octagon.png already has its own lighting
    BeginBlendMode(BLEND_ADDITIVE);
    for (int i = 0; i < (arenaOwned_ ? 4 : 0); ++i) {
        float sway = std::sin(time * 0.35f + i * 1.7f) * 160.0f;
        float topX = 300.0f + i * 440.0f;
        Vector2 a{topX, -10}, b{topX + sway - 150, 760}, c{topX + sway + 150, 760};
        DrawTriangle(a, b, c, Color{255, 240, 220, 10});
        DrawTriangle(a, {topX + sway - 70, 760}, {topX + sway + 70, 760}, Color{255, 240, 220, 8});
    }
    // centre key light on the canvas
    if (arenaOwned_) DrawEllipse(W / 2, 905, 760, 150, Color{255, 250, 240, 18});
    // camera flashes in the crowd
    unsigned seed = static_cast<unsigned>(time * 9.0f);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> U(0.0f, 1.0f);
    for (int i = 0; i < 3; ++i) {
        if (U(rng) < 0.55f) continue;
        float x = U(rng) * W, y = 150 + U(rng) * 280;
        DrawCircleGradient((int)x, (int)y, 26, Color{255, 255, 255, 150}, Color{255, 255, 255, 0});
    }
    EndBlendMode();
}

void SceneArt::drawArenaForeground(float time, Vector2 shake) const {
    (void)time;
    // near cage posts at the screen edges (out of focus, very dark) for depth
    for (int side = 0; side < 2; ++side) {
        float x = side == 0 ? 30.0f + shake.x * 1.4f : W - 30.0f + shake.x * 1.4f;
        DrawRectangle((int)x - 34, 0, 68, H, Color{6, 6, 8, 250});
        DrawRectangle((int)x - 26, 0, 6, H, Color{50, 50, 58, 255});
    }
    DrawRectangleGradientV(0, H - 90, W, 90, Color{0, 0, 0, 0}, Color{0, 0, 0, 170});
}

void SceneArt::drawMenuBackdrop(float time) const {
    // darkened, slightly zoomed arena with slow drift
    float zoom = 1.12f + 0.02f * std::sin(time * 0.2f);
    float w = W * zoom, h = H * zoom;
    Rectangle src{0, 0, (float)arena_.width, (float)arena_.height};
    Rectangle dst{(W - w) * 0.5f + std::sin(time * 0.15f) * 30.0f, (H - h) * 0.5f - 60, w, h};
    DrawTexturePro(arena_, src, dst, {0, 0}, 0, Color{110, 110, 120, 255});
    DrawRectangle(0, 0, W, H, Color{0, 0, 0, 150});
    // red diagonal energy slashes
    for (int i = 0; i < 3; ++i) {
        float off = std::fmod(time * 40.0f + i * 420.0f, 1600.0f) - 400.0f;
        ui::slantRect(900 + off, 0, 70 - i * 18, (float)H, -420, ui::fade(ui::kRed, 0.10f - i * 0.025f));
    }
    ui::vignette(0.9f);
}
