#include "render/scene_renderer.h"

#include <algorithm>
#include <cmath>

#include "render/brush.h"
#include "render/icon.h"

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
    if (!session.look().light) return tone;
    Vec3 n = dot(face.normal, session.camera().towardsViewer(face.points[0])) < 0 ? -face.normal : face.normal;
    float shadow = std::min((0.75f - std::max(dot(n, kLight), 0.0f)) * 0.6f, 0.5f);
    return 1 - (1 - tone) * (1 - std::max(shadow, 0.0f));
}

// How far a depth is from the front of the sketch to its back, 0 to 1.
float distanceCue(const Session& session, float depth) {
    if (!session.look().depthCue) return 0;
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
        stroke_ = point_ = guidePoint_ = eraserPoint_ = mark_ = lasso_ = 0;
        canvas.clear();
        if (draft || session.document().shapes().empty()) depth_.clear();
        else drawShapes(session, canvas);
        if (session.look().grid) drawGrid(session, canvas);
        if (session.mirror()) drawMirror(session, canvas);
        if (session.guideVisible() && session.document().guide()) drawGuide(session, canvas);
        if (draft) drawDraft(session, canvas);
        drawSelection(session, canvas);
    }
    if (draft) return;
    drawNewStrokes(session, canvas);
    drawNewGuideLine(session, canvas);
    drawEraser(session, canvas);
    drawSnapMarks(session, canvas);
    for (const auto& lasso = session.lasso(); lasso_ < lasso.size(); ++lasso_)
        canvas.line(lasso[lasso_ ? lasso_ - 1 : 0], 1, lasso[lasso_], 1, {0.5f, 0.5f});
}

void SceneRenderer::drawDraft(const Session& session, Canvas& canvas) {
    const Camera& camera = session.camera();
    const auto& change = session.liveTransform();
    for (size_t n = 0; n < session.document().strokes().size(); ++n) {
        const auto& pts = session.document().strokes()[n].points;
        bool changing = change && session.selection().hasStroke(n);
        auto placed = [&](size_t i) { return changing ? change->point(pts[i].position) : pts[i].position; };
        Vec2 prev = toScreen(camera, placed(0));
        bool shown = camera.inFront(placed(0));
        if (pts.size() == 1 && shown) canvas.square(prev, kDotSize);
        for (size_t i = 1; i < pts.size(); ++i) {
            Vec3 p = placed(i);
            Vec2 next = toScreen(camera, p);
            bool visible = camera.inFront(p);
            if (i + 1 < pts.size() && visible == shown &&
                std::abs(next.x - prev.x) + std::abs(next.y - prev.y) < kDraftStepPx)
                continue;
            if (visible && shown) canvas.thinLine(prev, next);
            prev = next;
            shown = visible;
        }
    }
    for (size_t n = 0; n < session.document().shapes().size(); ++n) {
        const Shape& shape = session.document().shapes()[n];
        drawContours(session, canvas, change && session.selection().hasShape(n) ? (*change)(shape) : shape, false);
    }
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
        return dot(cross(side, shape.extrusion), camera.towardsViewer(shape.outline[wall])) > 0;
    };
    for (size_t i = 0; i < n && walls > 0; ++i) {
        bool corner = shape.corner(i);
        if (corner ? !corners : facing((i + n - 1) % n) == facing(i)) continue;
        if (!camera.inFront(shape.outline[i]) || !camera.inFront(shape.outline[i] + shape.extrusion)) continue;
        Vec3 a = camera.project(shape.outline[i]), b = camera.project(shape.outline[i] + shape.extrusion);
        if (draft_) {
            canvas.thinLine({a.x, a.y}, {b.x, b.y});
            continue;
        }
        float cueA = distanceCue(session, a.z), cueB = distanceCue(session, b.z);
        float lift = (kInkLiftPx + 2 * kContourRadius) / camera.scale();
        canvas.line({a.x, a.y}, kContourRadius * (1 - (1 - kFarWidth) * cueA), {b.x, b.y},
                    kContourRadius * (1 - (1 - kFarWidth) * cueB),
                    {1, 1, false, false, depth_.empty() ? nullptr : depth_.data(), camera.bufferDepth(a.z) - lift, camera.bufferDepth(b.z) - lift});
    }
}

void SceneRenderer::drawShapes(const Session& session, Canvas& canvas) {
    const Camera& camera = session.camera();
    depth_.assign(static_cast<size_t>(canvas.width()) * canvas.height(), kFar);
    std::vector<Vec2> outline;
    for (const Face& face : facesOf(session.document().shapes())) {
        DepthPlane plane;
        if (!camera.bufferPlane(face.normal, face.points[0], plane.at, plane.dx, plane.dy)) continue;  // edge-on
        outline.clear();
        // Cut off what is not in front of the viewer.
        for (size_t i = 0; i < face.points.size(); ++i) {
            Vec3 a = face.points[i], b = face.points[(i + 1) % face.points.size()];
            bool in = camera.inFront(a);
            if (in) outline.push_back(toScreen(camera, a));
            if (in == camera.inFront(b)) continue;
            Vec3 inside = in ? a : b, outside = in ? b : a;
            for (int k = 0; k < 16; ++k) {
                Vec3 middle = (inside + outside) * 0.5f;
                (camera.inFront(middle) ? inside : outside) = middle;
            }
            outline.push_back(toScreen(camera, inside));
        }
        if (outline.size() < 3) continue;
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
            if (session.camera().inFront(p)) canvas.square(toScreen(session.camera(), p), kDotSize + 1);
    }
}

