#include "core/gesture.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kMoveThresholdPx = 14;
constexpr float kZoomThreshold = 0.08f;  // relative change of spread before zooming
constexpr int64_t kTapTime = 400000;
constexpr int64_t kRestTime = 400000;
constexpr int64_t kLostTime = 1500000;
}  // namespace

Vec2 TouchGesture::centre() const {
    Vec2 sum;
    for (const Finger& f : fingers_) sum = sum + f.position;
    return sum * (1.0f / fingers_.size());
}

float TouchGesture::spread() const {
    return std::max(length(fingers_[0].position - fingers_[1].position), 1.0f);
}

void TouchGesture::touch(int id, Vec2 pixel, int64_t now, bool allowed) {
    // Releases can get lost on the way, and a finger must not stay down for ever. If it
    // was only resting, it counts as put down again, which does no harm.
    fingers_.erase(std::remove_if(fingers_.begin(), fingers_.end(),
                                  [&](const Finger& f) { return now - f.seen > kLostTime; }),
                   fingers_.end());
    if (fingers_.empty()) {
        cancel();
        started_ = now;
    }
    if (!allowed) ignored_ = true;
    lastTouch_ = now;

    auto finger = std::find_if(fingers_.begin(), fingers_.end(),
                               [&](const Finger& f) { return f.id == id; });
    if (finger == fingers_.end()) {
        fingers_.push_back({id, pixel, pixel, now});
        mostFingers_ = std::max(mostFingers_, fingers_.size());
        zooming_ = false;
        if (fingers_.size() == 2) startSpread_ = spread();
        return;
    }
    finger->seen = now;
    if (ignored_ || (!moved_ && length(pixel - finger->start) < kMoveThresholdPx)) return;

    Vec2 oldCentre = centre();
    float oldSpread = fingers_.size() == 2 ? spread() : 0;
    finger->position = pixel;
    if (!moved_) {
        moved_ = true;  // starts from here, without a jump over the threshold
        return;
    }
    if (fingers_.size() == 1 && mostFingers_ == 1) {
        session_.orbit(centre() - oldCentre);
    } else if (fingers_.size() == 2 && mostFingers_ == 2) {
        session_.pan(centre() - oldCentre);
        if (std::abs(spread() / startSpread_ - 1) > kZoomThreshold) zooming_ = true;
        if (zooming_) session_.zoomAt(spread() / oldSpread, centre());
    }
}

std::optional<Vec2> TouchGesture::release(int id, int64_t now) {
    auto finger = std::find_if(fingers_.begin(), fingers_.end(),
                               [&](const Finger& f) { return f.id == id; });
    if (finger == fingers_.end()) return std::nullopt;
    Vec2 at = finger->position;
    fingers_.erase(finger);
    if (!fingers_.empty()) return std::nullopt;
    bool tap = !moved_ && !ignored_ && now - started_ < kTapTime;
    size_t count = mostFingers_;
    if (moved_ && !ignored_ && count == 1) session_.snapView();
    cancel();
    if (tap && count == 2) session_.undo();
    if (tap && count == 3) session_.redo();
    if (tap && count == 1) return at;
    return std::nullopt;
}

void TouchGesture::cancel() {
    fingers_.clear();
    mostFingers_ = 0;
    moved_ = ignored_ = zooming_ = false;
}

bool TouchGesture::moving(int64_t now) const {
    return !fingers_.empty() && moved_ && !ignored_ && mostFingers_ <= 2 && now < restsAt();
}

int64_t TouchGesture::restsAt() const { return lastTouch_ + kRestTime; }
