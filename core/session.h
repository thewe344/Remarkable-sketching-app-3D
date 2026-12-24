#pragma once
#include <cstdint>
#include <vector>

#include "core/camera.h"
#include "core/document.h"

// The interaction, independent of platform: feed it pen and view input in pixels,
// call tick() while animating(), and draw it with SceneRenderer.
class Session {
public:
    enum class Mode { Guide, Draw };

    Session(int width, int height) : camera_(width, height) {}

    void penDown(Vec2 pixel, float pressure);
    void penMove(Vec2 pixel, float pressure);
    void penUp();

    // View and edit commands are ignored while the pen is down.
    void orbit(Vec2 deltaPixels);
    void zoom(float factor);
    void resetView();
    void newGuide();     // the next pen line makes a new guide
    void cancelGuide();  // back to drawing on the current guide, if there is one
    void toggleGuideVisible();
    void undo();
    void redo();

    bool animating() const { return animating_; }
    void tick(float seconds);

    Mode mode() const { return mode_; }
    const Camera& camera() const { return camera_; }
    const Document& document() const { return document_; }
    bool guideVisible() const { return guideVisible_; }
    // Input in progress, not yet in the document.
    const std::vector<Stroke>& liveStrokes() const { return builder_.pieces(); }
    const std::vector<Vec2>& liveGuideLine() const { return guideLine_; }

    // Changes whenever the picture changes other than by strokes or the live guide
    // line growing at their end.
    uint64_t revision() const { return revision_; }

private:
    void finishGuide();

    Camera camera_;
    Document document_;
    Mode mode_ = Mode::Guide;
    bool guideVisible_ = true;
    bool penDown_ = false;
    StrokeBuilder builder_;
    std::vector<Vec2> guideLine_;  // pixels

    bool animating_ = false;
    float animationTime_ = 0;
    ViewAngles from_, to_;

    uint64_t revision_ = 1;
};
