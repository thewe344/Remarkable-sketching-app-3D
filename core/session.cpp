#include "core/session.h"

#include <algorithm>
#include <utility>

#include "core/anchor.h"
#include "core/correct.h"
#include "core/eraser.h"
#include "core/snap.h"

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
constexpr float kPullSnapPx = 18.0f;
constexpr float kPointGapPx = 6.0f;  // between the points of straight ink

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
    snapPointsOf_ = ~uint64_t{0};
    marks_.clear();
    camera_ = camera;
    camera_.setPerspective(look_.perspective);
    selection_ = {};
    transform_.reset();
    lasso_.clear();
    grip_ = Grip::None;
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
    near_ = floor_ = 1e9f, far_ = -1e9f;
    auto include = [&](Vec3 p) {
        float depth = camera_.project(p).z;
        near_ = std::min(near_, depth);
        floor_ = std::min(floor_, p.y);
        far_ = std::max(far_, depth);
    };
    for (const Stroke& s : document_.strokes()) {
        for (size_t i = 0; i < s.points.size(); i += 16) include(s.points[i].position);
        include(s.points.back().position);
    }
    for (const Shape& s : document_.shapes())
        for (Vec3 p : s.outline) include(p), include(p + s.extrusion);
    if (near_ > far_) near_ = far_ = floor_ = 0;
    updateBox();
}

void Session::penDown(Vec2 pixel, float pressure, bool eraser) {
    // A stroke begun mid-turn would land somewhere the user has not seen yet.
    if (penDown_ || animating_) return;
    penDown_ = true;
    corrected_ = false;
    note_ = "";
    penEraser_ = eraser;
    action_ = eraser ? Mode::Erase : mode_;
    penStart_ = penLast_ = pixel;
    penPath_.assign(1, pixel);
    pressure_ = pressure;
    faces_ = facesOf(document_.shapes());
    startDepth_ = inkDepth(camera_, document_.strokes(), faces_, pixel);
    auto face = hitFaces(faces_, camera_.ray(pixel));
    wall_.reset();
    marks_.clear();
    if (action_ == Mode::Select) {
        startSelecting(pixel);
        return;
    }
    if (snap_ && action_ != Mode::Erase) {
        updateSnapPoints();
        markSnap(pixel);
        // Inside a closed line, ink goes on it, as if it were filled.
        if (action_ == Mode::Draw && !startDepth_ && !activeGuide())
            wall_ = enclosingFace(camera_, document_.strokes(), faces_, pixel);
    }
    if (auto g = grid(); g && !wall_ && !face && !startDepth_ && !activeGuide() &&
                         (action_ == Mode::Draw || action_ == Mode::Fill)) {
        Vec3 a = g->right * (Grid::kHalf * g->step), b = g->down * (Grid::kHalf * g->step), c = g->centre;
        wall_ = Face{{c - a - b, c + a - b, c + a + b, c - a + b}, cross(g->down, g->right), 0};
    }
    if (wall_) face = hitFaces({*wall_}, camera_.ray(pixel));
    sheetDepth_ = startDepth_ ? *startDepth_ : face ? face->distance : 0;
    switch (action_) {
        case Mode::Guide: guideLine_.assign(1, pixel); break;
        case Mode::Erase: eraserPath_.assign(1, pixel); break;
        case Mode::Extrude: startPull(pixel); break;
        case Mode::Draw:
        case Mode::Fill: startLine({pixel}); break;
        case Mode::Select: break;
    }
}

