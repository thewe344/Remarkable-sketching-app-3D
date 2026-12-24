#pragma once
#include <optional>
#include <vector>

#include "core/math.h"

struct Hit {
    Vec3 position;
    Vec3 normal;     // unit, facing the ray origin side
    float distance;  // ray parameter; smaller is nearer the camera
};

// A 2D polyline in the (u, v) plane swept along `axis` from -halfDepth to
// +halfDepth. (u, v, axis) are orthonormal, and coordinates are relative to `origin`.
struct ExtrudedGuide {
    std::vector<Vec2> profile;
    Vec3 u, v, axis;
    float halfDepth = 0;
    Vec3 origin;

    Vec3 at(Vec2 p, float depth) const { return origin + u * p.x + v * p.y + axis * depth; }

    // Nearest hit along the ray, or nothing if it misses or runs along the axis
    // (guide edge-on).
    std::optional<Hit> intersect(const Ray& ray) const;
};

// Drops points closer than `tolerance` to the simplified line (Douglas-Peucker).
std::vector<Vec2> simplifyPolyline(const std::vector<Vec2>& points, float tolerance);

// Main direction of the polyline, weighted by segment length.
Vec2 dominantDirection(const std::vector<Vec2>& points);
