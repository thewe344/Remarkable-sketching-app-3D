#include "render/canvas.h"

#include <algorithm>
#include <utility>

Canvas::Canvas(int width, int height)
    : width_(width), height_(height), pixels_(static_cast<size_t>(width) * height, 255),
      dirty_{0, 0, width, height} {}

void Canvas::clear() {
    std::fill(pixels_.begin(), pixels_.end(), uint8_t{255});
    dirty_ = {0, 0, width_, height_};
}

void Canvas::erase(Rect r) {
    for (int y = r.y0; y < r.y1; ++y) {
        uint8_t* p = &pixels_[static_cast<size_t>(y) * width_];
        std::fill(p + r.x0, p + r.x1, uint8_t{255});
    }
    markDirty(r);
}

void Canvas::markDirty(Rect r) {
    if (r.empty()) return;
    if (dirty_.empty())
        dirty_ = r;
    else
        dirty_ = {std::min(dirty_.x0, r.x0), std::min(dirty_.y0, r.y0), std::max(dirty_.x1, r.x1),
                  std::max(dirty_.y1, r.y1)};
}

Rect Canvas::takeDirty() { return std::exchange(dirty_, {}); }

void Canvas::square(Vec2 c, int size) {
    // Reject before converting: a float outside int's range must not be cast.
    if (!(c.x > -size && c.y > -size && c.x < width_ + size && c.y < height_ + size)) return;
    int x = static_cast<int>(std::lround(c.x)) - size / 2;
    int y = static_cast<int>(std::lround(c.y)) - size / 2;
    Rect r{std::max(x, 0), std::max(y, 0), std::min(x + size, width_), std::min(y + size, height_)};
    if (r.empty()) return;
    for (int row = r.y0; row < r.y1; ++row) {
        uint8_t* p = &pixels_[static_cast<size_t>(row) * width_];
        std::fill(p + r.x0, p + r.x1, uint8_t{0});
    }
    markDirty(r);
}

void Canvas::line(Vec2 a, float ra, Vec2 b, float rb) {
    // Below this radius a line can slip between pixel centres and show gaps.
    constexpr float kMinRadius = 0.71f;
    ra = std::max(ra, kMinRadius);
    rb = std::max(rb, kMinRadius);
    float r = std::max(ra, rb);

    float fx0 = std::max(std::min(a.x, b.x) - r, 0.0f);
    float fy0 = std::max(std::min(a.y, b.y) - r, 0.0f);
    float fx1 = std::min(std::max(a.x, b.x) + r, width_ - 1.0f);
    float fy1 = std::min(std::max(a.y, b.y) + r, height_ - 1.0f);
    if (!(fx0 <= fx1 && fy0 <= fy1)) return;
    int x0 = static_cast<int>(std::ceil(fx0)), x1 = static_cast<int>(std::floor(fx1));
    int y0 = static_cast<int>(std::ceil(fy0)), y1 = static_cast<int>(std::floor(fy1));

    Vec2 d = b - a;
    float len2 = dot(d, d);
    float invLen2 = len2 > 0 ? 1 / len2 : 0;
    bool steep = std::abs(d.y) > 1e-3f;
    // Horizontal half-width of the infinite band of radius r around the line.
    float half = steep ? r * std::sqrt(len2) / std::abs(d.y) : 0;

    Rect drawn{width_, height_, 0, 0};
    for (int y = y0; y <= y1; ++y) {
        int from = x0, to = x1;
        if (steep) {
            float cx = a.x + (y - a.y) * d.x / d.y;
            // Clamp as floats, in the canvas range, before converting.
            from = static_cast<int>(
                std::ceil(std::clamp(cx - half, static_cast<float>(x0), x1 + 1.0f)));
            to = static_cast<int>(
                std::floor(std::clamp(cx + half, x0 - 1.0f, static_cast<float>(x1))));
        }
        uint8_t* p = &pixels_[static_cast<size_t>(y) * width_];
        for (int x = from; x <= to; ++x) {
            Vec2 rel{x - a.x, y - a.y};
            float t = std::clamp(dot(rel, d) * invLen2, 0.0f, 1.0f);
            Vec2 off = rel - d * t;
            float rt = ra + (rb - ra) * t;
            if (dot(off, off) > rt * rt) continue;
            p[x] = 0;
            drawn = {std::min(drawn.x0, x), std::min(drawn.y0, y), std::max(drawn.x1, x + 1),
                     std::max(drawn.y1, y + 1)};
        }
    }
    markDirty(drawn);
}
