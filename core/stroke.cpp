#include "core/stroke.h"

#include <algorithm>
#include <utility>

namespace {
constexpr float kMaxStepPx = 3.0f;
// Depth change per unit of on-screen movement above which two samples are taken to
// lie on different sheets. 8 corresponds to a surface seen at about 7 degrees.
constexpr float kMaxDepthSlope = 8.0f;
// A line drawn from an edge may start this far in front of the face beside it.
constexpr float kFaceReachPx = 30.0f;
}  // namespace

void StrokeBuilder::prepare(Brush brush, float size, std::vector<Face> faces) {
    brush_ = brush;
    size_ = size;
    faces_ = std::move(faces);
}

void StrokeBuilder::begin(const Camera& camera, const ExtrudedGuide* guide, Vec2 pixel,
                          float pressure, float sheetDepth) {
    pieces_.clear();
    sheetDepth_ = sheetDepth;
    moved_ = onFace_ = false;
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
    float moved = length(pixel - lastPixel_) / camera.scale();
    float slope = kMaxDepthSlope * moved, reach = slope + kFaceReachPx / camera.scale();

    std::optional<Hit> hit;
    On on = On::Guide;
    if (!sheetOnly_) hit = guide->intersect(ray);
    if (auto face = hitFaces(faces_, ray);
        face && face->distance <= (hit ? hit->distance : sheetDepth_ + reach)) {
        hit = *face;
        on = On::Face;
        sheetDepth_ = face->distance;
        onFace_ = true;
    }
    if (!hit) {
        hit = Hit{ray.origin + ray.dir * sheetDepth_, camera.eye(), sheetDepth_};
        on = On::Sheet;
    }

    // Between the sheet and a face the line may step a little; between the guide and the
    // others it always breaks.
    bool guideEdge = on != on_ && (on == On::Guide || on_ == On::Guide);
    float allowed = on == On::Face || on_ == On::Face ? reach : slope;
    bool connected = !pieces_.empty() && !guideEdge && std::abs(hit->distance - lastDistance_) <= allowed;
    if (!connected) pieces_.push_back({{}, brush_, size_});
    pieces_.back().points.push_back({hit->position, hit->normal, pressure});
    lastDistance_ = hit->distance;
    on_ = on;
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
            Vec3 at = camera.project(p.position);
            p.position = camera.unproject({at.x, at.y}, at.z + start + (end - start) * t);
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
