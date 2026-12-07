#include "SoftwareCanvas.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>

// stb_image 2.30 (public domain / MIT, extern/stb/stb_image.h): PNG only, all symbols static so the game's
// copy inside raylib never clashes with this one.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../extern/stb/stb_image.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

// ------------------------------------------------------------------------------------------ images
ImageLibrary::ImageLibrary(std::string root) : root_(std::move(root)) {}

bool ImageLibrary::validKey(const std::string& key) {
    if (key.size() < 5 || key.size() > 200 || key.compare(key.size() - 4, 4, ".png") != 0) return false;
    std::size_t start = 0;
    while (start < key.size()) {
        const std::size_t end = std::min(key.find('/', start), key.size());
        if (end == start) return false;                                  // empty segment / absolute path
        const std::string segment = key.substr(start, end - start);
        if (segment == "." || segment == "..") return false;
        for (std::size_t i = 0; i < segment.size(); ++i) {
            const char c = segment[i];
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
                            (c == '.' && end == key.size() && i + 4 == segment.size());
            if (!ok) return false;
        }
        start = end + 1;
    }
    return true;
}

const ImageRGBA* ImageLibrary::get(const std::string& key) {
    if (root_.empty() || !validKey(key)) return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.get();
    std::unique_ptr<ImageRGBA> image;
    std::ifstream in(std::filesystem::u8path(root_) / std::filesystem::u8path(key), std::ios::binary);
    if (in) {
        const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!bytes.empty() && bytes.size() < 64u * 1024u * 1024u) {
            int w = 0, h = 0, n = 0;
            unsigned char* data = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n, 4);
            if (data && w > 0 && h > 0 && w <= 8192 && h <= 8192) {
                image = std::make_unique<ImageRGBA>();
                image->width = w; image->height = h;
                image->pixels.assign(data, data + static_cast<std::size_t>(w) * h * 4);
            }
            if (data) stbi_image_free(data);
        }
    }
    const ImageRGBA* result = image.get();
    cache_.emplace(key, std::move(image));
    return result;
}

std::shared_ptr<ImageLibrary> ImageLibrary::shared(const std::string& root) {
    static std::mutex m;
    static std::unordered_map<std::string, std::weak_ptr<ImageLibrary>> libraries;
    std::lock_guard<std::mutex> lock(m);
    auto& slot = libraries[root];
    if (auto alive = slot.lock()) return alive;
    auto created = std::make_shared<ImageLibrary>(root);
    slot = created;
    return created;
}

// ------------------------------------------------------------------------------------------ canvas
SoftwareCanvas::SoftwareCanvas(int width, int height, RectF view, std::shared_ptr<ImageLibrary> images)
    : width_(std::max(1, width)), height_(std::max(1, height)), view_(view),
      sx_(static_cast<float>(std::max(1, width)) / view.w), sy_(static_cast<float>(std::max(1, height)) / view.h),
      images_(std::move(images)), px_(static_cast<std::size_t>(std::max(1, width)) * std::max(1, height) * 4, 0) {}

void SoftwareCanvas::clear(RGBA c) {
    for (std::size_t i = 0; i < px_.size(); i += 4) { px_[i] = c.r; px_[i + 1] = c.g; px_[i + 2] = c.b; px_[i + 3] = 255; }
}

namespace {
inline unsigned char toByte(float v) { return static_cast<unsigned char>(std::clamp(v, 0.0f, 255.0f) + 0.5f); }
}

void SoftwareCanvas::blend(int x, int y, float r, float g, float b, float a) {
    if (a <= 0.0f) return;
    unsigned char* p = &px_[(static_cast<std::size_t>(y) * width_ + x) * 4];
    const float ia = 1.0f - a;
    p[0] = toByte(r * a + p[0] * ia); p[1] = toByte(g * a + p[1] * ia); p[2] = toByte(b * a + p[2] * ia);
    p[3] = 255;
}
void SoftwareCanvas::blendAdd(int x, int y, float r, float g, float b, float a) {
    if (a <= 0.0f) return;
    unsigned char* p = &px_[(static_cast<std::size_t>(y) * width_ + x) * 4];
    p[0] = toByte(p[0] + r * a); p[1] = toByte(p[1] + g * a); p[2] = toByte(p[2] + b * a);
}

