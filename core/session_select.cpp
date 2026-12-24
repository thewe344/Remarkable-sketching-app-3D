// The part of Session that picks things and changes them as a whole.
#include <algorithm>
#include <cmath>

#include "core/session.h"
#include "core/snap.h"

namespace {
constexpr float kTapPx = 8;
constexpr float kGripPx = 46;
constexpr float kBoxMargin = 16, kRotateGap = 64, kEdgeMargin = 34;
constexpr float kMoveReachPx = 22;
const float kFollowSine = std::sin(radians(9.0f));
constexpr float kAngleStep = radians(15.0f);
constexpr float kScaleStep = 0.25f;
// Corners compared while dragging; more would make it slow.
constexpr size_t kMostCorners = 60;
const Vec3 kAxes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

// The axis nearest to a direction, pointing the same way.
Vec3 nearestAxis(Vec3 v) {
    Vec3 best;
    float most = 0;
    for (Vec3 axis : kAxes)
        if (float d = dot(axis, v); std::abs(d) > most) most = std::abs(d), best = d < 0 ? -axis : axis;
    return best;
}
Vec2 flat(Vec3 p) { return {p.x, p.y}; }
}  // namespace

void Session::updateBox() {
    box_.reset();
    if (selection_.empty()) return;
    Box b{{1e9f, 1e9f}, {-1e9f, -1e9f}, {}, {}};
    auto include = [&](Vec3 p) {
        Vec3 s = camera_.project(transform_ ? transform_->point(p) : p);
        b.low = {std::min(b.low.x, s.x), std::min(b.low.y, s.y)};
        b.high = {std::max(b.high.x, s.x), std::max(b.high.y, s.y)};
    };
    for (size_t i : selection_.strokes)
        for (const StrokePoint& p : document_.strokes()[i].points) include(p.position);
    for (size_t i : selection_.shapes)
        for (Vec3 p : document_.shapes()[i].outline) include(p), include(p + document_.shapes()[i].extrusion);
    Vec2 margin{kBoxMargin, kBoxMargin};
    b.low = b.low - margin;
    b.high = b.high + margin;
    // Handles stay on the screen, at the top so that the hand does not hide them.
    float right = camera_.width() - kEdgeMargin, bottom = camera_.height() - kEdgeMargin;
    auto keep = [&](Vec2 p) {
        return Vec2{std::clamp(p.x, kEdgeMargin, right), std::clamp(p.y, kEdgeMargin, bottom)};
    };
    b.resize = keep({b.high.x, b.low.y});
    b.rotate = keep({(b.low.x + b.high.x) / 2, b.low.y - kRotateGap});
    if (length(b.resize - b.rotate) < 2 * kGripPx) b.rotate = keep({b.resize.x - 2 * kGripPx, b.rotate.y});
    box_ = b;
}

Vec3 Session::selectionCentre() const {
    Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
    auto include = [&](Vec3 p) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    };
    for (size_t i : selection_.strokes)
        for (const StrokePoint& p : document_.strokes()[i].points) include(p.position);
    for (size_t i : selection_.shapes)
        for (Vec3 p : document_.shapes()[i].outline) include(p), include(p + document_.shapes()[i].extrusion);
    return (low + high) * 0.5f;
}

void Session::startSelecting(Vec2 pixel) {
    grip_ = Grip::Lasso;
    lasso_.assign(1, pixel);
    if (!box_) return;
    if (length(pixel - box_->resize) < kGripPx) grip_ = Grip::Resize;
    else if (length(pixel - box_->rotate) < kGripPx) grip_ = Grip::Rotate;
    else if (pixel.x > box_->low.x && pixel.y > box_->low.y && pixel.x < box_->high.x && pixel.y < box_->high.y)
        grip_ = Grip::Move;
    if (grip_ == Grip::Lasso) return;
    lasso_.clear();
    gripDepth_ = camera_.project(selectionCentre()).z;
    gripPoints_.clear();
    otherPoints_.clear();
    for (size_t i = 0; i < document_.strokes().size(); ++i) {
        auto& list = selection_.hasStroke(i) ? gripPoints_ : otherPoints_;
        for (Vec3 p : snapPoints(document_.strokes()[i])) list.push_back(p);
    }
    if (gripPoints_.size() > kMostCorners) gripPoints_.resize(kMostCorners);
}

