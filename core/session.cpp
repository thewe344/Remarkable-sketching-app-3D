#include "core/session.h"

#include <algorithm>
#include <utility>

#include "core/anchor.h"
#include "core/correct.h"
#include "core/eraser.h"

namespace {
constexpr float kRevealAngle = radians(35.0f);
constexpr float kAnimationSeconds = 0.35f;
constexpr float kOrbitRadiansPerWidth = kPi;
constexpr float kMinGuidePx = 24.0f;
constexpr float kGuideTolerancePx = 0.75f;
constexpr float kSnapAngle = radians(8.0f);
// A line may end this near its start and still count as going somewhere else.
constexpr float kMinJoinPx = 40.0f;
// How straight a line must be to be slanted in depth: its length over its ends' distance.
constexpr float kStraight = 1.15f;
// Below this a pen line is a tap.
constexpr float kTapPx = 8.0f;
// A line can be pulled out only where its direction shows at least this much.
constexpr float kMinPullSlope = 0.17f;
constexpr float kMinPullPx = 10.0f;

float pathLength(const std::vector<Vec2>& path) {
    float total = 0;
    for (size_t i = 0; i + 1 < path.size(); ++i) total += length(path[i + 1] - path[i]);
    return total;
}

Vec3 mirrored(Vec3 p) { return {-p.x, p.y, p.z}; }

std::vector<Vec3> positions(const Stroke& stroke) {
    std::vector<Vec3> out;
    for (const StrokePoint& p : stroke.points) out.push_back(p.position);
    return out;
}
}  // namespace

void Session::open(Document document, const Camera& camera) {
    document_ = std::move(document);
    camera_ = camera;
    mode_ = Mode::Draw;
    guideVisible_ = true;
    penDown_ = animating_ = false;
    builder_ = {};
    guideLine_.clear();
    eraserPath_.clear();
    pull_.reset();
    note_ = "";
    changed();
}

const ExtrudedGuide* Session::activeGuide() const {
    return guideVisible_ && document_.guide() ? &*document_.guide() : nullptr;
}

void Session::changed() {
    ++revision_;
    near_ = 1e9f, far_ = -1e9f;
    auto include = [&](Vec3 p) {
        float depth = camera_.project(p).z;
        near_ = std::min(near_, depth);
        far_ = std::max(far_, depth);
    };
    for (const Stroke& s : document_.strokes()) {
        for (size_t i = 0; i < s.points.size(); i += 16) include(s.points[i].position);
        include(s.points.back().position);
    }
    for (const Shape& s : document_.shapes())
        for (Vec3 p : s.outline) include(p), include(p + s.extrusion);
    if (near_ > far_) near_ = far_ = 0;
}

void Session::penDown(Vec2 pixel, float pressure, bool eraser) {
    // A stroke begun mid-turn would land somewhere the user has not seen yet.
    if (penDown_ || animating_) return;
    penDown_ = true;
    corrected_ = false;
    note_ = "";
    action_ = eraser ? Mode::Erase : mode_;
    penStart_ = penLast_ = pixel;
    penPath_.assign(1, pixel);
    pressure_ = pressure;
    faces_ = facesOf(document_.shapes());
    startDepth_ = inkDepth(camera_, document_.strokes(), faces_, pixel);
    auto face = hitFaces(faces_, camera_.ray(pixel));
    sheetDepth_ = startDepth_ ? *startDepth_ : face ? face->distance : 0;
    switch (action_) {
        case Mode::Guide: guideLine_.assign(1, pixel); break;
        case Mode::Erase: eraserPath_.assign(1, pixel); break;
        case Mode::Extrude: startPull(pixel); break;
        case Mode::Draw:
        case Mode::Fill: startLine({pixel}); break;
    }
}

// Begins the ink of the current action along a path.
void Session::startLine(const std::vector<Vec2>& path) {
    bool filling = action_ == Mode::Fill;
    builder_.prepare(filling ? Brush::Fineliner : brush_,
                     (filling ? 1.0f : kBrushSizes[brushSize_]) / camera_.scale(), faces_);
    builder_.begin(camera_, activeGuide(), path[0], pressure_, sheetDepth_);
    for (size_t i = 1; i < path.size(); ++i) builder_.move(camera_, activeGuide(), path[i], pressure_);
}

