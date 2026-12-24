#include "core/stroke.h"

#include <algorithm>
#include <utility>

namespace {
constexpr float kMaxStepPx = 3.0f;
// Depth change per unit of on-screen movement above which two samples are taken to
// lie on different sheets. 8 corresponds to a surface seen at about 7 degrees.
constexpr float kMaxDepthSlope = 8.0f;
}  // namespace

void StrokeBuilder::begin(const Camera& camera, const ExtrudedGuide* guide, Vec2 pixel,
                          float pressure, float sheetDepth) {
    pieces_.clear();
    sheetDepth_ = sheetDepth;
    moved_ = false;
    sheetOnly_ = !guide || !guide->intersect(camera.ray(pixel));
    lastPixel_ = pixel;
    lastPressure_ = pressure;
    sample(camera, guide, pixel, pressure);
}

void StrokeBuilder::move(const Camera& camera, const ExtrudedGuide* guide, Vec2 pixel,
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

void StrokeBuilder::sample(const Camera& camera, const ExtrudedGuide* guide, Vec2 pixel,
                           float pressure) {
    Ray ray = camera.ray(pixel);
    std::optional<Hit> hit;
    if (!sheetOnly_) hit = guide->intersect(ray);
    bool onSheet = !hit;
    if (onSheet) hit = Hit{ray.origin + ray.dir * sheetDepth_, camera.eye(), sheetDepth_};

    float moved = length(pixel - lastPixel_) / camera.scale();
    bool connected = !pieces_.empty() && onSheet == onSheet_ &&
                     std::abs(hit->distance - lastDistance_) <= kMaxDepthSlope * moved;
    if (!connected) pieces_.emplace_back();
    pieces_.back().points.push_back({hit->position, hit->normal, pressure});
    lastDistance_ = hit->distance;
    onSheet_ = onSheet;
    lastPixel_ = pixel;
    lastPressure_ = pressure;
}

void StrokeBuilder::shiftDepth(const Camera& camera, float start, float end) {
    for (Stroke& stroke : pieces_) {
        float total = 0;
        for (size_t i = 1; i < stroke.points.size(); ++i)
            total += length(stroke.points[i].position - stroke.points[i - 1].position);
        float along = 0;
        Vec3 previous = stroke.points[0].position;
        for (StrokePoint& p : stroke.points) {
            along += length(p.position - previous);
            previous = p.position;
            float t = total > 0 ? along / total : 0;
            p.position = p.position + camera.forward() * (start + (end - start) * t);
        }
    }
}

std::vector<Stroke> StrokeBuilder::finish() {
    if (moved_) {
        pieces_.erase(std::remove_if(pieces_.begin(), pieces_.end(),
                                     [](const Stroke& s) { return s.points.size() < 2; }),
                      pieces_.end());
    }
    moved_ = false;
    return std::exchange(pieces_, {});
}