void Session::dragSelection(Vec2 pixel) {
    if (grip_ == Grip::Lasso) {
        lasso_ = penPath_;
        return;
    }
    if (!transform_ && length(pixel - penStart_) < kTapPx) return;
    Transform t;
    t.centre = selectionCentre();
    Vec2 centre = flat(camera_.project(t.centre)), from = penStart_ - centre, to = pixel - centre;
    if (grip_ == Grip::Resize) {
        t.scale = std::clamp(length(to) / std::max(length(from), 20.0f), 0.05f, 20.0f);
        if (float even = std::round(t.scale / kScaleStep) * kScaleStep; snap_ && even > 0 && std::abs(t.scale / even - 1) < 0.04f)
            t.scale = even;
    } else if (grip_ == Grip::Rotate) {
        t.axis = snap_ ? nearestAxis(camera_.eye()) : camera_.eye();
        t.angle = -std::atan2(cross(from, to), dot(from, to));
        if (snap_) t.angle = std::round(t.angle / kAngleStep) * kAngleStep;
    } else {
        t.move = camera_.unproject(pixel, gripDepth_) - camera_.unproject(penStart_, gripDepth_);
        if (snap_) {
            // Along an axis if it goes that way on the screen.
            Vec2 moved = pixel - penStart_;
            float best = kFollowSine;
            Vec3 free = t.move;
            for (Vec3 axis : kAxes) {
                Vec2 v = camera_.slope(t.centre, axis);
                if (length(v) < 0.2f * camera_.scaleAt(gripDepth_)) continue;
                float off = std::abs(cross(v, moved)) / (length(v) * length(moved));
                if (off >= best) continue;
                best = off;
                Vec3 grabbed = camera_.unproject(penStart_, gripDepth_);
                t.move = axis * camera_.distanceAlong(grabbed, axis, pixel);
            }
            if (auto g = grid())
                for (Vec3 axis : kAxes) {
                    float along = dot(t.move, axis);
                    t.move = t.move + axis * (std::round(along / g->step) * g->step - along);
                }
            // A corner that comes to another one takes its place.
            float nearest = kMoveReachPx;
            Vec3 wanted = t.move;
            for (Vec3 p : gripPoints_)
                for (Vec3 q : otherPoints_)
                    for (Vec3 move : {wanted, free}) {
                        float d = length(flat(camera_.project(p + move)) - flat(camera_.project(q)));
                        if (d < nearest) nearest = d, t.move = q - p;
                    }
        }
    }
    transform_ = t;
    changed();
}

void Session::finishSelecting() {
    Grip grip = grip_;
    grip_ = Grip::None;
    if (grip != Grip::Lasso) {
        if (transform_) {
            Transform t = *transform_;
            transform_.reset();
            applyToSelection(t);
        } else {
            tapSelect(penStart_);
        }
        return;
    }
    std::vector<Vec2> loop = std::move(lasso_);
    lasso_.clear();
    float size = 0;
    for (Vec2 p : loop) size = std::max(size, length(p - loop[0]));
    if (size < kTapPx) {
        tapSelect(penStart_);
        return;
    }
    Selection found = pickInside(camera_, document_.strokes(), document_.shapes(), loop);
    if (found.empty()) note_ = "Nothing in there. Draw a loop round things, or tap them.";
    selection_.add(found);
    changed();
}

void Session::tapSelect(Vec2 pixel) {
    if (penDown_ || animating_ || mode_ != Mode::Select) return;
    note_ = "";
    Selection found = pickThing(camera_, document_.strokes(), document_.shapes(), pixel);
    if (found.empty()) selection_ = {};
    else if (selection_.contains(found)) selection_.remove(found);
    else selection_.add(found);
    changed();
}

void Session::selectAll() {
    if (penDown_) return;
    selection_ = {};
    for (size_t i = 0; i < document_.strokes().size(); ++i) selection_.strokes.push_back(i);
    for (size_t i = 0; i < document_.shapes().size(); ++i) selection_.shapes.push_back(i);
    changed();
}

void Session::clearSelection() {
    if (penDown_) return;
    selection_ = {};
    changed();
}

void Session::deleteSelection() {
    if (penDown_ || selection_.empty()) return;
    document_.remove(selection_.strokes, selection_.shapes);
    selection_ = {};
    changed();
}

void Session::copySelection() {
    if (penDown_ || selection_.empty()) return;
    Transform t;
    auto g = grid();
    float step = g ? g->step : 60 / camera_.scale();
    t.move = snap_ ? nearestAxis(camera_.right()) * step : (camera_.right() - camera_.up()) * step;
    std::vector<Stroke> strokes;
    std::vector<Shape> shapes;
    Selection copies;
    for (size_t i : selection_.strokes) {
        copies.strokes.push_back(document_.strokes().size() + strokes.size());
        strokes.push_back(t(document_.strokes()[i]));
    }
    for (size_t i : selection_.shapes) {
        copies.shapes.push_back(document_.shapes().size() + shapes.size());
        shapes.push_back(t(document_.shapes()[i]));
    }
    document_.add(std::move(strokes), std::move(shapes));
    selection_ = std::move(copies);
    changed();
}

void Session::applyToSelection(const Transform& t) {
    std::vector<std::pair<size_t, Stroke>> strokes;
    std::vector<std::pair<size_t, Shape>> shapes;
    for (size_t i : selection_.strokes) strokes.push_back({i, t(document_.strokes()[i])});
    for (size_t i : selection_.shapes) shapes.push_back({i, t(document_.shapes()[i])});
    document_.change(std::move(strokes), std::move(shapes));
    changed();
}

void Session::turnSelection() {
    if (penDown_ || selection_.empty()) return;
    Transform t;
    t.centre = selectionCentre();
    t.axis = nearestAxis(camera_.eye());
    t.angle = -kPi / 2;
    applyToSelection(t);
}

void Session::flipSelection() {
    if (penDown_ || selection_.empty()) return;
    Transform t;
    t.centre = selectionCentre();
    t.flip = nearestAxis(camera_.right());
    applyToSelection(t);
}
