#pragma once
#include "core/math.h"

// Turntable camera, orthographic or in perspective. It turns about its target, the world point at the
// middle of the screen, without limit in either direction.
//
// Orthographic is the default because a line extruded along the view direction is then exactly
// edge-on in the view it was drawn in, for every point of the line. World +y is
// up. Screen coordinates are pixels, y down.
//
// Depth is always measured along forward() from the target, in world units. In perspective
// the scale holds at depth zero, and the viewer comes nearer as the scale grows.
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
    void reset();  // keeps the perspective
    bool perspective() const { return perspective_; }
    void setPerspective(bool on) { perspective_ = on; }

    Vec3 right() const { return right_; }
    Vec3 up() const { return up_; }
    Vec3 forward() const { return -eye_; }
    Vec3 eye() const { return eye_; }  // unit vector from the scene towards the viewer

    // Screen position (x, y) and depth (z).
    Vec3 project(Vec3 world) const;
    // Ray through a pixel. Its parameter is the depth, so hits in front of the target have
    // a negative one.
    Ray ray(Vec2 pixel) const;
    Vec3 unproject(Vec2 pixel, float depth) const;
    // Unit vector from a point towards the viewer.
    Vec3 towardsViewer(Vec3 world) const;
    // Whether the point is far enough in front of the viewer to be drawn.
    bool inFront(Vec3 world) const;
    float scaleAt(float depth) const;  // pixels per world unit there
    // How a point moves on the screen, in pixels per world unit, as it sets off along a
    // unit vector.
    Vec2 slope(Vec3 from, Vec3 direction) const;
    // How far it must go to be as near the pixel as it gets on the line that it draws.
    float distanceAlong(Vec3 from, Vec3 direction, Vec2 pixel) const;
    // Depth in a form that is linear over the screen across any plane, for depth buffers.
    float bufferDepth(float depth) const;
    // Of a plane, the buffer depth at pixel (0, 0) and its change per pixel. False if it is
    // seen edge-on.
    bool bufferPlane(Vec3 normal, Vec3 point, float& at, float& dx, float& dy) const;
    // Pixel to view-plane coordinates in world units, relative to the target, y up.
    Vec2 toViewPlane(Vec2 pixel) const;

private:
    float distance() const;  // of the viewer from the target, in perspective
    float divisor(float depth) const;

    int width_, height_;
    float yaw_ = 0, pitch_ = 0, scale_ = 1;
    bool perspective_ = false;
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
