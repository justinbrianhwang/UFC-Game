#pragma once
// Read-only rendering of a match: the battle world (arena art, shadows, fighters) drawn by the same code
// the game uses (FigureArt through Canvas). Used by the game's BattleScreen for the fighters and by the SDK
// for RGB observations (SoftwareCanvas). Rendering never changes the match: it reads const state, owns its
// own cosmetic animation and camera state, and consumes no simulation random numbers.
#include "AnimationController.h"
#include "Canvas.h"
#include "Match.h"
#include "SoftwareCanvas.h"
#include <array>
#include <memory>
#include <mutex>
#include <vector>

namespace scene {
// Shadows and fighters in the game's order (the attacker is drawn last), at the game's positions.
void drawFighters(Canvas& canvas, const Match& match, const AnimationController* anim);   // anim[2]
// The arena background as the game draws it with a painted octagon.png (no camera shake); a plain dark
// arena if the image is not available.
void drawArena(Canvas& canvas);
// Near cage posts and the bottom vignette (the game's arena foreground, without shake).
void drawArenaForeground(Canvas& canvas);
}  // namespace scene

struct RenderOptions {
    enum class Camera { Arena, Broadcast };   // Arena: fixed widest game framing; Broadcast: the game's follow/zoom
    enum class Aspect { Crop, Pad, Stretch }; // fitting the 16:9 view into the output size
    Camera camera = Camera::Arena;
    Aspect aspect = Aspect::Crop;
    bool background = true;                   // false: flat dark background (no arena image)
    bool markers = true;                      // the game's corner markers above the heads (side 0 red, side 1 blue)
    bool hud = false;                         // simple health / stamina bars (screen space, no text)
};

class SceneRenderer {
public:
    explicit SceneRenderer(std::shared_ptr<ImageLibrary> images);
    // Start of an episode: reset animation and camera state from the match.
    void reset(const Match& match);
    // After every simulation step: advance cosmetic animation and camera smoothing by dt.
    void advance(const Match& match, float dt);
    // Render the current state as RGB8 (height x width x 3, row-major).
    std::vector<unsigned char> renderRGB(const Match& match, int width, int height, const RenderOptions& options) const;
    // The world rectangle shown for an output size (before aspect fitting).
    RectF cameraView(const Match& match, const RenderOptions& options) const;
    const std::array<AnimationController, 2>& animations() const { return anim_; }

private:
    std::shared_ptr<ImageLibrary> images_;
    std::array<AnimationController, 2> anim_;
    float camZoom_ = 1.0f, camX_ = kVirtualWidth * 0.5f;
    // Arena layer pre-scaled for one uniform scale (Arena camera); copied at integer pixel offsets.
    mutable std::mutex cacheMutex_;
    mutable float cachedScale_ = 0.0f;
    mutable ImageRGBA cachedArena_;
};
