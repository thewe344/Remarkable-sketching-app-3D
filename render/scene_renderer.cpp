#include "render/scene_renderer.h"

#include <algorithm>

namespace {
constexpr float kMinStrokeRadius = 0.8f, kMaxStrokeRadius = 4.0f;
constexpr int kGridCells = 24;     // along the guide's depth
constexpr int kEdgeDotsPerCell = 4;
constexpr int kDotSize = 2;

float radius(float pressure) {
    return kMinStrokeRadius +
           (kMaxStrokeRadius - kMinStrokeRadius) * std::clamp(pressure, 0.0f, 1.0f);
}

Vec2 toScreen(const Camera& camera, Vec3 p) {
    Vec3 s = camera.project(p);
    return {s.x, s.y};
}
}  // namespace

bool SceneRenderer::update(const Session& session, Canvas& canvas) {
    bool full = session.revision() != revision_;
    if (full) {
        revision_ = session.revision();
        stroke_ = point_ = guidePoint_ = 0;
        canvas.clear();
        if (session.guideVisible() && session.document().guide()) drawGuide(session, canvas);
    }
    drawNewStrokes(session, canvas);
    drawNewGuideLine(session, canvas);
    return full;
}

void SceneRenderer::drawNewStrokes(const Session& session, Canvas& canvas) {
    const auto& done = session.document().strokes();
    const auto& live = session.liveStrokes();
    const Camera& camera = session.camera();
    size_t total = done.size() + live.size();
    while (stroke_ < total) {
        const auto& pts =
            (stroke_ < done.size() ? done[stroke_] : live[stroke_ - done.size()]).points;
        size_t i = point_ ? point_ - 1 : 0;
        Vec2 prev = toScreen(camera, pts[i].position);
        float prevRadius = radius(pts[i].pressure);
        if (point_ == 0) {
            canvas.line(prev, prevRadius, prev, prevRadius);
            point_ = 1;
        }
        for (; point_ < pts.size(); ++point_) {
            Vec2 next = toScreen(camera, pts[point_].position);
            float nextRadius = radius(pts[point_].pressure);
            canvas.line(prev, prevRadius, next, nextRadius);
            prev = next;
            prevRadius = nextRadius;
        }
        if (stroke_ + 1 == total) break;  // the last one may still grow
        ++stroke_;
        point_ = 0;
    }
}

void SceneRenderer::drawNewGuideLine(const Session& session, Canvas& canvas) {
    const auto& line = session.liveGuideLine();
    for (guidePoint_ = std::max<size_t>(guidePoint_, 1); guidePoint_ < line.size(); ++guidePoint_)
        canvas.line(line[guidePoint_ - 1], 0, line[guidePoint_], 0);
}

void SceneRenderer::drawGuide(const Session& session, Canvas& canvas) {
    const ExtrudedGuide& g = *session.document().guide();
    const Camera& camera = session.camera();
    auto dot = [&](Vec2 p, float depth) {
        canvas.square(toScreen(camera, g.at(p, depth)), kDotSize);
    };
    float cell = 2 * g.halfDepth / kGridCells;
    float fine = cell / kEdgeDotsPerCell;

    // Walk the profile in equal steps of arc length.
    float next = 0, travelled = 0;
    int index = 0;
    for (size_t i = 0; i + 1 < g.profile.size(); ++i) {
        Vec2 a = g.profile[i], d = g.profile[i + 1] - a;
        float len = length(d);
        for (; next <= travelled + len; next += fine, ++index) {
            Vec2 p = a + d * (len > 0 ? (next - travelled) / len : 0.0f);
            dot(p, -g.halfDepth);
            dot(p, g.halfDepth);
            if (index % kEdgeDotsPerCell == 0)
                for (int k = 1; k < kGridCells; ++k) dot(p, -g.halfDepth + k * cell);
        }
        travelled += len;
    }
    for (Vec2 end : {g.profile.front(), g.profile.back()})
        for (int k = 0; k <= kGridCells * kEdgeDotsPerCell; ++k) dot(end, -g.halfDepth + k * fine);
}