// Begins the ink of the current action along a path.
void Session::startLine(const std::vector<Vec2>& path) {
    bool filling = action_ == Mode::Fill;
    std::vector<Face> surfaces = faces_;
    if (wall_) surfaces.push_back(*wall_);
    builder_.prepare(filling ? Brush::Fineliner : brush_,
                     (filling ? 1.0f : kBrushSizes[brushSize()]) / camera_.scaleAt(sheetDepth_), std::move(surfaces));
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
        case Mode::Draw: markSnap(pixel); [[fallthrough]];
        case Mode::Fill: builder_.move(camera_, activeGuide(), pixel, pressure); break;
        case Mode::Guide: guideLine_ = penPath_; break;
        case Mode::Erase: eraserPath_ = penPath_; break;
        case Mode::Select: dragSelection(pixel); break;
        case Mode::Extrude: {
            if (!pull_) break;
            float far = camera_.distanceAlong(pullFrom_, pullDirection_, pixel);
            if (snap_) {
                // As far as something that is there already.
                float reach = kPullSnapPx / length(camera_.slope(pullFrom_, pullDirection_)), best = reach,
                      wanted = far;
                for (Vec3 p : snapPoints_) {
                    float there = dot(p - pull_->outline[0], pullDirection_);
                    if (std::abs(there) > reach && std::abs(there - wanted) < best)
                        best = std::abs(there - wanted), far = there;
                }
                auto g = grid();
                if (g && far == wanted) far = std::round(far / g->step) * g->step;
            }
            pull_->extrusion = pullDirection_ * far;
            changed();
            break;
        }
    }
}

