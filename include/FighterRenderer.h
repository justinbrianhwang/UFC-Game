#pragma once
#include "AnimationController.h"
#include "Fighter.h"
#include "raylib.h"
#include <string>
#include <unordered_map>
#include <vector>

class ResourceManager;

// Draws a fighter. If assets/fighters/<id>/idle.png exists, PNG sprites are used (mirrored by
// facing, feet on the floor line). Otherwise a procedural human figure is drawn from the
// skeleton Pose (2-bone IK limbs, muscle shading, gloves, trunks, hair/beard/tattoos).
class FighterRenderer {
public:
    explicit FighterRenderer(ResourceManager& res);
    ~FighterRenderer();
    FighterRenderer(const FighterRenderer&) = delete;
    FighterRenderer& operator=(const FighterRenderer&) = delete;

    // Must be called OUTSIDE BeginDrawing/BeginTextureMode (renders portraits off-screen).
    void pregenerate(const std::vector<FighterProfile>& roster);

    void drawShadow(float x, float y, float scale = 1.0f, float alpha = 1.0f) const;
    void draw(const Fighter& f, const AnimationController& anim, float x, float y,
              float scale = 1.0f);

    // Draw any profile in a pose (menus, select screen, portraits).
    void drawFigure(const FighterProfile& p, const Pose& pose, float x, float y, int facing,
                    float scale, float flash = 0.0f, float alpha = 1.0f);

    // Portrait: the real photo if assets/portraits/<id>.png exists, else the generated one.
    const Texture2D* portrait(const FighterProfile& p);
    bool hasPhoto(const FighterProfile& p);

private:
    const Texture2D* sprite(const FighterProfile& p, std::string name);
    bool hasSprites(const FighterProfile& p);
    bool drawSprite(const Fighter& f, const AnimationController& anim, float x, float y,
                    float scale, float flash);
    void drawSpriteTex(const Texture2D& t, float x, float y, int facing, float scale, float flash,
                       float alpha, float squash);

    ResourceManager& res_;
    std::unordered_map<std::string, Texture2D> generated_;
};
