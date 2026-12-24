#include "core/selection.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/anchor.h"

namespace {
using List = std::vector<size_t>;

// Part of a shape's size that its edge ink may be off the edge: outlines are simplified
// and flattened, the ink is not.
constexpr float kEdgeSlack = 0.035f;
constexpr float kMostly = 0.6f;

List merged(const List& a, const List& b) {
    List out;
    std::set_union(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}
List without(const List& a, const List& b) {
    List out;
    std::set_difference(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}

float toSegment(Vec3 p, Vec3 a, Vec3 b) {
    Vec3 d = b - a;
    float len2 = dot(d, d);
    float t = len2 > 0 ? std::clamp(dot(p - a, d) / len2, 0.0f, 1.0f) : 0;
    return length(p - (a + d * t));
}

bool isEdge(const Stroke& stroke, const Shape& shape) {
    size_t n = shape.outline.size(), sides = shape.closed ? n : n - 1;
    Vec3 low = shape.outline[0], high = low;
    for (Vec3 p : shape.outline) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    float slack = kEdgeSlack * length(high - low);
    size_t step = std::max<size_t>(stroke.points.size() / 24, 1);
    for (size_t i = 0; i < stroke.points.size(); i += step) {
        Vec3 p = stroke.points[i].position;
        bool on = false;
        for (size_t k = 0; k < sides && !on; ++k) {
            Vec3 a = shape.outline[k], b = shape.outline[(k + 1) % n];
            on = toSegment(p, a, b) < slack ||
                 (shape.swept() && toSegment(p, a + shape.extrusion, b + shape.extrusion) < slack);
        }
        for (size_t k = 0; k < n && !on && shape.swept(); ++k)
            on = shape.corner(k) && toSegment(p, shape.outline[k], shape.outline[k] + shape.extrusion) < slack;
        if (!on) return false;
    }
    return true;
}

Vec3 rotate(Vec3 v, Vec3 axis, float angle) {
    float c = std::cos(angle), s = std::sin(angle);
    return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1 - c));
}
}  // namespace

bool Selection::hasStroke(size_t i) const { return std::binary_search(strokes.begin(), strokes.end(), i); }
bool Selection::hasShape(size_t i) const { return std::binary_search(shapes.begin(), shapes.end(), i); }
void Selection::add(const Selection& o) {
    strokes = merged(strokes, o.strokes);
    shapes = merged(shapes, o.shapes);
}
void Selection::remove(const Selection& o) {
    strokes = without(strokes, o.strokes);
    shapes = without(shapes, o.shapes);
}
bool Selection::contains(const Selection& o) const {
    return std::includes(strokes.begin(), strokes.end(), o.strokes.begin(), o.strokes.end()) &&
           std::includes(shapes.begin(), shapes.end(), o.shapes.begin(), o.shapes.end());
}

Selection pickThing(const Camera& camera, const std::vector<Stroke>& strokes, const std::vector<Shape>& shapes,
                    Vec2 pixel) {
    Selection out;
    std::vector<Face> faces = facesOf(shapes);
    auto stroke = pickStroke(camera, strokes, faces, pixel);
    std::optional<size_t> shape;
    if (stroke) {
        for (size_t i = 0; i < shapes.size() && !shape; ++i)
            if (isEdge(strokes[*stroke], shapes[i])) shape = i;
        if (!shape) out.strokes = {*stroke};
    } else if (auto hit = hitFaces(faces, camera.ray(pixel))) {
        shape = faces[hit->face].shape;
    }
    if (!shape) return out;
    out.shapes = {*shape};
    for (size_t i = 0; i < strokes.size(); ++i)
        if (isEdge(strokes[i], shapes[*shape])) out.strokes.push_back(i);
    return out;
}

Selection pickInside(const Camera& camera, const std::vector<Stroke>& strokes, const std::vector<Shape>& shapes,
                     const std::vector<Vec2>& loop) {
    Selection out;
    if (loop.size() < 3) return out;
    auto inside = [&](Vec3 p) {
        Vec3 s = camera.project(p);
        return camera.inFront(p) && contains(loop, {s.x, s.y});
    };
    for (size_t i = 0; i < strokes.size(); ++i) {
        size_t in = 0;
        for (const StrokePoint& p : strokes[i].points) in += inside(p.position);
        if (in > kMostly * strokes[i].points.size()) out.strokes.push_back(i);
    }
    for (size_t i = 0; i < shapes.size(); ++i) {
        size_t in = 0;
        for (Vec3 p : shapes[i].outline) in += inside(p) + inside(p + shapes[i].extrusion);
        if (in > kMostly * 2 * shapes[i].outline.size()) out.shapes.push_back(i);
    }
    return out;
}

Vec3 Transform::direction(Vec3 v) const {
    v = v - flip * (2 * dot(v, flip));
    return angle == 0 ? v : rotate(v, axis, angle);
}

Stroke Transform::operator()(Stroke s) const {
    for (StrokePoint& p : s.points) p.position = point(p.position), p.normal = direction(p.normal);
    s.size *= scale;
    return s;
}

Shape Transform::operator()(Shape s) const {
    for (Vec3& p : s.outline) p = point(p);
    s.extrusion = direction(s.extrusion) * scale;
    return s;
}
