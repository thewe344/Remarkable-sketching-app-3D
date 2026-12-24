#include "core/stroke.h"

#include <algorithm>
#include <utility>

namespace {
constexpr float kMaxStepPx = 3.0f;
// Depth change per unit of on-screen movement above which two samples are taken to
// lie on different sheets. 8 corresponds to a surface seen at about 7 degrees.
constexpr float kMaxDepthSlope = 8.0f;
}  // namespace

void StrokeBuilder::begin(const Camera& camera, const ExtrudedGuide& guide, Vec2 pixel,
                          float pressure) {
    pieces_.clear();
    connected_ = moved_ = false;
    lastPixel_ = pixel;
    lastPressure_ = pressure;
    sample(camera, guide, pixel, pressure);
}

void StrokeBuilder::move(const Camera& camera, const ExtrudedGuide& guide, Vec2 pixel,
                         float pressure) {
    Vec2 from = lastPixel_;
    float fromPressure = lastPressure_;
    float dist = length(pixel - from);
    if (dist < 1.0f) return;  // sub-pixel jitter; the next sample measures from the same place
    moved_ = true;
    int steps = static_cast<int>(std::ceil(dist / kMaxStepPx));
    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / steps;
        sample(camera, guide, from + (pixel - from) * t,
               fromPressure + (pressure - fromPressure) * t);
    }
}

void StrokeBuilder::sample(const Camera& camera, const ExtrudedGuide& guide, Vec2 pixel,
                           float pressure) {
    auto hit = guide.intersect(camera.ray(pixel));
    if (hit) {
        if (connected_) {
            float moved = length(pixel - lastPixel_) / camera.scale();
            if (std::abs(hit->distance - lastDistance_) > kMaxDepthSlope * moved)
                connected_ = false;
        }
        if (!connected_) pieces_.emplace_back();
        pieces_.back().points.push_back({hit->position, hit->normal, pressure});
        lastDistance_ = hit->distance;
    }
    connected_ = hit.has_value();
    lastPixel_ = pixel;
    lastPressure_ = pressure;
}

std::vector<Stroke> StrokeBuilder::finish() {
    if (moved_) {
        pieces_.erase(std::remove_if(pieces_.begin(), pieces_.end(),
                                     [](const Stroke& s) { return s.points.size() < 2; }),
                      pieces_.end());
    }
    connected_ = moved_ = false;
    return std::exchange(pieces_, {});
}
