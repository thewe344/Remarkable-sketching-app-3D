#include "core/shape.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace {
// Faces closer to edge-on than this (about 1 degree) cannot be hit.
constexpr float kMinFacing = 0.02f;
// Faces this close together count as level, and the later one is on top.
constexpr float kLevel = 1e-3f;
constexpr float kClosedGap = 0.15f;
// Simplifying a circle to this part of its size leaves turns of 30 degrees at most, so
// that sharper ones are real corners.
constexpr float kOutlineTolerance = 0.004f;
const float kCornerCosine = std::cos(radians(40.0f));
constexpr float kFlatness = 0.03f;

float extentOf(const std::vector<Vec3>& points) {
    Vec3 low = points[0], high = points[0];
    for (Vec3 p : points) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    return length(high - low);
}

void simplify(const std::vector<Vec3>& in, size_t a, size_t b, float tolerance, std::vector<char>& keep) {
    std::vector<std::pair<size_t, size_t>> spans{{a, b}};
    while (!spans.empty()) {
        std::tie(a, b) = spans.back();
        spans.pop_back();
        Vec3 d = in[b] - in[a];
        float len2 = dot(d, d), worst = tolerance;
        size_t split = 0;
        for (size_t i = a + 1; i < b; ++i) {
            float t = len2 > 0 ? std::clamp(dot(in[i] - in[a], d) / len2, 0.0f, 1.0f) : 0;
            float off = length(in[i] - (in[a] + d * t));
            if (off > worst) worst = off, split = i;
        }
        if (!split) continue;
        keep[split] = 1;
        spans.push_back({a, split});
        spans.push_back({split, b});
    }
}
}  // namespace

bool Shape::corner(size_t i) const {
    size_t n = outline.size();
    if (!closed && (i == 0 || i + 1 == n)) return true;
    Vec3 in = normalize(outline[i] - outline[(i + n - 1) % n]);
    Vec3 out = normalize(outline[(i + 1) % n] - outline[i]);
    return dot(in, out) < kCornerCosine;
}

void appendFaces(const Shape& s, size_t index, std::vector<Face>& out) {
    if (s.closed) {
        Vec3 normal = outlineNormal(s.outline);
        out.push_back({s.outline, normal, index});
        if (s.swept()) {
            out.push_back(out.back());
            for (Vec3& p : out.back().points) p = p + s.extrusion;
        }
    }
    for (size_t i = 0; i < s.walls(); ++i) {
        Vec3 a = s.outline[i], b = s.outline[(i + 1) % s.outline.size()];
        out.push_back({{a, b, b + s.extrusion, a + s.extrusion}, normalize(cross(b - a, s.extrusion)), index});
    }
}

std::vector<Face> facesOf(const std::vector<Shape>& shapes) {
    std::vector<Face> out;
    for (size_t i = 0; i < shapes.size(); ++i) appendFaces(shapes[i], i, out);
    return out;
}

std::optional<FaceHit> hitFaces(const std::vector<Face>& faces, const Ray& ray) {
    std::optional<FaceHit> best;
    std::vector<Vec2> flat;
    for (size_t i = 0; i < faces.size(); ++i) {
        const Face& face = faces[i];
        float facing = dot(face.normal, ray.dir);
        if (std::abs(facing) < kMinFacing) continue;
        float t = dot(face.normal, face.points[0] - ray.origin) / facing;
        if (best && t > best->distance + kLevel) continue;
        Vec3 p = ray.origin + ray.dir * t;
        // Drop the axis that the face looks along most.
        Vec3 n{std::abs(face.normal.x), std::abs(face.normal.y), std::abs(face.normal.z)};
        auto drop = [&](Vec3 v) {
            return n.x >= n.y && n.x >= n.z ? Vec2{v.y, v.z} : n.y >= n.z ? Vec2{v.x, v.z} : Vec2{v.x, v.y};
        };
        flat.clear();
        for (Vec3 q : face.points) flat.push_back(drop(q));
        if (!contains(flat, drop(p))) continue;
        best = FaceHit{{p, facing > 0 ? -face.normal : face.normal, t}, i};
    }
    return best;
}

bool isClosed(const std::vector<Vec3>& points) {
    return points.size() > 3 && length(points.front() - points.back()) < kClosedGap * extentOf(points);
}

std::optional<std::vector<Vec3>> makeOutline(const std::vector<Vec3>& points, bool closed) {
    if (points.size() < 2) return std::nullopt;
    float extent = extentOf(points);
    if (!(extent > 0)) return std::nullopt;
    std::vector<char> keep(points.size(), 0);
    keep.front() = keep.back() = 1;
    float tolerance = kOutlineTolerance * extent;
    if (closed) {
        // Split at the point farthest from the start, so that both halves have a length.
        size_t far = 0;
        for (size_t i = 0; i < points.size(); ++i)
            if (length(points[i] - points[0]) > length(points[far] - points[0])) far = i;
        keep[far] = 1;
        simplify(points, 0, far, tolerance, keep);
        simplify(points, far, points.size() - 1, tolerance, keep);
    } else {
        simplify(points, 0, points.size() - 1, tolerance, keep);
    }
    std::vector<Vec3> out;
    for (size_t i = 0; i < points.size(); ++i)
        if (keep[i] && (out.empty() || length(points[i] - out.back()) > tolerance)) out.push_back(points[i]);
    if (!closed) {
        if (out.size() < 2) return std::nullopt;
        return out;
    }
    while (out.size() > 3 && length(out.back() - out.front()) < 5 * tolerance) out.pop_back();
    if (out.size() < 3) return std::nullopt;

    Vec3 normal = outlineNormal(out), centre;
    if (length(normal) < 0.5f) return std::nullopt;
    for (Vec3 p : out) centre = centre + p;
    centre = centre * (1.0f / out.size());
    for (Vec3& p : out) {
        float off = dot(p - centre, normal);
        if (std::abs(off) > kFlatness * extent) return std::nullopt;
        p = p - normal * off;
    }
    return out;
}

Vec3 outlineNormal(const std::vector<Vec3>& outline) {
    Vec3 sum;
    for (size_t i = 1; i + 1 < outline.size(); ++i)
        sum = sum + cross(outline[i] - outline[0], outline[i + 1] - outline[0]);
    return normalize(sum);
}

bool contains(const std::vector<Vec2>& polygon, Vec2 p) {
    bool in = false;
    for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        Vec2 a = polygon[i], b = polygon[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}

float area(const std::vector<Vec2>& polygon) {
    float twice = 0;
    for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) twice += cross(polygon[j], polygon[i]);
    return std::abs(twice) / 2;
}
