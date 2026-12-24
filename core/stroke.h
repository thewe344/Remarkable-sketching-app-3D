#pragma once
#include <vector>

#include "core/brush.h"
#include "core/camera.h"
#include "core/guide.h"
#include "core/shape.h"

struct StrokePoint {
    Vec3 position;
    Vec3 normal;
    float pressure = 0;  // 0..1
};

struct Stroke {
    std::vector<StrokePoint> points;
    Brush brush = Brush::Pen;
    // World units per pixel of the brush's own size, so that ink grows with the picture.
    float size = 0;
};

// Turns pen samples into strokes. The camera and guide must stay unchanged between
// begin() and finish().
//
// Ink lands on the guide, if there is one, and otherwise on the flat sheet: a plane that
// faces the camera, at a given depth (as in Camera::project). A stroke that begins on the sheet
// stays there. One that begins on the guide moves to the sheet only where it misses the
// guide. It breaks wherever the surface under the pen changes or jumps in depth.
//
// Shapes come before both: ink lands on a face that is in front, or that the line runs
// onto. Where the line runs off a shape, it carries on flat at the depth it had.
//
// Pen moves are subdivided to a few pixels so that a stroke follows a curved guide, and
// so that a break is found where it occurs however fast the pen moved.
class StrokeBuilder {
public:
    // The look of the strokes to come, and the shapes in their way.
    void prepare(Brush brush, float size, std::vector<Face> faces);
    // guide may be null.
    void begin(const Camera& camera, const ExtrudedGuide* guide, Vec2 pixel, float pressure,
               float sheetDepth = 0);
    void move(const Camera& camera, const ExtrudedGuide* guide, Vec2 pixel, float pressure);

    // Pieces so far. Every piece has at least one point.
    const std::vector<Stroke>& pieces() const { return pieces_; }

    // Whether all of it is on the flat sheet.
    bool isFlat() const { return sheetOnly_ && !onFace_; }
    // Moves a flat stroke in depth: by `start` at its start, changing evenly along it to
    // `end` at its end. It looks the same from the camera it was drawn with.
    void shiftDepth(const Camera& camera, float start, float end);

    // Takes the result. One-point pieces are kept only when the whole input was a
    // tap; otherwise they are debris from a break.
    std::vector<Stroke> finish();

private:
    void sample(const Camera& camera, const ExtrudedGuide* guide, Vec2 pixel, float pressure);

    std::vector<Stroke> pieces_;
    std::vector<Face> faces_;
    Brush brush_ = Brush::Pen;
    float size_ = 0;
    Vec2 lastPixel_;
    float lastPressure_ = 0;
    float lastDistance_ = 0;
    float sheetDepth_ = 0;
    bool sheetOnly_ = false;
    enum class On { Sheet, Guide, Face } on_ = On::Sheet;  // where the previous sample landed
    bool onFace_ = false;  // any sample so far
    bool moved_ = false;
};
