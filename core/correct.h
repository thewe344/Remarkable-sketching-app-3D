#pragma once
#include <optional>
#include <vector>

#include "core/math.h"

struct Figure {
    std::vector<Vec2> points;  // the corners, or for a round figure many points; closed
                               // figures end where they start
    bool round = false;
};

// The exact figure that a hand-drawn line on the screen stands for: a straight line, a
// circle, an ellipse, a rectangle, or another shape with straight sides. Nothing if it
// resembles none of them.
std::optional<Figure> correctLine(const std::vector<Vec2>& drawn);

// The same for a line that nobody asked to correct, so only if it is hardly in doubt. Also
// finds two or three straight lines in a row. Corners stay as drawn, not squared.
std::optional<Figure> recogniseLine(const std::vector<Vec2>& drawn);
