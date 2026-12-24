#include "render/scene_renderer.h"

#include <algorithm>
#include <cmath>

#include "core/eraser.h"
#include "render/brush.h"

namespace {
constexpr int kGridCells = 24;     // along the guide's depth
constexpr int kEdgeDotsPerCell = 4;
constexpr int kDotSize = 2;
constexpr float kDraftStepPx = 8;

constexpr float kContourRadius = 1.4f;
constexpr float kFar = 1e9f;
// Ink is drawn this much nearer than it is, so that ink on a face is not lost in it.
constexpr float kInkLiftPx = 4;
// The depth cue takes full effect over at least this depth.
constexpr float kMinCueRangePx = 250;
// Solid lines only get thinner: speckled, a thin line looks dirty rather than far away.
constexpr float kFarWidth = 0.4f, kFarDensity = 0.5f;

// From above, in front and a little to the left, and fixed to the sketch.
const Vec3 kLight = normalize({-0.35f, 0.6f, 0.8f});

float shade(const Session& session, const Face& face) {
    float tone = kTones[session.document().shapes()[face.shape].tone];
    if (!session.light()) return tone;
    Vec3 n = dot(face.normal, session.camera().eye()) < 0 ? -face.normal : face.normal;
    float shadow = std::min((0.75f - std::max(dot(n, kLight), 0.0f)) * 0.6f, 0.5f);
    return 1 - (1 - tone) * (1 - std::max(shadow, 0.0f));
}

// How far a depth is from the front of the sketch to its back, 0 to 1.
float distanceCue(const Session& session, float depth) {
    if (!session.depthCue()) return 0;
    float range = std::max(session.farDepth() - session.nearDepth(), kMinCueRangePx / session.camera().scale());
    return std::clamp((depth - session.nearDepth()) / range, 0.0f, 1.0f);
}

Vec2 toScreen(const Camera& camera, Vec3 p) {
    Vec3 s = camera.project(p);
    return {s.x, s.y};
}
}  // namespace

void SceneRenderer::update(const Session& session, Canvas& canvas, bool draft) {
    if (session.revision() != revision_ || draft != draft_) {
        revision_ = session.revision();
        draft_ = draft;
        stroke_ = point_ = guidePoint_ = eraserPoint_ = mark_ = 0;
        canvas.clear();
        if (draft || session.document().shapes().empty()) depth_.clear();
        else drawShapes(session, canvas);
        if (session.mirror()) drawMirror(session, canvas);
        if (session.guideVisible() && session.document().guide()) drawGuide(session, canvas);
        if (draft) drawDraft(session, canvas);
    }
    if (draft) return;
    drawNewStrokes(session, canvas);
    drawNewGuideLine(session, canvas);
    drawEraser(session, canvas);
    drawSnapMarks(session, canvas);
}

void SceneRenderer::drawDraft(const Session& session, Canvas& canvas) {
    const Camera& camera = session.camera();
    for (const Stroke& stroke : session.document().strokes()) {
        const auto& pts = stroke.points;
        Vec2 prev = toScreen(camera, pts[0].position);
        if (pts.size() == 1) canvas.square(prev, kDotSize);
        for (size_t i = 1; i < pts.size(); ++i) {
            Vec2 next = toScreen(camera, pts[i].position);
            if (i + 1 < pts.size() && std::abs(next.x - prev.x) + std::abs(next.y - prev.y) < kDraftStepPx)
                continue;
            canvas.thinLine(prev, next);
            prev = next;
        }
    }
    for (const Shape& shape : session.document().shapes()) drawContours(session, canvas, shape, false);
    if (const auto& pull = session.livePull()) {
        drawContours(session, canvas, *pull, true);
        size_t n = pull->outline.size();
        for (size_t i = 0; i + (pull->closed ? 0 : 1) < n; ++i)
            canvas.thinLine(toScreen(camera, pull->outline[i] + pull->extrusion),
                            toScreen(camera, pull->outline[(i + 1) % n] + pull->extrusion));
    }
}

// The lines along which a swept surface turns away from the viewer; `corners` adds those
// that are otherwise ink.
void SceneRenderer::drawContours(const Session& session, Canvas& canvas, const Shape& shape, bool corners) {
    const Camera& camera = session.camera();
    size_t n = shape.outline.size(), walls = shape.walls();
    auto facing = [&](size_t wall) {
        Vec3 side = shape.outline[(wall + 1) % n] - shape.outline[wall];
        return dot(cross(side, shape.extrusion), camera.eye()) > 0;
    };
    for (size_t i = 0; i < n && walls > 0; ++i) {
        bool corner = shape.corner(i);
        if (corner ? !corners : facing((i + n - 1) % n) == facing(i)) continue;
        Vec3 a = camera.project(shape.outline[i]), b = camera.project(shape.outline[i] + shape.extrusion);
        if (draft_) {
            canvas.thinLine({a.x, a.y}, {b.x, b.y});
            continue;
        }
        float cueA = distanceCue(session, a.z), cueB = distanceCue(session, b.z);
        float lift = (kInkLiftPx + 2 * kContourRadius) / camera.scale();
        canvas.line({a.x, a.y}, kContourRadius * (1 - (1 - kFarWidth) * cueA), {b.x, b.y},
                    kContourRadius * (1 - (1 - kFarWidth) * cueB),
                    {1, 1, false, false, depth_.empty() ? nullptr : depth_.data(), a.z - lift, b.z - lift});
    }
}

