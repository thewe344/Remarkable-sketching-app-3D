#pragma once
#include <optional>
#include <vector>

#include "core/math.h"

// The exact figure that a hand-drawn line on the screen stands for: a straight line, a
// circle, an ellipse, a rectangle, or another shape with straight sides. Nothing if it
// resembles none of them. Closed figures end where they start.
std::optional<std::vector<Vec2>> correctLine(const std::vector<Vec2>& drawn);
