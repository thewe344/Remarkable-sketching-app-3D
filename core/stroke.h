#pragma once
#include <vector>

#include "core/camera.h"
#include "core/guide.h"

struct StrokePoint {
    Vec3 position;
    Vec3 normal;
    float pressure = 0;  // 0..1
};

struct Stroke {
    std::vector<StrokePoint> points;
};

// Turns pen samples into strokes on a guide. The camera and guide must stay
// unchanged between begin() and finish().
//
// Pen moves are subdivided to a few pixels so that a stroke follows a curved
// guide, and so that a break is found where it occurs however fast the pen moved.
class StrokeBuilder {
public:
    void begin(const Camera& camera, const ExtrudedGuide& guide, Vec2 pixel, float pressure);
    void move(const Camera& camera, const ExtrudedGuide& guide, Vec2 pixel, float pressure);

    // Pieces so far. Every piece has at least one point.
    const std::vector<Stroke>& pieces() const { return pieces_; }

    // Takes the result. One-point pieces are kept only when the whole input was a
    // tap; otherwise they are debris from a break.
    std::vector<Stroke> finish();

private:
    void sample(const Camera& camera, const ExtrudedGuide& guide, Vec2 pixel, float pressure);

    std::vector<Stroke> pieces_;
    Vec2 lastPixel_;
    float lastPressure_ = 0;
    float lastDistance_ = 0;
    bool connected_ = false;  // the previous sample hit the guide
    bool moved_ = false;
};