void Session::penUp() {
    if (!penDown_) return;
    penDown_ = false;
    if (!marks_.empty()) {
        marks_.clear();
        changed();
    }
    switch (action_) {
        case Mode::Guide: finishGuide(); break;
        case Mode::Extrude: finishPull(); break;
        case Mode::Fill: fill(); break;
        case Mode::Select: finishSelecting(); break;
        case Mode::Erase: {
            std::vector<Vec2> path = std::exchange(eraserPath_, {});
            auto left = eraseInk(camera_, document_.strokes(), faces_, path, eraserRadius());
            if (eraseWhole_)
                for (auto& change : left) change.second.clear();
            if (!left.empty()) selection_ = {};
            if (!left.empty()) {
                document_.replaceStrokes(std::move(left));
            } else if (pathLength(path) < kTapPx) {
                if (auto hit = hitFaces(faces_, camera_.ray(path[0]))) {
                    selection_ = {};
                    document_.removeShape(faces_[hit->face].shape);
                }
            }
            changed();
            break;
        }
        case Mode::Draw: {
            if (snap_ && snapInk()) break;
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
    penPath_ = std::move(exact->points);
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
        else note_ = "That area is not flat. Fill a flat one.";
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
        else note_ = "That shape is not flat. Fill a flat one.";
    } else if (hit) {
        document_.setTone(faces_[hit->face].shape, tone_);
        changed();
    } else {
        note_ = "Tap inside a closed line, or draw round the area.";
    }
}

void Session::startPull(Vec2 pixel) {
    pull_.reset();
    auto picked = pickStroke(camera_, document_.strokes(), faces_, pixel);
    if (!picked) {
        note_ = "Start on the line that you want to pull out.";
        return;
    }
    const Stroke& stroke = document_.strokes()[*picked];
    std::vector<Vec3> line = positions(stroke);
    bool closed = isClosed(line);
    auto outline = makeOutline(line, closed);
    if (!outline) {
        note_ = "That line cannot be pulled out.";
        return;
    }
    // Straight out of the shape, or of the sheet that an open line was drawn on.
    Vec3 direction;
    if (closed) direction = outlineNormal(*outline);
    else for (const StrokePoint& p : stroke.points) direction = direction + p.normal;
    direction = normalize(direction);
    pullFrom_ = camera_.unproject(pixel, sheetDepth_);
    float visible = length(camera_.slope(pullFrom_, direction)) / camera_.scaleAt(sheetDepth_);
    if (visible < kMinPullSlope) {
        note_ = "Turn the view to the side first, then pull.";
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

void Session::updateSnapPoints() {
    if (snapPointsOf_ == document_.changes()) return;
    snapPointsOf_ = document_.changes();
    snapPoints_.clear();
    for (const Stroke& s : document_.strokes())
        for (Vec3 p : snapPoints(s)) snapPoints_.push_back(p);
}

void Session::markSnap(Vec2 pixel) {
    if (!snap_) return;
    for (Vec3 p : snapPoints_) {
        if (!camera_.inFront(p)) continue;
        Vec3 at = camera_.project(p);
        if (length(Vec2{at.x, at.y} - pixel) > kSnapReachPx / 2 || isHidden(camera_, faces_, p)) continue;
        bool known = std::any_of(marks_.begin(), marks_.end(), [&](Vec3 m) {
            Vec3 q = camera_.project(m);
            return length(Vec2{q.x - at.x, q.y - at.y}) < 4;
        });
        if (!known) marks_.push_back(p);
    }
}

// Replaces a line that is meant to be straight, or a figure, by an exact one attached to
// the ink around it. False if it is neither, and then nothing happened.
bool Session::snapInk() {
    if (activeGuide() || builder_.pieces().empty()) return false;
    auto figure = recogniseLine(penPath_);
    if (!figure) return false;
    // Ink that follows a round or bent surface stays on it.
    size_t points = 0, level = 0;
    const Stroke& first = builder_.pieces()[0];
    Vec3 normal = first.points[first.points.size() / 2].normal;
    for (const Stroke& s : builder_.pieces())
        for (const StrokePoint& p : s.points) ++points, level += dot(p.normal, normal) > 0.99f;
    if (level * 10 < points * 7) return false;

    if (figure->round) {
        // Round figures only become exact; they lie where the line did.
        if (!corrected_) {
            penPath_ = std::move(figure->points);
            penStart_ = penPath_.front();
            penLast_ = penPath_.back();
            startLine(penPath_);
            changed();
        }
        return false;
    }

    auto face = hitFaces(wall_ ? std::vector<Face>{*wall_} : faces_, camera_.ray(penStart_));
    Ray ray = camera_.ray(penStart_);
    auto g = grid();
    SnapScene scene{camera_, document_.strokes(), faces_, snapPoints_, ray.origin + ray.dir * sheetDepth_, {},
                    g ? g->step : 0};
    if (face && !startDepth_) scene.plane = face->normal;
    std::vector<Vec3> corners = snapCorners(scene, figure->points);

    Stroke ink{{}, brush_, first.size};
    float total = pathLength(penPath_), along = 0;
    // Pressure as the pen had it, by the part of the way.
    std::vector<std::pair<float, float>> pressures;
    for (const Stroke& s : builder_.pieces())
        for (const StrokePoint& p : s.points) pressures.push_back({float(pressures.size()), p.pressure});
    float length3 = 0;
    for (size_t i = 1; i < corners.size(); ++i) length3 += length(corners[i] - corners[i - 1]);
    if (!(total > 0) || !(length3 > 0)) return false;
    auto add = [&](Vec3 p) {
        size_t at = std::min(static_cast<size_t>(along / length3 * pressures.size()), pressures.size() - 1);
        ink.points.push_back({p, camera_.eye(), pressures[at].second});
    };
    add(corners[0]);
    for (size_t i = 1; i < corners.size(); ++i) {
        Vec3 d = corners[i] - corners[i - 1];
        float len = length(d);
        int steps = static_cast<int>(len * camera_.scale() / kPointGapPx) + 1;
        for (int k = 1; k <= steps; ++k) {
            along += len / steps;
            add(k == steps ? corners[i] : corners[i - 1] + d * (static_cast<float>(k) / steps));
        }
    }
    builder_ = {};
    changed();
    std::vector<Stroke> strokes;
    strokes.push_back(std::move(ink));
    addWithMirror(std::move(strokes), {});
    changed();
    return true;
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
        guide.profile.push_back(camera_.toViewPlane(p) * (camera_.scale() / camera_.scaleAt(sheetDepth_)));
    guide.u = camera_.right();
    guide.v = camera_.up();
    guide.axis = camera_.forward();
    guide.origin = camera_.target() + camera_.forward() * sheetDepth_;
    guide.halfDepth = 0.5f * std::max(camera_.width(), camera_.height()) / camera_.scale();

    ViewAngles to = viewRevealing(camera_, dominantDirection(guide.profile), kRevealAngle);
    document_.setGuide(std::move(guide));
    guideVisible_ = true;
    mode_ = Mode::Draw;
    animateTo(to, camera_.target(), camera_.scale());
}

void Session::animateTo(ViewAngles to, Vec3 target, float scale) {
    from_ = {camera_.yaw(), camera_.pitch()};
    // The short way round.
    to_.yaw = from_.yaw + std::remainder(to.yaw - from_.yaw, 2 * kPi);
    to_.pitch = from_.pitch + std::remainder(to.pitch - from_.pitch, 2 * kPi);
    fromTarget_ = camera_.target();
    toTarget_ = target;
    fromScale_ = camera_.scale();
    toScale_ = scale;
    animating_ = true;
    animationTime_ = 0;
    changed();
}

void Session::tick(float seconds) {
    if (!animating_) return;
    animationTime_ += seconds;
    float t = std::min(animationTime_ / kAnimationSeconds, 1.0f);
    float e = t * t * (3 - 2 * t);
    camera_.setAngles(from_.yaw + (to_.yaw - from_.yaw) * e,
                      from_.pitch + (to_.pitch - from_.pitch) * e);
    camera_.setTarget(fromTarget_ + (toTarget_ - fromTarget_) * e);
    camera_.setScale(fromScale_ + (toScale_ - fromScale_) * e);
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

void Session::turn(int x, int y) {
    Vec3 eye = camera_.right() * static_cast<float>(x) + camera_.up() * static_cast<float>(y);
    Vec3 size{std::abs(eye.x), std::abs(eye.y), std::abs(eye.z)};
    if (size.x >= size.y && size.x >= size.z) lookFrom({eye.x < 0 ? -1.0f : 1.0f, 0, 0});
    else if (size.y >= size.z) lookFrom({0, eye.y < 0 ? -1.0f : 1.0f, 0});
    else lookFrom({0, 0, eye.z < 0 ? -1.0f : 1.0f});
}

void Session::lookFrom(Vec3 eye) {
    if (penDown_ || animating_) return;
    eye = normalize(eye);
    ViewAngles to{std::atan2(eye.x, eye.z), std::asin(std::clamp(eye.y, -1.0f, 1.0f))};
    if (std::abs(eye.y) > 0.99f) {
        to.yaw = std::round(camera_.yaw() / (kPi / 2)) * (kPi / 2);
        // Seen upside down, the top of the view is on the other side.
        if (std::cos(camera_.pitch()) < -1e-3f) to.yaw += kPi;
    }
    // Turn about the middle of the sketch's depth. Moving the target along the view does
    // not show.
    camera_.setTarget(camera_.target() + camera_.forward() * ((near_ + far_) / 2));

    Camera after = camera_;
    after.setAngles(to.yaw, to.pitch);
    after = fitted(after, false);
    animateTo(to, after.target(), after.scale());
}

// The camera moved and zoomed out so that everything is on the screen, or the same one if
// it is already. For a selection, or if everything would be small, it also zooms in.
Camera Session::fitted(Camera after, bool tight) const {
    constexpr float kFill = 0.85f;
    float width = static_cast<float>(camera_.width()), height = static_cast<float>(camera_.height());
    bool some = tight && !selection_.empty();
    // In perspective, moving and zooming change the shape of the picture, so do it again.
    for (int round = 0; round < (camera_.perspective() ? 8 : 1); ++round) {
        Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};  // on the screen
        bool behind = false;
        auto include = [&](Vec3 p) {
            Vec3 q = after.project(p);
            behind = behind || !after.inFront(p);
            low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)};
            high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)};
        };
        for (size_t i = 0; i < document_.strokes().size(); ++i)
            if (!some || selection_.hasStroke(i))
                for (const StrokePoint& p : document_.strokes()[i].points) include(p.position);
        for (size_t i = 0; i < document_.shapes().size(); ++i)
            if (!some || selection_.hasShape(i))
                for (Vec3 p : document_.shapes()[i].outline) include(p), include(p + document_.shapes()[i].extrusion);
        if (low.x > high.x) return after;
        bool outside = behind || low.x < 0 || low.y < 0 || high.x > width || high.y > height;
        if (!tight && !outside) return after;
        if (behind) {
            after.setScale(after.scale() * 0.5f);
            continue;
        }
        if (tight && round == 0) after.setTarget(after.target() + after.forward() * ((low.z + high.z) / 2));
        after.pan({width / 2 - (low.x + high.x) / 2, height / 2 - (low.y + high.y) / 2});
        float fit = std::min(kFill * width / std::max(high.x - low.x, 1.0f),
                             kFill * height / std::max(high.y - low.y, 1.0f));
        after.setScale(after.scale() * (tight ? fit : std::min(fit, 1.0f)));
    }
    return after;
}

