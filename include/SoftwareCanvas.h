#pragma once
// CPU backend of Canvas for headless RGB observations: no window, no GPU, no display server.
#include "Canvas.h"
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct ImageRGBA {
    int width = 0, height = 0;
    std::vector<unsigned char> pixels;   // RGBA8, row-major, straight alpha
};

// Read-only PNG assets under one root directory (the game's assets/ folder). Keys are relative paths such
// as "fighters/makhachev/idle.png"; only [a-z0-9_-] path segments ending in ".png" are accepted (no "..",
// no absolute paths, no other formats). Decoded images are cached; thread-safe.
class ImageLibrary {
public:
    explicit ImageLibrary(std::string root);
    const ImageRGBA* get(const std::string& key);
    const std::string& root() const { return root_; }
    static bool validKey(const std::string& key);
    static std::shared_ptr<ImageLibrary> shared(const std::string& root);   // one cache per root
private:
    std::string root_;
    std::mutex mutex_;
    std::unordered_map<std::string, std::unique_ptr<ImageRGBA>> cache_;   // null entry = missing
};

class SoftwareCanvas : public Canvas {
public:
    // `view` is the region of the virtual 1920x1080 world shown in the width x height output (stretched
    // to fit; callers choose views with the output aspect ratio). `images` may be null (no images).
    SoftwareCanvas(int width, int height, RectF view, std::shared_ptr<ImageLibrary> images);

    void clear(RGBA color);
    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<unsigned char>& pixels() const { return px_; }   // RGBA8
    std::vector<unsigned char>& pixels() { return px_; }

    void triangle(Vec2 a, Vec2 b, Vec2 c, RGBA color) override;
    void circle(Vec2 centre, float radius, RGBA color) override;
    void line(Vec2 a, Vec2 b, float thickness, RGBA color) override;
    void ellipse(Vec2 centre, float rx, float ry, RGBA color) override;
    void rect(RectF r, RGBA color) override;
    void rectGradientV(RectF r, RGBA top, RGBA bottom) override;
    bool image(const std::string& key, RectF src, RectF dst, RGBA tint, bool additive) override;
    bool imageSize(const std::string& key, int& width, int& height) override;

private:
    Vec2 toPixel(Vec2 v) const { return Vec2{(v.x - view_.x) * sx_, (v.y - view_.y) * sy_}; }
    void blend(int x, int y, float r, float g, float b, float a);
    void blendAdd(int x, int y, float r, float g, float b, float a);
    int width_, height_;
    RectF view_;
    float sx_, sy_;
    std::shared_ptr<ImageLibrary> images_;
    std::vector<unsigned char> px_;
};
