#pragma once
#include <optional>
#include <vector>

#include "core/camera.h"
#include "core/stroke.h"

constexpr float kSnapReachPx = 36;

// The places of a stroke that others attach to: its ends and corners, or for a round
// closed one, the four points farthest along the axes of its plane.
std::vector<Vec3> snapPoints(const Stroke& stroke);

// What a pen line can attach to, and where it lies if it attaches to nothing.
struct SnapScene {
    const Camera& camera;
    const std::vector<Stroke>& strokes;
    const std::vector<Face>& faces;    // hide what is behind them
    const std::vector<Vec3>& points;   // snapPoints() of all strokes
    Vec3 start;                        // where the pen touched down
    std::optional<Vec3> plane;         // normal of the surface it touched down on
    float grid = 0;                    // corners that attach to nothing go to multiples of this
};

// Lays straight lines, given by their corners on the screen, into space. Corners go to
// existing corners and lines under them; sides that run along one of the three axes on
// the screen do so in space; and four sides along two axes make an exact rectangle. A
// closed figure ends at its first corner. When near and far things coincide on the
// screen, those that fit most of the corners win, and then the near ones.
std::vector<Vec3> snapCorners(const SnapScene& scene, const std::vector<Vec2>& corners);