void SoftwareCanvas::triangle(Vec2 a, Vec2 b, Vec2 c, RGBA col) {
    if (col.a == 0) return;
    a = toPixel(a); b = toPixel(b); c = toPixel(c);
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::abs(area) < 1e-9f) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))));
    const int x1 = std::min(width_ - 1, static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))));
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))));
    const int y1 = std::min(height_ - 1, static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))));
    const float s = area > 0 ? 1.0f : -1.0f;
    const float alpha = col.a / 255.0f;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float px = x + 0.5f, py = y + 0.5f;
            const float w0 = s * ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x));
            const float w1 = s * ((c.x - b.x) * (py - b.y) - (c.y - b.y) * (px - b.x));
            const float w2 = s * ((a.x - c.x) * (py - c.y) - (a.y - c.y) * (px - c.x));
            if (w0 >= 0 && w1 >= 0 && w2 >= 0) blend(x, y, col.r, col.g, col.b, alpha);
        }
}

void SoftwareCanvas::ellipse(Vec2 centre, float rx, float ry, RGBA col) {
    if (col.a == 0 || rx <= 0 || ry <= 0) return;
    const Vec2 c = toPixel(centre);
    const float ax = rx * sx_, ay = ry * sy_;
    const int x0 = std::max(0, static_cast<int>(std::floor(c.x - ax))), x1 = std::min(width_ - 1, static_cast<int>(std::ceil(c.x + ax)));
    const int y0 = std::max(0, static_cast<int>(std::floor(c.y - ay))), y1 = std::min(height_ - 1, static_cast<int>(std::ceil(c.y + ay)));
    const float alpha = col.a / 255.0f;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float dx = (x + 0.5f - c.x) / ax, dy = (y + 0.5f - c.y) / ay;
            if (dx * dx + dy * dy <= 1.0f) blend(x, y, col.r, col.g, col.b, alpha);
        }
}

void SoftwareCanvas::circle(Vec2 centre, float radius, RGBA col) { ellipse(centre, radius, radius, col); }

void SoftwareCanvas::line(Vec2 a, Vec2 b, float thickness, RGBA col) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-6f || thickness <= 0) return;
    const float hx = -dy / len * thickness * 0.5f, hy = dx / len * thickness * 0.5f;   // quad, no caps (as DrawLineEx)
    const Vec2 p0{a.x + hx, a.y + hy}, p1{a.x - hx, a.y - hy}, p2{b.x - hx, b.y - hy}, p3{b.x + hx, b.y + hy};
    triangle(p0, p1, p2, col);
    triangle(p0, p2, p3, col);
}

void SoftwareCanvas::rect(RectF r, RGBA col) { rectGradientV(r, col, col); }

