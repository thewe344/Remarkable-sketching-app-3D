#include "core/eraser.h"

#include <algorithm>
#include <cmath>

#include "core/anchor.h"

namespace {
constexpr float kStepPx = 2;

// The erased part of the screen, in cells of kStepPx.
class Mask {
public:
    Mask(int width, int height, const std::vector<Vec2>& path, float radius)
        : r(radius), columns_(static_cast<int>(width / kStepPx) + 1), rows_(static_cast<int>(height / kStepPx) + 1),
          cells_(static_cast<size_t>(columns_) * rows_, 0) {
        disc(path[0]);
        for (size_t i = 1; i < path.size(); ++i) {
            Vec2 d = path[i] - path[i - 1];
            int steps = static_cast<int>(length(d) / 4) + 1;
            for (int k = 1; k <= steps; ++k) disc(path[i - 1] + d * (static_cast<float>(k) / steps));
        }
    }
    bool at(Vec2 p) const {
        if (!(p.x >= low_.x && p.y >= low_.y && p.x <= high_.x && p.y <= high_.y)) return false;
        int x = static_cast<int>(p.x / kStepPx + 0.5f), y = static_cast<int>(p.y / kStepPx + 0.5f);
        return x >= 0 && y >= 0 && x < columns_ && y < rows_ && cells_[static_cast<size_t>(y) * columns_ + x];
    }
    bool mayTouch(Vec2 a, Vec2 b) const {
        return std::max(a.x, b.x) >= low_.x && std::max(a.y, b.y) >= low_.y &&
               std::min(a.x, b.x) <= high_.x && std::min(a.y, b.y) <= high_.y;
    }

private:
    void disc(Vec2 c) {
        low_ = {std::min(low_.x, c.x - r), std::min(low_.y, c.y - r)};
        high_ = {std::max(high_.x, c.x + r), std::max(high_.y, c.y + r)};
        int y0 = std::max(int((c.y - r) / kStepPx), 0), y1 = std::min(int((c.y + r) / kStepPx) + 1, rows_ - 1);
        int x0 = std::max(int((c.x - r) / kStepPx), 0), x1 = std::min(int((c.x + r) / kStepPx) + 1, columns_ - 1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if (length(Vec2{x * kStepPx, y * kStepPx} - c) <= r) cells_[static_cast<size_t>(y) * columns_ + x] = 1;
    }
    float r;
    int columns_, rows_;
    std::vector<char> cells_;
    Vec2 low_{1e9f, 1e9f}, high_{-1e9f, -1e9f};
};
}  // namespace

std::vector<std::pair<size_t, std::vector<Stroke>>> eraseInk(const Camera& camera,
                                                             const std::vector<Stroke>& strokes,
                                                             const std::vector<Face>& faces,
                                                             const std::vector<Vec2>& path, float radius) {
    std::vector<std::pair<size_t, std::vector<Stroke>>> changes;
    if (path.empty()) return changes;
    Mask mask(camera.width(), camera.height(), path, radius);
    auto screen = [&](Vec3 p) {
        Vec3 s = camera.project(p);
        return Vec2{s.x, s.y};
    };
    auto erased = [&](Vec2 at, Vec3 world) { return mask.at(at) && !isHidden(camera, faces, world); };

    for (size_t n = 0; n < strokes.size(); ++n) {
        const Stroke& stroke = strokes[n];
        std::vector<Stroke> left;
        bool changed = false, open = false;
        auto keep = [&](const StrokePoint& p) {
            if (!open) left.push_back({{}, stroke.brush, stroke.size});
            open = true;
            left.back().points.push_back(p);
        };
        Vec2 from = screen(stroke.points[0].position);
        if (erased(from, stroke.points[0].position)) changed = true;
        else keep(stroke.points[0]);
        for (size_t i = 1; i < stroke.points.size(); ++i) {
            const StrokePoint &a = stroke.points[i - 1], &b = stroke.points[i];
            Vec2 to = screen(b.position);
            if (mask.mayTouch(from, to)) {
                int steps = std::clamp(static_cast<int>(std::ceil(length(to - from) / kStepPx)), 1, 4000);
                for (int k = 1; k <= steps; ++k) {
                    float t = static_cast<float>(k) / steps;
                    StrokePoint p = k == steps ? b
                                               : StrokePoint{a.position + (b.position - a.position) * t, b.normal,
                                                             a.pressure + (b.pressure - a.pressure) * t};
                    if (erased(from + (to - from) * t, p.position)) {
                        changed = true;
                        open = false;
                    } else if (!open || k == steps) {
                        keep(p);
                    } else {
                        // Remember how far the piece reaches, in case it ends here.
                        StrokePoint next = p;
                        float u = static_cast<float>(k + 1) / steps;
                        next.position = a.position + (b.position - a.position) * u;
                        if (erased(from + (to - from) * u, next.position)) keep(p);
                    }
                }
            } else {
                keep(b);
            }
            from = to;
        }
        if (!changed) continue;
        // Specks beside the eraser go too.
        left.erase(std::remove_if(left.begin(), left.end(), [](const Stroke& s) { return s.points.size() < 2; }),
                   left.end());
        changes.push_back({n, std::move(left)});
    }
    return changes;
}