void SceneRenderer::drawShapes(const Session& session, Canvas& canvas) {
    const Camera& camera = session.camera();
    depth_.assign(static_cast<size_t>(canvas.width()) * canvas.height(), kFar);
    std::vector<Vec2> outline;
    for (const Face& face : facesOf(session.document().shapes())) {
        // Depth over the screen, from the plane's equation.
        float nx = dot(face.normal, camera.right()), ny = dot(face.normal, camera.up());
        float nz = dot(face.normal, camera.forward());
        if (std::abs(nz) < 0.01f) continue;  // edge-on
        Vec3 first = camera.project(face.points[0]);
        DepthPlane plane{0, -nx / nz / camera.scale(), ny / nz / camera.scale()};
        plane.at = first.z - plane.dx * first.x - plane.dy * first.y;
        outline.clear();
        for (Vec3 p : face.points) outline.push_back(toScreen(camera, p));
        canvas.polygon(outline, shade(session, face), plane, 0.75f / camera.scale(), depth_);
    }
    for (const Shape& shape : session.document().shapes()) drawContours(session, canvas, shape, false);
}

// The outline of the plane x = 0, in dots.
void SceneRenderer::drawMirror(const Session& session, Canvas& canvas) {
    constexpr float kHalf = 1.1f;
    constexpr int kDots = 60;
    for (int i = -kDots; i <= kDots; ++i) {
        float t = kHalf * i / kDots;
        for (Vec3 p : {Vec3{0, t, -kHalf}, Vec3{0, t, kHalf}, Vec3{0, -kHalf, t}, Vec3{0, kHalf, t}})
            canvas.square(toScreen(session.camera(), p), kDotSize + 1);
    }
}

void SceneRenderer::drawEraser(const Session& session, Canvas& canvas) {
    const auto& path = session.eraserPath();
    Ink white;
    white.white = true;
    for (; eraserPoint_ < path.size(); ++eraserPoint_)
        canvas.line(path[eraserPoint_ ? eraserPoint_ - 1 : 0], kEraserRadiusPx, path[eraserPoint_],
                    kEraserRadiusPx, white);
}

void SceneRenderer::drawSnapMarks(const Session& session, Canvas& canvas) {
    constexpr float kSize = 11;
    for (const auto& marks = session.snapMarks(); mark_ < marks.size(); ++mark_) {
        Vec2 c = toScreen(session.camera(), marks[mark_]);
        Vec2 corners[] = {{c.x - kSize, c.y - kSize}, {c.x + kSize, c.y - kSize}, {c.x + kSize, c.y + kSize},
                          {c.x - kSize, c.y + kSize}};
        for (int i = 0; i < 4; ++i) canvas.line(corners[i], 1.5f, corners[(i + 1) % 4], 1.5f);
    }
}

void SceneRenderer::drawNewStrokes(const Session& session, Canvas& canvas) {
    const auto& done = session.document().strokes();
    const auto& live = session.liveStrokes();
    const Camera& camera = session.camera();
    size_t total = done.size() + live.size();
    while (stroke_ < total) {
        const Stroke& stroke = stroke_ < done.size() ? done[stroke_] : live[stroke_ - done.size()];
        const auto& pts = stroke.points;
        float size = stroke.size * camera.scale();
        struct Place {
            Vec2 at;
            float depth;
            Mark mark;
        };
        auto place = [&](const StrokePoint& p) {
            Vec3 s = camera.project(p.position);
            Mark mark = markOf(stroke.brush, p.pressure, size);
            float cue = distanceCue(session, s.z);
            mark.radius *= 1 - (1 - kFarWidth) * cue;
            if (mark.grain || mark.density < 1) mark.density *= 1 - (1 - kFarDensity) * cue;
            return Place{{s.x, s.y}, s.z - (kInkLiftPx + 2 * mark.radius) / camera.scale(), mark};
        };
        auto draw = [&](const Place& a, const Place& b) {
            canvas.line(a.at, a.mark.radius, b.at, b.mark.radius,
                        {a.mark.density, b.mark.density, a.mark.grain || b.mark.grain, false,
                         depth_.empty() ? nullptr : depth_.data(), a.depth, b.depth});
        };
        Place previous = place(pts[point_ ? point_ - 1 : 0]);
        if (point_ == 0) {
            draw(previous, previous);
            point_ = 1;
        }
        for (; point_ < pts.size(); ++point_) {
            Place next = place(pts[point_]);
            draw(previous, next);
            previous = next;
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
            if (index % kEdgeDotsPerCell == 0 && !draft_)
                for (int k = 1; k < kGridCells; ++k) dot(p, -g.halfDepth + k * cell);
        }
        travelled += len;
    }
    for (Vec2 end : {g.profile.front(), g.profile.back()})
        for (int k = 0; k <= kGridCells * kEdgeDotsPerCell; ++k) dot(end, -g.halfDepth + k * fine);
}