void SoftwareCanvas::rectGradientV(RectF r, RGBA top, RGBA bottom) {
    const Vec2 a = toPixel(Vec2{r.x, r.y}), b = toPixel(Vec2{r.x + r.w, r.y + r.h});
    const int x0 = std::max(0, static_cast<int>(std::floor(a.x + 0.5f))), x1 = std::min(width_, static_cast<int>(std::floor(b.x + 0.5f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(a.y + 0.5f))), y1 = std::min(height_, static_cast<int>(std::floor(b.y + 0.5f)));
    const float span = std::max(1e-6f, b.y - a.y);
    for (int y = y0; y < y1; ++y) {
        const float t = std::clamp((y + 0.5f - a.y) / span, 0.0f, 1.0f);
        const float cr = top.r + (bottom.r - top.r) * t, cg = top.g + (bottom.g - top.g) * t;
        const float cb = top.b + (bottom.b - top.b) * t, ca = (top.a + (bottom.a - top.a) * t) / 255.0f;
        for (int x = x0; x < x1; ++x) blend(x, y, cr, cg, cb, ca);
    }
}

bool SoftwareCanvas::imageSize(const std::string& key, int& w, int& h) {
    const ImageRGBA* img = images_ ? images_->get(key) : nullptr;
    if (!img) return false;
    w = img->width; h = img->height;
    return true;
}

bool SoftwareCanvas::image(const std::string& key, RectF src, RectF dst, RGBA tint, bool additive) {
    const ImageRGBA* img = images_ ? images_->get(key) : nullptr;
    if (!img) return false;
    if (tint.a == 0 || dst.w == 0 || dst.h == 0 || src.h == 0 || src.w == 0) return true;
    const bool flip = src.w < 0;
    const float sw = std::abs(src.w);
    const Vec2 a = toPixel(Vec2{dst.x, dst.y}), b = toPixel(Vec2{dst.x + dst.w, dst.y + dst.h});
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x)))), x1 = std::min(width_ - 1, static_cast<int>(std::ceil(std::max(a.x, b.x))));
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y)))), y1 = std::min(height_ - 1, static_cast<int>(std::ceil(std::max(a.y, b.y))));
    // Box-filtered sampling: k x k bilinear samples per output pixel when the image is minified.
    const float footprintX = sw / std::max(1e-6f, std::abs(b.x - a.x)), footprintY = std::abs(src.h) / std::max(1e-6f, std::abs(b.y - a.y));
    const int k = std::clamp(static_cast<int>(std::ceil(std::max(footprintX, footprintY))), 1, 4);
    const float tr = tint.r / 255.0f, tg = tint.g / 255.0f, tb = tint.b / 255.0f, ta = tint.a / 255.0f;
    auto texel = [&](float u, float v, float out[4]) {          // bilinear, clamped to the image
        u = std::clamp(u - 0.5f, 0.0f, img->width - 1.0f); v = std::clamp(v - 0.5f, 0.0f, img->height - 1.0f);
        const int iu = static_cast<int>(u), iv = static_cast<int>(v);
        const int iu1 = std::min(iu + 1, img->width - 1), iv1 = std::min(iv + 1, img->height - 1);
        const float fu = u - iu, fv = v - iv;
        const unsigned char* p00 = &img->pixels[(static_cast<std::size_t>(iv) * img->width + iu) * 4];
        const unsigned char* p10 = &img->pixels[(static_cast<std::size_t>(iv) * img->width + iu1) * 4];
        const unsigned char* p01 = &img->pixels[(static_cast<std::size_t>(iv1) * img->width + iu) * 4];
        const unsigned char* p11 = &img->pixels[(static_cast<std::size_t>(iv1) * img->width + iu1) * 4];
        for (int c = 0; c < 4; ++c)
            out[c] = (p00[c] * (1 - fu) + p10[c] * fu) * (1 - fv) + (p01[c] * (1 - fu) + p11[c] * fu) * fv;
    };
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            float acc[4] = {0, 0, 0, 0};
            int n = 0;
            for (int sy = 0; sy < k; ++sy)
                for (int sxi = 0; sxi < k; ++sxi) {
                    const float px = x + (sxi + 0.5f) / k, py = y + (sy + 0.5f) / k;
                    const float tx = (px - a.x) / (b.x - a.x), ty = (py - a.y) / (b.y - a.y);
                    if (tx < 0 || tx > 1 || ty < 0 || ty > 1) continue;
                    const float u = flip ? src.x + sw - tx * sw : src.x + tx * sw;
                    const float v = src.y + ty * src.h;
                    float t[4]; texel(u, v, t);
                    // premultiplied accumulation so transparent texels do not darken edges
                    acc[0] += t[0] * t[3]; acc[1] += t[1] * t[3]; acc[2] += t[2] * t[3]; acc[3] += t[3];
                    ++n;
                }
            if (n == 0 || acc[3] <= 0) continue;
            const float alpha = acc[3] / (255.0f * k * k) * ta;
            const float r = acc[0] / acc[3] * tr, g = acc[1] / acc[3] * tg, bl = acc[2] / acc[3] * tb;
            if (additive) blendAdd(x, y, r, g, bl, alpha); else blend(x, y, r, g, bl, alpha);
        }
    return true;
}
