#pragma once
#include <optional>
#include <vector>

#include "core/camera.h"
#include "core/stroke.h"

// The depth (as in Camera::project) of the ink that a pen at this pixel touches, or
// nothing if there is none within a pen's reach.
//
// A view shows no depth, so several points can lie under the pen. The ends of what is
// seen come first: the ends of a line, and the extremes of a shape seen from its side,
// such as the top of a circle that looks like a line. Failing that, it is the nearest
// ink on the screen. Ties go to the depth closest to `preferred`, or if there is none,
// to the ink in front.
std::optional<float> inkDepth(const Camera& camera, const std::vector<Stroke>& strokes, Vec2 pixel,
                              std::optional<float> preferred = std::nullopt);
