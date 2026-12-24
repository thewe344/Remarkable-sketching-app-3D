#pragma once
#include <optional>

#include "core/camera.h"
#include "render/canvas.h"

// The cube in the corner of the drawing that shows which way the view looks, with an
// arrow on each side. A tap on a face, an edge or a corner of it looks from there; an
// arrow turns to the next side.
class ViewCube {
public:
    explicit ViewCube(Rect area) : area_(area) {}

    const Rect& area() const { return area_; }
    bool contains(Vec2 p) const { return p.x >= area_.x0 && p.x < area_.x1 && p.y >= area_.y0 && p.y < area_.y1; }
    void draw(const Camera& view, Canvas& canvas) const;

    struct Press {
        int x = 0, y = 0;         // arrow: right and up are positive
        std::optional<Vec3> eye;  // or the direction to look from
    };
    Press press(const Camera& view, Vec2 p) const;

private:
    Camera camera(const Camera& view) const;
    Rect area_;
};
