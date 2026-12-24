#include "core/camera.h"

#include <algorithm>

namespace {
constexpr float kMaxPitch = radians(89.0f);
constexpr float kPreferredPitch = radians(20.0f);

float defaultScale(int w, int h) { return std::min(w, h) * 0.5f; }
}  // namespace

Camera::Camera(int width, int height) : width_(width), height_(height) { reset(); }

void Camera::reset() {
    scale_ = defaultScale(width_, height_);
    setAngles(0, 0);
}

void Camera::setAngles(float yaw, float pitch) {
    yaw_ = std::remainder(yaw, 2 * kPi);
    pitch_ = std::clamp(pitch, -kMaxPitch, kMaxPitch);
    float cy = std::cos(yaw_), sy = std::sin(yaw_);
    float cp = std::cos(pitch_), sp = std::sin(pitch_);
    eye_ = {cp * sy, sp, cp * cy};
    right_ = {cy, 0, -sy};
    up_ = cross(eye_, right_);
}

void Camera::zoom(float factor) {
    float base = defaultScale(width_, height_);
    scale_ = std::clamp(scale_ * factor, base * 0.1f, base * 20.0f);
}

Vec3 Camera::project(Vec3 p) const {
    return {width_ * 0.5f + dot(p, right_) * scale_, height_ * 0.5f - dot(p, up_) * scale_,
            -dot(p, eye_)};
}

Vec2 Camera::toViewPlane(Vec2 px) const {
    return {(px.x - width_ * 0.5f) / scale_, (height_ * 0.5f - px.y) / scale_};
}

Ray Camera::ray(Vec2 px) const {
    Vec2 v = toViewPlane(px);
    return {right_ * v.x + up_ * v.y, forward()};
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
    return best;
}
