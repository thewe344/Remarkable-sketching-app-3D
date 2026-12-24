#pragma once
#include <optional>
#include <vector>

#include "core/camera.h"
#include "core/guide.h"

// An opaque surface: an outline, swept along `extrusion` if that is not zero.
//   closed, not swept: a flat area     closed, swept: a solid with both ends
//   open, swept: a curved wall
// The ink along its edges is separate: ordinary strokes.
struct Shape {
    std::vector<Vec3> outline;  // flat if closed; the last point does not repeat the first
    Vec3 extrusion;
    bool closed = false;
    int tone = 0;  // index into kTones

    bool swept() const { return dot(extrusion, extrusion) > 0; }
    size_t walls() const { return !swept() ? 0 : closed ? outline.size() : outline.size() - 1; }
    // Whether the outline turns sharply at this point, which makes an edge of the solid.
    bool corner(size_t i) const;
};

// One flat polygon of a shape.
struct Face {
    std::vector<Vec3> points;
    Vec3 normal;
    size_t shape;
};
void appendFaces(const Shape& shape, size_t index, std::vector<Face>& out);
std::vector<Face> facesOf(const std::vector<Shape>& shapes);

struct FaceHit : Hit {
    size_t face;
};
// The nearest face under the ray. Faces seen almost edge-on do not count.
std::optional<FaceHit> hitFaces(const std::vector<Face>& faces, const Ray& ray);

// Whether a line of points returns to its start, as a hand-drawn closed shape does.
bool isClosed(const std::vector<Vec3>& points);
// An outline with few points, flattened if closed. Nothing if it is too small, or closed
// but far from flat.
std::optional<std::vector<Vec3>> makeOutline(const std::vector<Vec3>& points, bool closed);
// Unit normal of a closed outline.
Vec3 outlineNormal(const std::vector<Vec3>& outline);

// Even-odd test, and area, of a polygon on the screen.
bool contains(const std::vector<Vec2>& polygon, Vec2 p);
float area(const std::vector<Vec2>& polygon);
