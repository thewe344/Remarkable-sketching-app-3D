#include "core/guide.h"

#include <algorithm>
#include <utility>

namespace {
// Below about 3 degrees between ray and axis, one pixel covers too much depth to
// draw usefully.
constexpr float kMinAxisSine = 0.05f;
// Overlap at the profile's joints so that rounding cannot leak a ray through.
constexpr float kJointSlack = 1e-4f;

float distanceToSegment(Vec2 p, Vec2 a, Vec2 b) {
    Vec2 ab = b - a;
    float len2 = dot(ab, ab);
    float t = len2 > 0 ? std::clamp(dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
    return length(p - (a + ab * t));
}
}  // namespace

std::optional<Hit> ExtrudedGuide::intersect(const Ray& ray) const {
    // Seen along the axis, the surface is its profile and the ray is a 2D line.
    Vec3 from = ray.origin - origin;
    Vec2 o{dot(from, u), dot(from, v)};
    Vec2 d{dot(ray.dir, u), dot(ray.dir, v)};
    if (length(d) < kMinAxisSine) return std::nullopt;
    float depth0 = dot(from, axis), depthPerT = dot(ray.dir, axis);

    bool found = false;
    float bestT = 0;
    size_t bestSegment = 0;
    for (size_t i = 0; i + 1 < profile.size(); ++i) {
        Vec2 seg = profile[i + 1] - profile[i];
        float denom = cross(d, seg);
        if (std::abs(denom) <= 1e-6f * length(seg)) continue;  // parallel or empty
        Vec2 toStart = profile[i] - o;
        float s = cross(toStart, d) / denom;
        if (s < -kJointSlack || s > 1 + kJointSlack) continue;
        float t = cross(toStart, seg) / denom;
        if (std::abs(depth0 + t * depthPerT) > halfDepth) continue;
        if (!found || t < bestT) {
            found = true;
            bestT = t;
            bestSegment = i;
        }
    }
    if (!found) return std::nullopt;

    Vec2 seg = profile[bestSegment + 1] - profile[bestSegment];
    Vec3 normal = normalize(u * -seg.y + v * seg.x);
    if (dot(normal, ray.dir) > 0) normal = -normal;
    return Hit{ray.origin + ray.dir * bestT, normal, bestT};
}

std::vector<Vec2> simplifyPolyline(const std::vector<Vec2>& points, float tolerance) {
    if (points.size() < 3) return points;
    std::vector<char> keep(points.size(), 0);
    keep.front() = keep.back() = 1;
    std::vector<std::pair<size_t, size_t>> spans{{0, points.size() - 1}};
    while (!spans.empty()) {
        auto [a, b] = spans.back();
        spans.pop_back();
        float worst = tolerance;
        size_t split = 0;
        for (size_t i = a + 1; i < b; ++i) {
            float dist = distanceToSegment(points[i], points[a], points[b]);
            if (dist > worst) {
                worst = dist;
                split = i;
            }
        }
        if (split) {
            keep[split] = 1;
            spans.push_back({a, split});
            spans.push_back({split, b});
        }
    }
    std::vector<Vec2> out;
    for (size_t i = 0; i < points.size(); ++i)
        if (keep[i]) out.push_back(points[i]);
    return out;
}

Vec2 dominantDirection(const std::vector<Vec2>& points) {
    // Principal axis of the length-weighted direction tensor, so that opposite
    // directions reinforce each other instead of cancelling.
    float diff = 0, twiceXy = 0;
    for (size_t i = 0; i + 1 < points.size(); ++i) {
        Vec2 s = points[i + 1] - points[i];
        float len = length(s);
        if (len <= 0) continue;
        diff += (s.x * s.x - s.y * s.y) / len;
        twiceXy += 2 * s.x * s.y / len;
    }
    float angle = 0.5f * std::atan2(twiceXy, diff);
    return {std::cos(angle), std::sin(angle)};
}