void Session::penMove(Vec2 pixel, float pressure) {
    if (!penDown_ || corrected_) return;
    if (length(pixel - penPath_.back()) >= 1.0f) {
        penPath_.push_back(pixel);
        pressure_ += (pressure - pressure_) * 0.05f;  // roughly the average of late
    }
    penLast_ = pixel;
    switch (action_) {
        case Mode::Draw:
        case Mode::Fill: builder_.move(camera_, activeGuide(), pixel, pressure); break;
        case Mode::Guide: guideLine_ = penPath_; break;
        case Mode::Erase: eraserPath_ = penPath_; break;
        case Mode::Extrude: {
            if (!pull_) break;
            Vec2 along{dot(pullDirection_, camera_.right()) * camera_.scale(),
                       -dot(pullDirection_, camera_.up()) * camera_.scale()};
            pull_->extrusion = pullDirection_ * (dot(pixel - penStart_, along) / dot(along, along));
            changed();
            break;
        }
    }
}

void Session::penUp() {
    if (!penDown_) return;
    penDown_ = false;
    switch (action_) {
        case Mode::Guide: finishGuide(); break;
        case Mode::Extrude: finishPull(); break;
        case Mode::Fill: fill(); break;
        case Mode::Erase: {
            std::vector<Vec2> path = std::exchange(eraserPath_, {});
            auto left = eraseInk(camera_, document_.strokes(), faces_, path);
            if (!left.empty()) {
                document_.replaceStrokes(std::move(left));
            } else if (pathLength(path) < kTapPx) {
                if (auto hit = hitFaces(faces_, camera_.ray(path[0]))) document_.removeShape(faces_[hit->face].shape);
            }
            changed();
            break;
        }
        case Mode::Draw: {
            if (builder_.isFlat()) joinInk();
            size_t pieces = builder_.pieces().size();
            std::vector<Stroke> strokes = builder_.finish();
            if (strokes.size() != pieces) changed();  // erase the dropped pieces
            addWithMirror(std::move(strokes), {});
            break;
        }
    }
    faces_.clear();
}

bool Session::correct() {
    if (!penDown_ || corrected_ || (action_ != Mode::Draw && action_ != Mode::Guide && action_ != Mode::Fill))
        return false;
    auto exact = correctLine(penPath_);
    if (!exact) return false;
    corrected_ = true;
    penPath_ = std::move(*exact);
    penStart_ = penPath_.front();
    penLast_ = penPath_.back();
    if (action_ == Mode::Guide) guideLine_ = penPath_;
    else startLine(penPath_);
    changed();
    return true;
}

void Session::addWithMirror(std::vector<Stroke> strokes, std::vector<Shape> shapes) {
    if (mirror_ && !(strokes.empty() && shapes.empty())) {
        size_t count = strokes.size();
        for (size_t i = 0; i < count; ++i) {
            Stroke other = strokes[i];
            for (StrokePoint& p : other.points) p.position = mirrored(p.position), p.normal = mirrored(p.normal);
            strokes.push_back(std::move(other));
        }
        count = shapes.size();
        for (size_t i = 0; i < count; ++i) {
            Shape other = shapes[i];
            for (Vec3& p : other.outline) p = mirrored(p);
            other.extrusion = mirrored(other.extrusion);
            shapes.push_back(std::move(other));
        }
        document_.add(std::move(strokes), std::move(shapes));
        changed();
        return;
    }
    bool surface = !shapes.empty();
    document_.add(std::move(strokes), std::move(shapes));
    if (surface) changed();
}

void Session::fill() {
    std::vector<Stroke> pieces = builder_.finish();
    changed();  // the line itself goes
    if (pathLength(penPath_) >= kTapPx) {
        if (pieces.empty()) return;
        const Stroke& line = *std::max_element(pieces.begin(), pieces.end(), [](const Stroke& a, const Stroke& b) {
            return a.points.size() < b.points.size();
        });
        auto outline = makeOutline(positions(line), true);
        if (outline) addWithMirror({}, {{std::move(*outline), {}, true, tone_}});
        else note_ = "THAT AREA IS NOT FLAT. FILL A FLAT ONE.";
        return;
    }
    auto around = enclosingStroke(camera_, document_.strokes(), faces_, penStart_);
    auto hit = hitFaces(faces_, camera_.ray(penStart_));
    float faceArea = 0;
    if (hit) {
        std::vector<Vec2> outline;
        for (Vec3 p : faces_[hit->face].points) {
            Vec3 s = camera_.project(p);
            outline.push_back({s.x, s.y});
        }
        faceArea = area(outline);
    }
    // A closed line drawn inside a face is filled; the face's own outline is not.
    if (around && (!hit || around->area < 0.9f * faceArea)) {
        auto outline = makeOutline(positions(document_.strokes()[around->stroke]), true);
        if (outline) addWithMirror({}, {{std::move(*outline), {}, true, tone_}});
        else note_ = "THAT SHAPE IS NOT FLAT. FILL A FLAT ONE.";
    } else if (hit) {
        document_.setTone(faces_[hit->face].shape, tone_);
        changed();
    } else {
        note_ = "TAP INSIDE A CLOSED LINE, OR DRAW ROUND THE AREA.";
    }
}