// Dots, or crosses at every fifth place, where no face is in front.
void SceneRenderer::drawGrid(const Session& session, Canvas& canvas) {
    auto grid = session.grid();
    if (!grid) return;
    const Camera& camera = session.camera();
    constexpr int kHalf = Session::Grid::kHalf;
    for (int y = -kHalf; y <= kHalf; ++y)
        for (int x = -kHalf; x <= kHalf; ++x) {
            bool major = x % 5 == 0 && y % 5 == 0;
            if (draft_ && !major && !(std::abs(x) == kHalf || std::abs(y) == kHalf)) continue;
            Vec3 p = grid->centre + grid->right * (x * grid->step) + grid->down * (y * grid->step);
            if (!camera.inFront(p)) continue;
            Vec3 s = camera.project(p);
            if (!(s.x > 6 && s.y > 6 && s.x < canvas.width() - 7 && s.y < canvas.height() - 7)) continue;
            int px = static_cast<int>(s.x + 0.5f), py = static_cast<int>(s.y + 0.5f);
            if (!depth_.empty() && camera.bufferDepth(s.z) > depth_[static_cast<size_t>(py) * canvas.width() + px]) continue;
            canvas.square({s.x, s.y}, kDotSize);
            if (!major || draft_) continue;
            canvas.thinLine({s.x - 5, s.y}, {s.x + 5, s.y});
            canvas.thinLine({s.x, s.y - 5}, {s.x, s.y + 5});
        }
}

void SceneRenderer::drawSelection(const Session& session, Canvas& canvas) {
    const auto& box = session.selectionBox();
    if (!box) return;
    if (!draft_) {
        // Picked ink is thicker, and picked shapes have thick outlines.
        const Camera& camera = session.camera();
        auto thick = [&](Vec3 a, Vec3 b) {
            if (!camera.inFront(a) || !camera.inFront(b)) return;
            Vec3 p = camera.project(a), q = camera.project(b);
            float lift = (kInkLiftPx + 6) / camera.scale();
            canvas.line({p.x, p.y}, 3, {q.x, q.y}, 3,
                        {1, 1, false, false, depth_.empty() ? nullptr : depth_.data(), camera.bufferDepth(p.z) - lift,
                         camera.bufferDepth(q.z) - lift});
        };
        for (size_t n : session.selection().strokes) {
            const auto& pts = session.document().strokes()[n].points;
            for (size_t i = 1; i < pts.size(); ++i) thick(pts[i - 1].position, pts[i].position);
        }
        for (size_t n : session.selection().shapes) {
            const Shape& s = session.document().shapes()[n];
            for (size_t i = 0; i + (s.closed ? 0 : 1) < s.outline.size(); ++i)
                thick(s.outline[i], s.outline[(i + 1) % s.outline.size()]);
        }
    }
    auto dashes = [&](Vec2 a, Vec2 b) {
        constexpr float kDash = 14;
        float len = length(b - a), limit = canvas.width() + 2.0f * canvas.height();
        if (!(len > 0 && len < limit)) return;
        Vec2 d = (b - a) * (1 / len);
        for (float at = 0; at < len; at += 2 * kDash) canvas.line(a + d * at, 1, a + d * std::min(at + kDash, len), 1);
    };
    Vec2 a = box->low, c = box->high, b{c.x, a.y}, d{a.x, c.y};
    dashes(a, b), dashes(b, c), dashes(d, c), dashes(a, d);
    constexpr float kHandle = 20;
    Ink white;
    white.white = true;
    auto disc = [&](Vec2 p) {
        canvas.line(p, kHandle, p, kHandle);
        canvas.line(p, kHandle - 3, p, kHandle - 3, white);
    };
    disc(box->rotate);
    drawIcon(canvas, Icon::Turn, box->rotate, 26);
    disc(box->resize);
    Vec2 r = box->resize, e{7, -7};
    canvas.line(r - e, 1.5f, r + e, 1.5f);
    for (float s : {1.0f, -1.0f}) {
        Vec2 tip = r + e * s;
        canvas.line(tip, 1.5f, tip - Vec2{8 * s, 0}, 1.5f);
        canvas.line(tip, 1.5f, tip + Vec2{0, 8 * s}, 1.5f);
    }
}

void SceneRenderer::drawEraser(const Session& session, Canvas& canvas) {
    const auto& path = session.eraserPath();
    Ink white;
    white.white = true;
    for (; eraserPoint_ < path.size(); ++eraserPoint_)
        canvas.line(path[eraserPoint_ ? eraserPoint_ - 1 : 0], session.eraserRadius(),
                    path[eraserPoint_], session.eraserRadius(), white);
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
        struct Place {
            bool visible;
            Vec2 at;
            float depth;
            Mark mark;
        };
        auto place = [&](const StrokePoint& p) {
            Vec3 s = camera.project(p.position);
            Mark mark = markOf(stroke.brush, p.pressure, stroke.size * camera.scaleAt(s.z));
            float cue = distanceCue(session, s.z);
            mark.radius *= 1 - (1 - kFarWidth) * cue;
            if (mark.grain || mark.density < 1) mark.density *= 1 - (1 - kFarDensity) * cue;
            return Place{camera.inFront(p.position), {s.x, s.y}, camera.bufferDepth(s.z) - (kInkLiftPx + 2 * mark.radius) / camera.scale(), mark};
        };
        auto draw = [&](const Place& a, const Place& b) {
            if (!a.visible || !b.visible) return;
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
        if (Vec3 at = g.at(p, depth); camera.inFront(at)) canvas.square(toScreen(camera, at), kDotSize);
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
