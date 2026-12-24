#pragma once
#include "core/math.h"

// Orthographic turntable camera. It turns about its target, the world point at the
// middle of the screen, without limit in either direction.
//
// Orthographic because a line extruded along the view direction is then exactly
// edge-on in the view it was drawn in, for every point of the line. World +y is
// up. Screen coordinates are pixels, y down.
class Camera {
public:
    Camera(int width, int height);

    int width() const { return width_; }
    int height() const { return height_; }
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    float scale() const { return scale_; }  // pixels per world unit

    Vec3 target() const { return target_; }

    void setAngles(float yaw, float pitch);  // radians
    void setScale(float scale);              // clamped to a usable range
    void setTarget(Vec3 target) { target_ = target; }
    void pan(Vec2 deltaPixels);              // moves the picture by this much
    void zoomAt(float factor, Vec2 pixel);   // keeps what is under the pixel in place
    void reset();

    Vec3 right() const { return right_; }
    Vec3 up() const { return up_; }
    Vec3 forward() const { return -eye_; }
    Vec3 eye() const { return eye_; }  // unit vector from the scene towards the viewer

    // Screen position (x, y) and depth along forward() (z), in world units.
    Vec3 project(Vec3 world) const;
    // Ray through a pixel. It starts on the plane through the target that faces
    // the camera, so hits in front of that plane have a negative parameter.
    Ray ray(Vec2 pixel) const;
    // Pixel to view-plane coordinates in world units, relative to the target, y up.
    Vec2 toViewPlane(Vec2 pixel) const;

private:
    int width_, height_;
    float yaw_ = 0, pitch_ = 0, scale_ = 1;
    Vec3 right_, up_, eye_, target_;
};

struct ViewAngles {
    float yaw = 0, pitch = 0;
};

// The view reached by turning `angle` radians about the on-screen direction
// `lineDir` (y up). A guide drawn along lineDir is seen at that angle afterwards,
// whatever the line's orientation. Of the two possible turns, picks the one that
// keeps the camera nearer a slightly raised view.
ViewAngles viewRevealing(const Camera& camera, Vec2 lineDir, float angle);
