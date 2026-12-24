#include "render/canvas.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <utility>

Canvas::Canvas(int width, int height)
    : width_(width), height_(height), pixels_(static_cast<size_t>(width) * height, 255),
      dirty_{0, 0, width, height} {}

namespace {
Rect unite(Rect a, Rect b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return {std::min(a.x0, b.x0), std::min(a.y0, b.y0), std::max(a.x1, b.x1), std::max(a.y1, b.y1)};
}

// An even pattern (Bayer's 8x8 matrix): a pixel is black if the grey exceeds this.
float evenThreshold(int x, int y) {
    int v = 0, a = x ^ y;
    for (int bit = 0; bit < 3; ++bit) v = v << 2 | (a >> bit & 1) << 1 | (y >> bit & 1);
    return (v + 0.5f) / 64;
}

// The same with the irregularity of paper: slightly blotchy noise, ranked so that every
// grey keeps its density.
constexpr int kGrain = 128;
const std::array<float, kGrain * kGrain>& grain() {
    static const auto table = [] {
        constexpr int n = kGrain * kGrain;
        std::vector<float> noise(n), blurred(n);
        uint32_t seed = 12345;
        for (float& v : noise) {
            seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
            v = static_cast<float>(seed >> 8) / (1 << 24);
        }
        for (int y = 0; y < kGrain; ++y)
            for (int x = 0; x < kGrain; ++x) {
                float sum = 0;
                for (int dy = 0; dy < 3; ++dy)
                    for (int dx = 0; dx < 3; ++dx)
                        sum += noise[(y + dy) % kGrain * kGrain + (x + dx) % kGrain];
                blurred[y * kGrain + x] = sum / 9 * 2 + noise[y * kGrain + x] * 0.7f;
            }
        std::vector<int> order(n);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return blurred[a] < blurred[b]; });
        std::array<float, kGrain * kGrain> out{};
        for (int i = 0; i < n; ++i) out[order[i]] = (i + 0.5f) / n;
        return out;
    }();
    return table;
}
}  // namespace

void Canvas::markDirty(Rect r) {
    if (r.empty()) return;
    dirty_ = unite(dirty_, r);
    content_ = unite(content_, r);
}

void Canvas::clear() {
    fill(content_, false);
    content_ = {};
}

void Canvas::fill(Rect r, bool black) {
    r = {std::max(r.x0, 0), std::max(r.y0, 0), std::min(r.x1, width_), std::min(r.y1, height_)};
    if (r.empty()) return;
    for (int y = r.y0; y < r.y1; ++y) {
        uint8_t* p = &pixels_[static_cast<size_t>(y) * width_];
        std::fill(p + r.x0, p + r.x1, black ? uint8_t{0} : uint8_t{255});
    }
    markDirty(r);
}

void Canvas::roundRect(Rect r, int radius, bool black) {
    for (int y = r.y0; y < r.y1; ++y) {
        int in = std::max(std::max(r.y0 + radius - y, y - (r.y1 - 1 - radius)), 0);
        int cut = radius - static_cast<int>(std::lround(std::sqrt(static_cast<float>(radius * radius - in * in))));
        fill({r.x0 + cut, y, r.x1 - cut, y + 1}, black);
    }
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

void Canvas::line(Vec2 a, float ra, Vec2 b, float rb, const Ink& ink) {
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

    const bool plain = !ink.depth && !ink.white && ink.densityA >= 1 && ink.densityB >= 1;
    const float* paper = ink.grain ? grain().data() : nullptr;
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
            if (!plain) {
                float density = ink.densityA + (ink.densityB - ink.densityA) * t;
                if (density < 1 && !ink.white &&
                    density <= (paper ? paper[y % kGrain * kGrain + x % kGrain] : evenThreshold(x, y)))
                    continue;
                if (ink.depth && ink.depthA + (ink.depthB - ink.depthA) * t >
                                     ink.depth[static_cast<size_t>(y) * width_ + x])
                    continue;
            }
            p[x] = ink.white ? 255 : 0;
            drawn = {std::min(drawn.x0, x), std::min(drawn.y0, y), std::max(drawn.x1, x + 1),
                     std::max(drawn.y1, y + 1)};
        }
    }
    markDirty(drawn);
}