void Session::startPull(Vec2 pixel) {
    pull_.reset();
    auto picked = pickStroke(camera_, document_.strokes(), faces_, pixel);
    if (!picked) {
        note_ = "START ON THE LINE THAT YOU WANT TO PULL OUT.";
        return;
    }
    const Stroke& stroke = document_.strokes()[*picked];
    std::vector<Vec3> line = positions(stroke);
    bool closed = isClosed(line);
    auto outline = makeOutline(line, closed);
    if (!outline) {
        note_ = "THAT LINE CANNOT BE PULLED OUT.";
        return;
    }
    // Straight out of the shape, or of the sheet that an open line was drawn on.
    Vec3 direction;
    if (closed) direction = outlineNormal(*outline);
    else for (const StrokePoint& p : stroke.points) direction = direction + p.normal;
    direction = normalize(direction);
    float visible = std::hypot(dot(direction, camera_.right()), dot(direction, camera_.up()));
    if (visible < kMinPullSlope) {
        note_ = "TURN THE VIEW TO THE SIDE FIRST, THEN PULL.";
        return;
    }
    pullDirection_ = direction;
    pullInk_ = {{}, stroke.brush, stroke.size};
    pull_ = Shape{std::move(*outline), {}, closed, tone_};
}

void Session::finishPull() {
    if (!pull_) return;
    Shape shape = std::move(*pull_);
    pull_.reset();
    changed();
    if (length(shape.extrusion) * camera_.scale() < kMinPullPx) return;

    // Ink along the far outline and the corners; the near outline has it already.
    std::vector<Stroke> edges;
    auto edge = [&](std::vector<Vec3> points) {
        Stroke s = pullInk_;
        for (size_t i = 0; i < points.size(); ++i) {
            if (i) {
                // Close enough together for the eraser and for joining.
                Vec3 a = points[i - 1], d = points[i] - a;
                int steps = static_cast<int>(length(d) * camera_.scale() / 12) + 1;
                for (int k = 1; k < steps; ++k)
                    s.points.push_back({a + d * (static_cast<float>(k) / steps), camera_.eye(), 0.5f});
            }
            s.points.push_back({points[i], camera_.eye(), 0.5f});
        }
        edges.push_back(std::move(s));
    };
    std::vector<Vec3> far = shape.outline;
    for (Vec3& p : far) p = p + shape.extrusion;
    if (shape.closed) far.push_back(far.front());
    // Its normals let it be pulled out again.
    edge(far);
    for (StrokePoint& p : edges.back().points) p.normal = pullDirection_;
    for (size_t i = 0; i < shape.outline.size(); ++i)
        if (shape.corner(i)) edge({shape.outline[i], shape.outline[i] + shape.extrusion});
    addWithMirror(std::move(edges), {std::move(shape)});
}

// Lets a flat stroke meet the ink that it ends on. This moves it only in depth, so the
// picture does not change until the view does.
void Session::joinInk() {
    float across = length(penLast_ - penStart_);
    if (builder_.pieces().empty() || (startDepth_ && across < kMinJoinPx)) return;
    auto end = inkDepth(camera_, document_.strokes(), faces_, penLast_, startDepth_);
    if (!end) return;
    if (!startDepth_) {
        builder_.shiftDepth(camera_, *end, *end);
        return;
    }
    // Between two pieces of ink, only a line is slanted; a curve keeps its shape.
    const auto& points = builder_.pieces()[0].points;
    float total = 0;
    for (size_t i = 1; i < points.size(); ++i)
        total += length(points[i].position - points[i - 1].position) * camera_.scale();
    if (total < kStraight * across) builder_.shiftDepth(camera_, 0, *end - *startDepth_);
}

