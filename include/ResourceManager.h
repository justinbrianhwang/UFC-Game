#pragma once
#include "raylib.h"
#include <string>
#include <unordered_map>

// Loads textures and fonts once and caches them (RAII: everything is unloaded in the destructor).
// Missing files are not an error: callers get nullptr and fall back to procedural drawing.
class ResourceManager {
public:
    ResourceManager();
    ~ResourceManager();
    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    // Returns nullptr if assets/<relPath> does not exist (result is cached either way).
    const Texture2D* texture(const std::string& relPath);
    bool exists(const std::string& relPath) const;

    const Font& titleFont() const { return title_; }   // heavy display font
    const Font& uiFont() const { return ui_; }         // body text font

    // Off-screen textures generated at runtime (procedural backgrounds / portraits).
    RenderTexture2D& renderTarget(const std::string& key, int w, int h, bool& created);

    static std::string assetPath(const std::string& relPath);
    void setIgnorePhotos(bool v) { ignorePhotos_ = v; }

private:
    Font loadFont(const char* const* candidates, int size, bool& owned);

    std::unordered_map<std::string, Texture2D> textures_;
    std::unordered_map<std::string, bool> missing_;
    std::unordered_map<std::string, RenderTexture2D> targets_;
    Font title_{};
    Font ui_{};
    bool ownTitle_ = false;
    bool ownUi_ = false;
    bool ignorePhotos_ = false;
};
