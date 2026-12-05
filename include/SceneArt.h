#pragma once
#include "raylib.h"

class ResourceManager;

// Arena and menu backdrops. Static layers are rendered once into textures (pregenerate) and
// animated layers (spotlights, camera flashes) are drawn every frame.
// assets/backgrounds/octagon.png and menu.png replace the generated art when present.
class SceneArt {
public:
    explicit SceneArt(ResourceManager& res) : res_(res) {}
    ~SceneArt();
    SceneArt(const SceneArt&) = delete;
    SceneArt& operator=(const SceneArt&) = delete;

    void pregenerate();                                  // call outside drawing

    void drawArena(float time, Vector2 shake) const;     // full background behind fighters
    void drawArenaForeground(float time, Vector2 shake) const;  // near cage posts, haze
    void drawMenuBackdrop(float time) const;

private:
    void renderArena();
    ResourceManager& res_;
    Texture2D arena_{};
    bool arenaOwned_ = false;
};
