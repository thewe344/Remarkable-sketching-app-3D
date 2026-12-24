#include "app/view_cube.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kHalf = 0.2f;  // of the area's size: half the cube's side
constexpr float kArrow = 0.19f;  // depth of the strip along each side that the arrow takes
// This far from the middle of a face, a tap means its edge.
constexpr float kEdge = 0.6f;

struct Side {
    const char* name;
    Vec3 normal, right, down;
};
const Side kSides[] = {
    {"Front", {0, 0, 1}, {1, 0, 0}, {0, -1, 0}},  {"Back", {0, 0, -1}, {-1, 0, 0}, {0, -1, 0}},
    {"Right", {1, 0, 0}, {0, 0, -1}, {0, -1, 0}}, {"Left", {-1, 0, 0}, {0, 0, 1}, {0, -1, 0}},
    {"Top", {0, 1, 0}, {1, 0, 0}, {0, 0, 1}},     {"Bottom", {0, -1, 0}, {1, 0, 0}, {0, 0, -1}},
};
}  // namespace

// The view's angles, looking at a cube from -1 to 1 in the middle of the area.
Camera ViewCube::camera(const Camera& view) const {
    Camera c(area_.width(), area_.height());
    c.setAngles(view.yaw(), view.pitch());
    c.setScale(kHalf * area_.width());
    return c;
}

void ViewCube::draw(const Camera& view, Canvas& canvas) const {
    canvas.fill(area_, false);
    Camera c = camera(view);
    Vec2 origin{static_cast<float>(area_.x0), static_cast<float>(area_.y0)};
    auto at = [&](Vec3 p) {
        Vec3 s = c.project(p);
        return origin + Vec2{s.x, s.y};
    };
    for (const Side& side : kSides) {
        float facing = dot(side.normal, c.eye());
        if (facing < 0.02f) continue;
        Vec2 corners[4];
        const float x[] = {-1, 1, 1, -1}, y[] = {-1, -1, 1, 1};
        for (int i = 0; i < 4; ++i) corners[i] = at(side.normal + side.right * x[i] + side.down * y[i]);
        for (int i = 0; i < 4; ++i) canvas.line(corners[i], 1.5f, corners[(i + 1) % 4], 1.5f);
        if (facing < 0.3f) continue;
        constexpr float kPixel = 0.0088f;  // of the title font, in halves of the side
        Vec2 middle = at(side.normal);
        Vec2 right = (at(side.normal + side.right) - middle) * kPixel, down = (at(side.normal + side.down) - middle) * kPixel;
        canvas.slantedText(middle - right * (textWidth(side.name, Font::Title) / 2.0f) - down * (textHeight(Font::Title) / 2.0f),
                           right, down, side.name);
    }

    float size = static_cast<float>(area_.width()), depth = kArrow * size;
    Vec2 centre = origin + Vec2{size / 2, size / 2};
    for (Vec2 out : {Vec2{1, 0}, Vec2{-1, 0}, Vec2{0, 1}, Vec2{0, -1}}) {
        Vec2 across{-out.y, out.x}, base = centre + out * (size / 2 - depth * 0.7f);
        for (int i = 0; i <= 24; ++i) {
            float t = i / 24.0f;
            Vec2 p = base + out * (t * depth * 0.6f);
            float half = (1 - t) * depth * 0.6f;
            canvas.line(p - across * half, 1, p + across * half, 1);
        }
    }
}

ViewCube::Press ViewCube::press(const Camera& view, Vec2 p) const {
    Press out;
    Camera c = camera(view);
    Vec2 local = p - Vec2{static_cast<float>(area_.x0), static_cast<float>(area_.y0)};
    Vec2 middle{area_.width() / 2.0f, area_.height() / 2.0f}, off = local - middle;
    // Beside the cube but nearer to it than to the arrows, the nearest place on it counts.
    bool near = std::max(std::abs(off.x), std::abs(off.y)) < (0.5f - 0.8f * kArrow) * area_.width();
    for (float shrink = 1; near && shrink > 0.3f; shrink -= 0.05f) {
        Ray ray = c.ray(middle + off * shrink);
        for (const Side& side : kSides) {
            float facing = dot(side.normal, ray.dir);
            if (facing > -0.02f) continue;
            Vec3 hit = ray.origin + ray.dir * ((1 - dot(side.normal, ray.origin)) / facing);
            float x = dot(hit, side.right), y = dot(hit, side.down);
            if (std::abs(x) > 1 || std::abs(y) > 1) continue;
            Vec3 eye = side.normal;
            if (std::abs(x) > kEdge) eye = eye + side.right * (x > 0 ? 1.0f : -1.0f);
            if (std::abs(y) > kEdge) eye = eye + side.down * (y > 0 ? 1.0f : -1.0f);
            out.eye = eye;
            return out;
        }
    }
    if (std::abs(off.x) > std::abs(off.y)) out.x = off.x > 0 ? 1 : -1;
    else out.y = off.y < 0 ? 1 : -1;
    return out;
}