void Session::fitView() {
    if (penDown_ || animating_) return;
    if (document_.strokes().empty() && document_.shapes().empty()) {
        resetView();
        return;
    }
    Camera to = fitted(camera_, true);
    animateTo({camera_.yaw(), camera_.pitch()}, to.target(), to.scale());
}

void Session::toggleSnap() {
    if (!penDown_) snap_ = !snap_;
}

void Session::setMode(Mode mode) {
    if (penDown_) return;
    if (mode != Mode::Select && !selection_.empty()) clearSelection();
    mode_ = mode;
    note_ = "";
}

void Session::toggleMirror() {
    if (penDown_) return;
    mirror_ = !mirror_;
    changed();
}

void Session::setLook(Look look) {
    if (penDown_) return;
    look_ = look;
    camera_.setPerspective(look.perspective);
    changed();
}

std::optional<Session::Grid> Session::grid() const {
    if (!look_.grid) return std::nullopt;
    Grid g;
    g.step = 0.1f;
    while (g.step * camera_.scale() > 110) g.step /= 2;
    while (g.step * camera_.scale() < 22) g.step *= 2;
    Vec3 eye = camera_.eye();
    // The floor, unless the view is level; then the upright plane that faces it most.
    if (std::abs(eye.y) > 0.1f) g.right = {1, 0, 0}, g.down = {0, 0, 1}, g.centre = {0, floor_, 0};
    else if (std::abs(eye.x) > std::abs(eye.z)) g.right = {0, 0, 1}, g.down = {0, 1, 0};
    else g.right = {1, 0, 0}, g.down = {0, 1, 0};
    float major = 5 * g.step;
    for (Vec3 axis : {g.right, g.down}) g.centre = g.centre + axis * (std::round(dot(camera_.target(), axis) / major) * major);
    return g;
}

void Session::newGuide() { setMode(Mode::Guide); }

void Session::cancelGuide() { setMode(Mode::Draw); }

void Session::toggleGuideVisible() {
    if (penDown_) return;
    guideVisible_ = !guideVisible_;
    changed();
}

void Session::undo() {
    size_t strokes = document_.strokes().size(), shapes = document_.shapes().size();
    if (penDown_ || !document_.undo()) return;
    // A change that only moved things leaves them selected.
    if (strokes != document_.strokes().size() || shapes != document_.shapes().size()) selection_ = {};
    changed();
}

void Session::redo() {
    size_t strokes = document_.strokes().size(), shapes = document_.shapes().size();
    if (penDown_ || !document_.redo()) return;
    if (strokes != document_.strokes().size() || shapes != document_.shapes().size()) selection_ = {};
    changed();
}
