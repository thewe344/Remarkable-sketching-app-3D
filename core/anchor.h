#pragma once
#include <optional>
#include <vector>

#include "core/camera.h"
#include "core/shape.h"
#include "core/stroke.h"

// Whether a face is in front of the point. Ink on a face is not hidden by it.
bool isHidden(const Camera& camera, const std::vector<Face>& faces, Vec3 point);

// The depth (as in Camera::project) of the ink that a pen at this pixel touches, or
// nothing if there is none within a pen's reach. Hidden ink does not count.
//
// A view shows no depth, so several points can lie under the pen. The ends of what is
// seen come first: the ends of a line, and the extremes of a shape seen from its side,
// such as the top of a circle that looks like a line. Failing that, it is the nearest
// ink on the screen. Ties go to the depth closest to `preferred`, or if there is none,
// to the ink in front.
std::optional<float> inkDepth(const Camera& camera, const std::vector<Stroke>& strokes,
                              const std::vector<Face>& faces, Vec2 pixel,
                              std::optional<float> preferred = std::nullopt);

// The same, with the place of that ink on the screen: x, y, depth.
std::optional<Vec3> inkPoint(const Camera& camera, const std::vector<Stroke>& strokes,
                             const std::vector<Face>& faces, Vec2 pixel,
                             std::optional<float> preferred = std::nullopt);

// The stroke that a tap here means: the nearest within reach, or else the front one of the
// closed strokes that go round the pixel.
std::optional<size_t> pickStroke(const Camera& camera, const std::vector<Stroke>& strokes,
                                 const std::vector<Face>& faces, Vec2 pixel);
// The smallest closed stroke around the pixel that no face hides, and its area on screen.
struct Enclosing {
    size_t stroke;
    float area;
};
// The front one of the closed strokes around the pixel, as a face to draw on.
std::optional<Face> enclosingFace(const Camera& camera, const std::vector<Stroke>& strokes,
                                  const std::vector<Face>& faces, Vec2 pixel);
std::optional<Enclosing> enclosingStroke(const Camera& camera, const std::vector<Stroke>& strokes,
                                         const std::vector<Face>& faces, Vec2 pixel);
