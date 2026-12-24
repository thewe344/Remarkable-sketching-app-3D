#pragma once
#include <vector>

#include "core/camera.h"
#include "core/shape.h"
#include "core/stroke.h"

// Indices into the document's lists, ascending.
struct Selection {
    std::vector<size_t> strokes, shapes;

    bool empty() const { return strokes.empty() && shapes.empty(); }
    bool hasStroke(size_t i) const;
    bool hasShape(size_t i) const;
    void add(const Selection& other);
    void remove(const Selection& other);
    bool contains(const Selection& other) const;
};

// What a tap means: a line, or a solid or filled area with the ink along its edges.
Selection pickThing(const Camera& camera, const std::vector<Stroke>& strokes, const std::vector<Shape>& shapes,
                    Vec2 pixel);
// What lies mostly inside a loop drawn on the screen.
Selection pickInside(const Camera& camera, const std::vector<Stroke>& strokes, const std::vector<Shape>& shapes,
                     const std::vector<Vec2>& loop);

// Turns, resizes and possibly mirrors about a centre, and then moves.
struct Transform {
    Vec3 centre, move;
    Vec3 axis{0, 0, 1};
    float angle = 0;  // radians
    float scale = 1;
    Vec3 flip;  // unit vector to mirror along, or zero

    Vec3 direction(Vec3 v) const;
    Vec3 point(Vec3 p) const { return centre + direction(p - centre) * scale + move; }
    Stroke operator()(Stroke stroke) const;
    Shape operator()(Shape shape) const;
};
