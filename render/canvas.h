#pragma once
#include <cstdint>
#include <vector>

#include "core/math.h"

struct Rect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // x1 and y1 are exclusive
    bool empty() const { return x0 >= x1 || y0 >= y1; }
    int width() const { return x1 - x0; }
    int height() const { return y1 - y0; }
};

// 8-bit grey image that only ever holds black (0) and white (255), and remembers
// the bounding box of what was drawn. Integer coordinates are pixel centres.
class Canvas {
public:
    Canvas(int width, int height);

    int width() const { return width_; }
    int height() const { return height_; }
    const uint8_t* row(int y) const { return &pixels_[static_cast<size_t>(y) * width_]; }

    void clear();
    void erase(Rect r);  // r must lie on the canvas
    void square(Vec2 centre, int size);
    // Round-capped line whose radius runs from ra to rb.
    void line(Vec2 a, float ra, Vec2 b, float rb);

    // Returns the area drawn since the last call.
    Rect takeDirty();

private:
    void markDirty(Rect r);

    int width_, height_;
    std::vector<uint8_t> pixels_;
    Rect dirty_;
};
