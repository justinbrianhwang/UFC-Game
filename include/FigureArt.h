#pragma once
// Fighter art shared by the game and the RGB observation renderer: the painted sprite path (PNG key
// poses with procedural motion) and the procedural figure (2-bone IK skeleton with muscle shading,
// gloves, trunks, hair, beard, tattoos). Moved unchanged from the game's FighterRenderer onto Canvas.
#include "AnimationController.h"
#include "Canvas.h"
#include "Fighter.h"

namespace figure {

// Sprite normalisation (tools/slice_sprites.py): the standing pose is kSpriteRef px tall and the anchor
// (under the hips) is the bottom-centre pixel of every image.
inline constexpr float kSpriteRef = 440.0f;
inline constexpr float kSpriteWorldHeight = 350.0f;

void drawShadow(Canvas& canvas, float x, float y, float scale = 1.0f, float alpha = 1.0f);
void drawFigure(Canvas& canvas, const FighterProfile& profile, const Pose& pose, float x, float y, int facing,
                float scale, float flash = 0.0f, float alpha = 1.0f);
// Painted sprites if assets/fighters/<id>/idle.png is available, else the procedural figure.
void drawFighter(Canvas& canvas, const Fighter& f, const AnimationController& anim, float x, float y, float scale = 1.0f);
bool hasSprites(Canvas& canvas, const FighterProfile& profile);
// Sprite key for a pose name with the fallback chain ("" if the fighter has no sprites).
std::string spriteKey(Canvas& canvas, const FighterProfile& profile, std::string name);

}  // namespace figure
