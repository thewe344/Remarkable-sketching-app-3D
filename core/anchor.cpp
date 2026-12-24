#include "core/anchor.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kReachPx = 28;
// Screen distances this close count as equal.
constexpr float kEndTiePx = 4, kInkTiePx = 1.5f;
// A shape counts as seen from its side when it looks this many times longer than wide.
constexpr float kThinness = 6;
// Ends closer than this part of the stroke's extent make it a closed shape, whose ends
// mean nothing.
constexpr float kClosedGap = 0.15f;

class Best {
public:
    Best(Vec2 pixel, std::optional<float> preferred, float tie)
        : pixel_(pixel), preferred_(preferred), tie_(tie) {}

    void offer(Vec3 p) {
        float distance = length(Vec2{p.x, p.y} - pixel_);
        if (distance > kReachPx || distance > distance_ + tie_) return;
        float cost = preferred_ ? std::abs(p.z - *preferred_) : p.z;
        if (distance < distance_ - tie_ || cost < cost_) {
            cost_ = cost;
            depth_ = p.z;
        }
        distance_ = std::min(distance_, distance);
    }
    std::optional<float> depth() const { return depth_; }

private:
    Vec2 pixel_;
    std::optional<float> preferred_;
    float tie_;
    float distance_ = 1e9f, cost_ = 1e9f;
    std::optional<float> depth_;
};
}  // namespace

std::optional<float> inkDepth(const Camera& camera, const std::vector<Stroke>& strokes, Vec2 pixel,
                              std::optional<float> preferred) {
    Best ends(pixel, preferred, kEndTiePx), ink(pixel, preferred, kInkTiePx);
    for (const Stroke& stroke : strokes) {
        const auto& points = stroke.points;
        Vec2 low{1e9f, 1e9f}, high{-1e9f, -1e9f}, sum;
        float xx = 0, xy = 0, yy = 0;
        Vec3 first = camera.project(points.front().position);
        Vec3 previous = first;
        for (const StrokePoint& point : points) {
            Vec3 p = camera.project(point.position);
            // The nearest place on the segment, since zooming in spreads the points out.
            Vec2 a{previous.x, previous.y}, d = Vec2{p.x, p.y} - a;
            float len2 = dot(d, d);
            float t = len2 > 0 ? std::clamp(dot(pixel - a, d) / len2, 0.0f, 1.0f) : 1.0f;
            ink.offer(previous + (p - previous) * t);
            previous = p;

            low = {std::min(low.x, p.x), std::min(low.y, p.y)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y)};
            Vec2 r{p.x - first.x, p.y - first.y};
            sum = sum + r;
            xx += r.x * r.x, xy += r.x * r.y, yy += r.y * r.y;
        }
        if (pixel.x < low.x - kReachPx || pixel.y < low.y - kReachPx ||
            pixel.x > high.x + kReachPx || pixel.y > high.y + kReachPx)
            continue;

        Vec3 last = previous;
        float gap = length(points.front().position - points.back().position) * camera.scale();
        float extent = 0;
        for (const StrokePoint& point : points)
            extent = std::max(extent, length(point.position - points.front().position));
        if (gap >= kClosedGap * extent * camera.scale()) {
            ends.offer(first);
            ends.offer(last);
        }

        // Principal axis of the points on the screen.
        float n = static_cast<float>(points.size());
        xx = xx / n - sum.x * sum.x / (n * n);
        xy = xy / n - sum.x * sum.y / (n * n);
        yy = yy / n - sum.y * sum.y / (n * n);
        float middle = (xx + yy) / 2, spread = std::hypot((xx - yy) / 2, xy);
        if (middle + spread < kThinness * kThinness * std::max(middle - spread, 0.0f)) continue;
        float angle = 0.5f * std::atan2(2 * xy, xx - yy);
        Vec2 axis{std::cos(angle), std::sin(angle)};
        float least = 1e9f, most = -1e9f;
        Vec3 leastPoint, mostPoint;
        for (const StrokePoint& point : points) {
            Vec3 p = camera.project(point.position);
            float along = dot(Vec2{p.x, p.y}, axis);
            if (along < least) least = along, leastPoint = p;
            if (along > most) most = along, mostPoint = p;
        }
        ends.offer(leastPoint);
        ends.offer(mostPoint);
    }
    return ends.depth() ? ends.depth() : ink.depth();
}
