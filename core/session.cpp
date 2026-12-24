#include "core/session.h"

#include <algorithm>
#include <utility>

namespace {
constexpr float kRevealAngle = radians(35.0f);
constexpr float kAnimationSeconds = 0.35f;
constexpr float kOrbitRadiansPerWidth = kPi;
constexpr float kMinGuidePx = 24.0f;
constexpr float kGuideTolerancePx = 0.75f;
}  // namespace

void Session::open(Document document, const Camera& camera) {
    document_ = std::move(document);
    camera_ = camera;
    mode_ = Mode::Draw;
    guideVisible_ = true;
    penDown_ = animating_ = false;
    builder_ = {};
    guideLine_.clear();
    ++revision_;
}

const ExtrudedGuide* Session::activeGuide() const {
    return guideVisible_ && document_.guide() ? &*document_.guide() : nullptr;
}

void Session::penDown(Vec2 pixel, float pressure) {
    // A stroke begun mid-turn would land somewhere the user has not seen yet.
    if (penDown_ || animating_) return;
    penDown_ = true;
    if (mode_ == Mode::Guide)
        guideLine_.assign(1, pixel);
    else
        builder_.begin(camera_, activeGuide(), pixel, pressure);
}

void Session::penMove(Vec2 pixel, float pressure) {
    if (!penDown_) return;
    if (mode_ == Mode::Draw)
        builder_.move(camera_, activeGuide(), pixel, pressure);
    else if (length(pixel - guideLine_.back()) >= 1.0f)
        guideLine_.push_back(pixel);
}

void Session::penUp() {
    if (!penDown_) return;
    penDown_ = false;
    if (mode_ == Mode::Guide) {
        finishGuide();
        return;
    }
    size_t pieces = builder_.pieces().size();
    std::vector<Stroke> strokes = builder_.finish();
    if (strokes.size() != pieces) ++revision_;  // erase the dropped pieces
    document_.addStrokes(std::move(strokes));
}

void Session::finishGuide() {
    std::vector<Vec2> line = std::exchange(guideLine_, {});
    ++revision_;
    float total = 0;
    for (size_t i = 0; i + 1 < line.size(); ++i) total += length(line[i + 1] - line[i]);
    if (total < kMinGuidePx) return;

    ExtrudedGuide guide;
    for (Vec2 p : simplifyPolyline(line, kGuideTolerancePx))
        guide.profile.push_back(camera_.toViewPlane(p));
    guide.u = camera_.right();
    guide.v = camera_.up();
    guide.axis = camera_.forward();
    guide.origin = camera_.target();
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
    ++revision_;
}

void Session::orbit(Vec2 delta) {
    if (penDown_) return;
    animating_ = false;
    float k = kOrbitRadiansPerWidth / camera_.width();
    // Upside down, turning about the vertical axis looks reversed.
    float side = std::cos(camera_.pitch()) < 0 ? -1.0f : 1.0f;
    camera_.setAngles(camera_.yaw() - side * delta.x * k, camera_.pitch() + delta.y * k);
    ++revision_;
}

void Session::pan(Vec2 delta) {
    if (penDown_) return;
    camera_.pan(delta);
    ++revision_;
}

void Session::zoomAt(float factor, Vec2 pixel) {
    if (penDown_) return;
    camera_.zoomAt(factor, pixel);
    ++revision_;
}

void Session::resetView() {
    if (penDown_) return;
    animating_ = false;
    camera_.reset();
    ++revision_;
}

void Session::newGuide() {
    if (penDown_) return;
    mode_ = Mode::Guide;
    ++revision_;
}

void Session::cancelGuide() {
    if (penDown_) return;
    mode_ = Mode::Draw;
    ++revision_;
}

void Session::toggleGuideVisible() {
    if (penDown_) return;
    guideVisible_ = !guideVisible_;
    ++revision_;
}

void Session::undo() {
    if (penDown_ || !document_.undo()) return;
    ++revision_;
}

void Session::redo() {
    if (penDown_ || !document_.redo()) return;
    ++revision_;
}
