#include "core/anchor.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kReachPx = 28;
// Screen distances this close count as equal.
constexpr float kEndTiePx = 4, kInkTiePx = 1.5f;
// A shape counts as seen from its side when it looks this many times longer than wide.
constexpr float kThinness = 6;
// How far behind a face ink still counts as being on it.
constexpr float kOnFacePx = 6;

class Best {
public:
    Best(const Camera& camera, const std::vector<Face>& faces, Vec2 pixel, std::optional<float> preferred,
         float tie)
        : camera_(camera), faces_(faces), pixel_(pixel), preferred_(preferred), tie_(tie) {}

    void offer(Vec3 p) {
        float distance = length(Vec2{p.x, p.y} - pixel_);
        if (distance > kReachPx || distance > distance_ + tie_) return;
        float cost = preferred_ ? std::abs(p.z - *preferred_) : p.z;
        bool better = distance < distance_ - tie_ || cost < cost_;
        if (!better && distance >= distance_) return;
        if (isHidden(camera_, faces_, camera_.ray({p.x, p.y}).origin + camera_.forward() * p.z)) return;
        if (better) {
            cost_ = cost;
            place_ = p;
        }
        distance_ = std::min(distance_, distance);
    }
    std::optional<Vec3> place() const { return place_; }

private:
    const Camera& camera_;
    const std::vector<Face>& faces_;
    Vec2 pixel_;
    std::optional<float> preferred_;
    float tie_;
    float distance_ = 1e9f, cost_ = 1e9f;
    std::optional<Vec3> place_;
};

bool closedStroke(const Stroke& stroke) {
    Vec3 low = stroke.points[0].position, high = low;
    for (const StrokePoint& p : stroke.points) {
        Vec3 q = p.position;
        low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)};
        high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)};
    }
    return stroke.points.size() > 3 &&
           length(stroke.points.front().position - stroke.points.back().position) < 0.15f * length(high - low);
}

struct Around {
    float depth;
    float area;
};
// Where a closed stroke goes round the pixel: its depth there, and its area.
std::optional<Around> around(const Camera& camera, const Stroke& stroke, const std::vector<Face>& faces,
                             Vec2 pixel) {
    if (!closedStroke(stroke)) return std::nullopt;
    std::vector<Vec2> outline;
    std::vector<Vec3> world;
    for (const StrokePoint& p : stroke.points) {
        Vec3 s = camera.project(p.position);
        outline.push_back({s.x, s.y});
        world.push_back(p.position);
    }
    if (!contains(outline, pixel)) return std::nullopt;
    Vec3 normal = outlineNormal(world);
    Ray ray = camera.ray(pixel);
    float facing = dot(normal, ray.dir);
    if (std::abs(facing) < 0.02f) return std::nullopt;
    float depth = dot(normal, world[0] - ray.origin) / facing;
    if (isHidden(camera, faces, ray.origin + ray.dir * depth)) return std::nullopt;
    return Around{depth, area(outline)};
}
}  // namespace

bool isHidden(const Camera& camera, const std::vector<Face>& faces, Vec3 point) {
    if (faces.empty()) return false;
    Vec3 p = camera.project(point);
    auto front = hitFaces(faces, camera.ray({p.x, p.y}));
    return front && front->distance < p.z - kOnFacePx / camera.scale();
}

std::optional<Vec3> inkPoint(const Camera& camera, const std::vector<Stroke>& strokes,
                              const std::vector<Face>& faces, Vec2 pixel,
                              std::optional<float> preferred) {
    Best ends(camera, faces, pixel, preferred, kEndTiePx), ink(camera, faces, pixel, preferred, kInkTiePx);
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
        if (!closedStroke(stroke)) {  // the ends of a closed shape mean nothing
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
    return ends.place() ? ends.place() : ink.place();
}

std::optional<float> inkDepth(const Camera& camera, const std::vector<Stroke>& strokes,
                              const std::vector<Face>& faces, Vec2 pixel, std::optional<float> preferred) {
    auto place = inkPoint(camera, strokes, faces, pixel, preferred);
    if (!place) return std::nullopt;
    return place->z;
}

std::optional<Face> enclosingFace(const Camera& camera, const std::vector<Stroke>& strokes,
                                  const std::vector<Face>& faces, Vec2 pixel) {
    std::optional<size_t> best;
    float front = 0;
    for (size_t n = 0; n < strokes.size(); ++n) {
        auto found = around(camera, strokes[n], faces, pixel);
        if (found && (!best || found->depth < front)) best = n, front = found->depth;
    }
    if (!best) return std::nullopt;
    std::vector<Vec3> line;
    for (const StrokePoint& p : strokes[*best].points) line.push_back(p.position);
    auto outline = makeOutline(line, true);
    if (!outline) return std::nullopt;
    Vec3 normal = outlineNormal(*outline);
    return Face{std::move(*outline), normal, 0};
}

std::optional<size_t> pickStroke(const Camera& camera, const std::vector<Stroke>& strokes,
                                 const std::vector<Face>& faces, Vec2 pixel) {
    std::optional<size_t> best;
    float nearest = kReachPx, front = 0;
    for (size_t n = 0; n < strokes.size(); ++n) {
        const auto& points = strokes[n].points;
        Vec3 previous = camera.project(points[0].position);
        for (const StrokePoint& point : points) {
            Vec3 p = camera.project(point.position);
            Vec2 a{previous.x, previous.y}, d = Vec2{p.x, p.y} - a;
            float len2 = dot(d, d);
            float t = len2 > 0 ? std::clamp(dot(pixel - a, d) / len2, 0.0f, 1.0f) : 1.0f;
            Vec3 at = previous + (p - previous) * t;
            previous = p;
            float distance = length(a + d * t - pixel);
            // Of ink in the same place, the front one.
            bool better = distance < nearest - kInkTiePx || (best && distance < nearest + kInkTiePx && at.z < front);
            if (!better || isHidden(camera, faces, camera.ray({at.x, at.y}).origin + camera.forward() * at.z))
                continue;
            nearest = std::min(nearest, distance);
            front = at.z;
            best = n;
        }
    }
    if (best) return best;
    for (size_t n = 0; n < strokes.size(); ++n) {
        auto found = around(camera, strokes[n], faces, pixel);
        if (found && (!best || found->depth < front)) best = n, front = found->depth;
    }
    return best;
}

std::optional<Enclosing> enclosingStroke(const Camera& camera, const std::vector<Stroke>& strokes,
                                         const std::vector<Face>& faces, Vec2 pixel) {
    std::optional<Enclosing> best;
    for (size_t n = 0; n < strokes.size(); ++n) {
        auto found = around(camera, strokes[n], faces, pixel);
        if (found && (!best || found->area < best->area)) best = Enclosing{n, found->area};
    }
    return best;
}