void Session::finishGuide() {
    std::vector<Vec2> line = std::exchange(guideLine_, {});
    changed();
    if (pathLength(line) < kMinGuidePx) return;

    ExtrudedGuide guide;
    for (Vec2 p : simplifyPolyline(line, kGuideTolerancePx))
        guide.profile.push_back(camera_.toViewPlane(p));
    guide.u = camera_.right();
    guide.v = camera_.up();
    guide.axis = camera_.forward();
    guide.origin = camera_.target() + camera_.forward() * sheetDepth_;
    guide.halfDepth = 0.5f * std::max(camera_.width(), camera_.height()) / camera_.scale();

    from_ = {camera_.yaw(), camera_.pitch()};
    to_ = viewRevealing(camera_, dominantDirection(guide.profile), kRevealAngle);
    to_.yaw = from_.yaw + std::remainder(to_.yaw - from_.yaw, 2 * kPi);  // the short way round
    to_.pitch = from_.pitch + std::remainder(to_.pitch - from_.pitch, 2 * kPi);
    animating_ = true;
    animationTime_ = 0;

    document_.setGuide(std::move(guide));
    guideVisible_ = true;
    mode_ = Mode::Draw;
}

void Session::tick(float seconds) {
    if (!animating_) return;
    animationTime_ += seconds;
    float t = std::min(animationTime_ / kAnimationSeconds, 1.0f);
    float e = t * t * (3 - 2 * t);
    camera_.setAngles(from_.yaw + (to_.yaw - from_.yaw) * e,
                      from_.pitch + (to_.pitch - from_.pitch) * e);
    animating_ = t < 1;
    changed();
}

void Session::orbit(Vec2 delta) {
    if (penDown_) return;
    animating_ = false;
    float k = kOrbitRadiansPerWidth / camera_.width();
    // Upside down, turning about the vertical axis looks reversed.
    float side = std::cos(camera_.pitch()) < 0 ? -1.0f : 1.0f;
    camera_.setAngles(camera_.yaw() - side * delta.x * k, camera_.pitch() + delta.y * k);
    changed();
}

void Session::pan(Vec2 delta) {
    if (penDown_) return;
    camera_.pan(delta);
    changed();
}

void Session::zoomAt(float factor, Vec2 pixel) {
    if (penDown_) return;
    camera_.zoomAt(factor, pixel);
    changed();
}

void Session::resetView() {
    if (penDown_) return;
    animating_ = false;
    camera_.reset();
    changed();
}

void Session::snapView() {
    if (penDown_ || animating_) return;
    auto square = [](float angle) { return std::round(angle / (kPi / 2)) * (kPi / 2); };
    float yaw = square(camera_.yaw()), pitch = square(camera_.pitch());
    if (std::abs(camera_.yaw() - yaw) > kSnapAngle || std::abs(camera_.pitch() - pitch) > kSnapAngle)
        return;
    camera_.setAngles(yaw, pitch);
    changed();
}

void Session::turnQuarter() {
    if (penDown_ || animating_) return;
    from_ = {camera_.yaw(), camera_.pitch()};
    to_ = {(std::floor(camera_.yaw() / (kPi / 2) + 0.01f) + 1) * (kPi / 2), 0};
    animating_ = true;
    animationTime_ = 0;
    changed();
}

void Session::setMode(Mode mode) {
    if (penDown_) return;
    mode_ = mode;
    note_ = "";
}

void Session::toggleMirror() {
    if (penDown_) return;
    mirror_ = !mirror_;
    changed();
}

void Session::toggleDepthCue() {
    if (penDown_) return;
    depthCue_ = !depthCue_;
    changed();
}

void Session::toggleLight() {
    if (penDown_) return;
    light_ = !light_;
    changed();
}

void Session::newGuide() { setMode(Mode::Guide); }

void Session::cancelGuide() { setMode(Mode::Draw); }

void Session::toggleGuideVisible() {
    if (penDown_) return;
    guideVisible_ = !guideVisible_;
    changed();
}

void Session::undo() {
    if (penDown_ || !document_.undo()) return;
    changed();
}

void Session::redo() {
    if (penDown_ || !document_.redo()) return;
    changed();
}
