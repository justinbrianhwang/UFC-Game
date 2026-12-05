#include "ResourceManager.h"
#include <vector>

namespace {
// Codepoints we need: ASCII + a few symbols used in the HUD.
std::vector<int> glyphs() {
    std::vector<int> cps;
    for (int c = 32; c < 127; ++c) cps.push_back(c);
    for (int c : {0x00B7, 0x00D7, 0x2013, 0x2014, 0x2192, 0x2605, 0x25B6, 0x25C0})
        cps.push_back(c);
    return cps;
}
}  // namespace

std::string ResourceManager::assetPath(const std::string& relPath) {
    // Assets live next to the executable, so the game works from any working directory.
    return std::string(GetApplicationDirectory()) + "assets/" + relPath;
}

ResourceManager::ResourceManager() {
    // Custom fonts in assets/fonts win; otherwise use Windows system fonts; else raylib default.
    // Order: user override -> Windows system font -> bundled OFL font (Linux / anything else)
    // -> common Linux system fonts.
    static const char* titleCandidates[] = {
        "assets/fonts/title.ttf", "C:/Windows/Fonts/seguibli.ttf", "C:/Windows/Fonts/seguibl.ttf",
        "assets/fonts/BarlowCondensed-BlackItalic.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-BI.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-BoldOblique.ttf",
        "C:/Windows/Fonts/impact.ttf", "C:/Windows/Fonts/ariblk.ttf", nullptr};
    static const char* uiCandidates[] = {
        "assets/fonts/ui.ttf", "C:/Windows/Fonts/segoeuib.ttf",
        "assets/fonts/Barlow-Bold.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "C:/Windows/Fonts/arialbd.ttf", nullptr};
    title_ = loadFont(titleCandidates, 128, ownTitle_);
    ui_ = loadFont(uiCandidates, 64, ownUi_);
}

Font ResourceManager::loadFont(const char* const* candidates, int size, bool& owned) {
    std::vector<int> cps = glyphs();
    for (int i = 0; candidates[i]; ++i) {
        std::string path = candidates[i];
        if (path.rfind("assets/", 0) == 0) path = assetPath(path.substr(7));
        if (!FileExists(path.c_str())) continue;
        Font f = LoadFontEx(path.c_str(), size, cps.data(), static_cast<int>(cps.size()));
        if (f.texture.id != 0) {
            GenTextureMipmaps(&f.texture);
            SetTextureFilter(f.texture, TEXTURE_FILTER_TRILINEAR);
            owned = true;
            return f;
        }
    }
    owned = false;
    return GetFontDefault();
}

ResourceManager::~ResourceManager() {
    for (auto& [k, t] : textures_) UnloadTexture(t);
    for (auto& [k, r] : targets_) UnloadRenderTexture(r);
    if (ownTitle_) UnloadFont(title_);
    if (ownUi_) UnloadFont(ui_);
}

bool ResourceManager::exists(const std::string& relPath) const {
    return FileExists(assetPath(relPath).c_str());
}

const Texture2D* ResourceManager::texture(const std::string& relPath) {
    if (ignorePhotos_ && relPath.rfind("portraits/", 0) == 0) return nullptr;
    auto it = textures_.find(relPath);
    if (it != textures_.end()) return &it->second;
    if (missing_.count(relPath)) return nullptr;
    std::string full = assetPath(relPath);
    if (!FileExists(full.c_str())) {
        missing_[relPath] = true;
        return nullptr;
    }
    Texture2D t = LoadTexture(full.c_str());
    if (t.id == 0) {
        missing_[relPath] = true;
        return nullptr;
    }
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    return &(textures_[relPath] = t);
}

RenderTexture2D& ResourceManager::renderTarget(const std::string& key, int w, int h, bool& created) {
    auto it = targets_.find(key);
    if (it != targets_.end()) {
        created = false;
        return it->second;
    }
    RenderTexture2D rt = LoadRenderTexture(w, h);
    SetTextureFilter(rt.texture, TEXTURE_FILTER_BILINEAR);
    created = true;
    return targets_[key] = rt;
}
