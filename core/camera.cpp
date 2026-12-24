#include "core/camera.h"

#include <algorithm>

namespace {
// Of the viewer's distance: nothing nearer than this is drawn.
constexpr float kNearest = 0.08f;
constexpr float kPreferredPitch = radians(20.0f);

float defaultScale(int w, int h) { return std::min(w, h) * 0.5f; }
}  // namespace

Camera::Camera(int width, int height) : width_(width), height_(height) { reset(); }

void Camera::reset() {
    scale_ = defaultScale(width_, height_);
    target_ = {};
    setAngles(0, 0);
}

void Camera::setAngles(float yaw, float pitch) {
    yaw_ = std::remainder(yaw, 2 * kPi);
    pitch_ = std::remainder(pitch, 2 * kPi);
    float cy = std::cos(yaw_), sy = std::sin(yaw_);
    float cp = std::cos(pitch_), sp = std::sin(pitch_);
    eye_ = {cp * sy, sp, cp * cy};
    right_ = {cy, 0, -sy};
    up_ = cross(eye_, right_);
}

void Camera::setScale(float scale) {
    float base = defaultScale(width_, height_);
    scale_ = std::clamp(scale, base * 0.1f, base * 20.0f);
}

void Camera::pan(Vec2 d) { target_ = target_ - right_ * (d.x / scale_) + up_ * (d.y / scale_); }

void Camera::zoomAt(float factor, Vec2 pixel) {
    Vec2 before = toViewPlane(pixel);
    setScale(scale_ * factor);
    Vec2 shift = before - toViewPlane(pixel);
    target_ = target_ + right_ * shift.x + up_ * shift.y;
}

// About the field of view of a normal lens.
float Camera::distance() const { return 1.9f * std::max(width_, height_) / scale_; }

// How many times smaller things at this depth look than at the target. What is at the
// viewer or behind is kept finite.
float Camera::divisor(float depth) const {
    return perspective_ ? std::max(1 + depth / distance(), kNearest) : 1.0f;
}

Vec3 Camera::project(Vec3 world) const {
    Vec3 p = world - target_;
    float depth = -dot(p, eye_), k = scale_ / divisor(depth);
    return {width_ * 0.5f + dot(p, right_) * k, height_ * 0.5f - dot(p, up_) * k, depth};
}

Vec2 Camera::toViewPlane(Vec2 px) const {
    return {(px.x - width_ * 0.5f) / scale_, (height_ * 0.5f - px.y) / scale_};
}

Ray Camera::ray(Vec2 px) const {
    Vec2 v = toViewPlane(px);
    Vec3 across = right_ * v.x + up_ * v.y;
    return {target_ + across, perspective_ ? forward() + across * (1 / distance()) : forward()};
}

Vec3 Camera::unproject(Vec2 pixel, float depth) const {
    Ray r = ray(pixel);
    return r.origin + r.dir * depth;
}

Vec3 Camera::towardsViewer(Vec3 world) const {
    return perspective_ ? normalize(target_ + eye_ * distance() - world) : eye_;
}

bool Camera::inFront(Vec3 world) const {
    return !perspective_ || 1 - dot(world - target_, eye_) / distance() > kNearest;
}

float Camera::scaleAt(float depth) const { return scale_ / divisor(depth); }

Vec2 Camera::slope(Vec3 from, Vec3 direction) const {
    Vec3 p = project(from);
    float k = scaleAt(p.z);
    Vec2 v{dot(direction, right_) * k, -dot(direction, up_) * k};
    if (!perspective_) return v;
    float shrink = -dot(direction, eye_) / (distance() * divisor(p.z));
    return v - (Vec2{p.x, p.y} - Vec2{width_ * 0.5f, height_ * 0.5f}) * shrink;
}

float Camera::distanceAlong(Vec3 from, Vec3 direction, Vec2 pixel) const {
    Vec3 p = project(from);
    Vec2 v = slope(from, direction);
    float len2 = dot(v, v);
    if (!(len2 > 0)) return 0;
    float t = dot(pixel - Vec2{p.x, p.y}, v) / len2;
    if (!perspective_) return t;
    // The picture of an evenly moving point slows down as it goes away.
    float shrink = -dot(direction, eye_) / (distance() * divisor(p.z));
    return t / std::max(1 - shrink * t, 0.05f);
}

float Camera::bufferDepth(float depth) const { return depth / divisor(depth); }

bool Camera::bufferPlane(Vec3 normal, Vec3 point, float& at, float& dx, float& dy) const {
    float nx = dot(normal, right_), ny = dot(normal, up_), nz = -dot(normal, eye_);
    Vec2 corner = toViewPlane({0, 0});
    if (!perspective_) {
        if (std::abs(nz) < 0.01f) return false;
        at = (dot(normal, point - target_) - nx * corner.x - ny * corner.y) / nz;
        dx = -nx / nz / scale_;
        dy = ny / nz / scale_;
        return true;
    }
    float d = distance(), away = dot(normal, point - target_ - eye_ * d);
    if (std::abs(away) < 0.002f * d) return false;
    float k = d / away;
    at = d - k * (nz * d + nx * corner.x + ny * corner.y);
    dx = -k * nx / scale_;
    dy = k * ny / scale_;
    return true;
}

ViewAngles viewRevealing(const Camera& camera, Vec2 lineDir, float angle) {
    Vec3 axis = normalize(camera.right() * lineDir.x + camera.up() * lineDir.y);
    Vec3 side = cross(axis, camera.eye());
    ViewAngles best;
    float bestCost = 1e9f;
    for (float sign : {1.0f, -1.0f}) {
        Vec3 eye = camera.eye() * std::cos(angle) + side * (sign * std::sin(angle));
        ViewAngles v{std::atan2(eye.x, eye.z), std::asin(std::clamp(eye.y, -1.0f, 1.0f))};
        float yawChange = std::remainder(v.yaw - camera.yaw(), 2 * kPi);
        // The small signed term makes ties (a vertical line) always turn the same way.
        float cost = std::abs(v.pitch - kPreferredPitch) + 0.1f * std::abs(yawChange) -
                     0.001f * yawChange;
        if (cost < bestCost) {
            bestCost = cost;
            best = v;
        }
    }
    // Past a pole the picture is upside down; stay that way rather than spin round.
    if (std::cos(camera.pitch()) < 0) best = {best.yaw + kPi, kPi - best.pitch};
    return best;
}
