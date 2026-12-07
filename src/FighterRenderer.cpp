// Game wrapper around the shared fighter art (FigureArt, core) drawn through the raylib Canvas backend.
// The figure and sprite drawing code moved to src/FigureArt.cpp unchanged, so the game and the SDK's RGB
// observations draw fighters with the same code. Portraits stay here (they need raylib render textures).
#include "FighterRenderer.h"
#include "FigureArt.h"
#include "ResourceManager.h"
#include "UI.h"

FighterRenderer::FighterRenderer(ResourceManager& res) : res_(res), canvas_(res) {}

FighterRenderer::~FighterRenderer() {
    for (auto& [k, t] : generated_) UnloadTexture(t);
}

void FighterRenderer::drawShadow(float x, float y, float scale, float alpha) const {
    figure::drawShadow(canvas_, x, y, scale, alpha);
}

void FighterRenderer::drawFigure(const FighterProfile& prof, const Pose& pose, float x, float y,
                                 int facing, float scale, float flash, float alpha) {
    figure::drawFigure(canvas_, prof, pose, x, y, facing, scale, flash, alpha);
}

void FighterRenderer::draw(const Fighter& f, const AnimationController& anim, float x, float y, float scale) {
    figure::drawFighter(canvas_, f, anim, x, y, scale);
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
        const std::string idle = figure::spriteKey(canvas_, p, "idle");
        int iw = 0, ih = 0;
        if (!idle.empty() && canvas_.imageSize(idle, iw, ih)) {
            // upper-body crop of the painted idle sprite
            float k = (H * 1.75f) / ih;
            float w = iw * k, h = ih * k;
            canvas_.image(idle, RectF{0, 0, static_cast<float>(iw), static_cast<float>(ih)},
                          RectF{W * 0.5f - w * 0.5f, 40.0f, w, h}, kWhite, false);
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
