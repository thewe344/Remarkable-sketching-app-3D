#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/math.h"

struct Rect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // x1 and y1 are exclusive
    bool empty() const { return x0 >= x1 || y0 >= y1; }
    int width() const { return x1 - x0; }
    int height() const { return y1 - y0; }
};

// Size of Canvas::text(): each character cell is 6x7 dots of `scale` pixels. Capital
// letters, digits and a little punctuation; anything else is a space.
inline int textWidth(const char* s, int scale) {
    return static_cast<int>(std::strlen(s)) * 6 * scale - scale;
}
inline int textHeight(int scale) { return 7 * scale; }

// How line() marks the pixels it covers. Greys are patterns of black pixels fixed to the
// screen, so overlapping parts of a line do not get darker.
struct Ink {
    float densityA = 1, densityB = 1;  // part of the pixels that turn black, at each end
    bool grain = false;                // like paper, instead of an even pattern
    bool white = false;                // paints white, whatever the density
    // If set, a buffer as large as the canvas: pixels where it holds less than the line's
    // depth are left alone.
    const float* depth = nullptr;
    float depthA = 0, depthB = 0;
};

// A plane in screen space: the depth at pixel (0, 0) and its change per pixel.
struct DepthPlane {
    float at = 0, dx = 0, dy = 0;
};

// 8-bit grey image that only ever holds black (0) and white (255), and remembers
// the bounding box of what was drawn. Integer coordinates are pixel centres.
class Canvas {
public:
    Canvas(int width, int height);

    int width() const { return width_; }
    int height() const { return height_; }
    const uint8_t* row(int y) const { return &pixels_[static_cast<size_t>(y) * width_]; }

    // Whitens what was drawn since the last clear().
    void clear();
    void fill(Rect r, bool black);
    void copy(const Canvas& from, int x, int y);
    void text(int x, int y, const char* s, int scale, bool black);
    // The same letters on a slanted surface: `right` and `down` are one dot's steps.
    void slantedText(Vec2 topLeft, Vec2 right, Vec2 down, const char* s);
    // Drawn since takeDirty().
    Rect dirty() const { return dirty_; }
    void square(Vec2 centre, int size);
    // Round-capped line whose radius runs from ra to rb.
    void line(Vec2 a, float ra, Vec2 b, float rb, const Ink& ink = {});
    // Paints the inside of a polygon with a grey, black pixels and white, where it is in
    // front of the depth buffer (or level, within `slack`), and enters it there.
    void polygon(const std::vector<Vec2>& points, float grey, DepthPlane plane, float slack,
                 std::vector<float>& depth);
    // One pixel wide, for speed.
    void thinLine(Vec2 a, Vec2 b);

    // Returns the area drawn since the last call.
    Rect takeDirty();

private:
    void markDirty(Rect r);

    int width_, height_;
    std::vector<uint8_t> pixels_;
    Rect dirty_;
    Rect content_;  // drawn since the last clear()
};