void Canvas::thinLine(Vec2 a, Vec2 b) {
    // Clip to the canvas first; the coordinates can be far outside it.
    float t0 = 0, t1 = 1;
    Vec2 d = b - a;
    auto clip = [&](float start, float delta, float max) {
        if (delta == 0) return start >= 0 && start <= max;
        float in = -start / delta, out = (max - start) / delta;
        if (in > out) std::swap(in, out);
        t0 = std::max(t0, in);
        t1 = std::min(t1, out);
        return t0 <= t1;
    };
    if (!clip(a.x, d.x, width_ - 1.0f) || !clip(a.y, d.y, height_ - 1.0f)) return;
    Vec2 p = a + d * t0, q = a + d * t1;
    int steps = static_cast<int>(std::ceil(std::max(std::abs(q.x - p.x), std::abs(q.y - p.y))));
    Vec2 step = (q - p) * (1.0f / std::max(steps, 1));
    auto column = [&](float x) { return std::clamp(static_cast<int>(x + 0.5f), 0, width_ - 1); };
    auto row = [&](float y) { return std::clamp(static_cast<int>(y + 0.5f), 0, height_ - 1); };
    for (int i = 0; i <= steps; ++i) {
        Vec2 at = p + step * static_cast<float>(i);
        pixels_[static_cast<size_t>(row(at.y)) * width_ + column(at.x)] = 0;
    }
    markDirty({column(std::min(p.x, q.x)), row(std::min(p.y, q.y)),
               column(std::max(p.x, q.x)) + 1, row(std::max(p.y, q.y)) + 1});
}

void Canvas::copy(const Canvas& from, int x, int y) {
    Rect r{std::max(x, 0), std::max(y, 0), std::min(x + from.width(), width_),
           std::min(y + from.height(), height_)};
    if (r.empty()) return;
    for (int row = r.y0; row < r.y1; ++row) {
        const uint8_t* source = from.row(row - y) + (r.x0 - x);
        std::copy(source, source + r.width(), &pixels_[static_cast<size_t>(row) * width_ + r.x0]);
    }
    markDirty(r);
}

void Canvas::polygon(const std::vector<Vec2>& points, float grey, DepthPlane plane, float slack,
                     std::vector<float>& depth) {
    float top = points[0].y, bottom = top;
    for (Vec2 p : points) top = std::min(top, p.y), bottom = std::max(bottom, p.y);
    int y0 = static_cast<int>(std::ceil(std::clamp(top, 0.0f, static_cast<float>(height_))));
    int y1 = static_cast<int>(std::floor(std::clamp(bottom, -1.0f, height_ - 1.0f)));
    Rect drawn{width_, height_, 0, 0};
    std::vector<float> crossings;
    for (int y = y0; y <= y1; ++y) {
        crossings.clear();
        for (size_t i = 0, j = points.size() - 1; i < points.size(); j = i++) {
            Vec2 a = points[i], b = points[j];
            if ((a.y > y) != (b.y > y)) crossings.push_back((b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x);
        }
        std::sort(crossings.begin(), crossings.end());
        uint8_t* p = &pixels_[static_cast<size_t>(y) * width_];
        float* z = &depth[static_cast<size_t>(y) * width_];
        for (size_t i = 0; i + 1 < crossings.size(); i += 2) {
            // Half a pixel more at each side, so that neighbours leave no gap.
            float left = std::clamp(crossings[i] - 0.5f, 0.0f, static_cast<float>(width_));
            float right = std::clamp(crossings[i + 1] + 0.5f, -1.0f, width_ - 1.0f);
            int from = static_cast<int>(std::ceil(left)), to = static_cast<int>(std::floor(right));
            for (int x = from; x <= to; ++x) {
                float d = plane.at + plane.dx * x + plane.dy * y;
                if (d > z[x] + slack) continue;
                z[x] = std::min(z[x], d);
                p[x] = grey > evenThreshold(x, y) ? 0 : 255;
            }
            if (from <= to)
                drawn = {std::min(drawn.x0, from), std::min(drawn.y0, y), std::max(drawn.x1, to + 1), y + 1};
        }
    }
    markDirty(drawn);
}
