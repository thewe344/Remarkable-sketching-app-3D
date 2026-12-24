#pragma once
#include "core/session.h"
#include "render/canvas.h"

// Keeps a canvas showing a session. Strokes that only grew since the last call are
// extended in place, so the canvas's dirty area stays small while drawing; any
// other change redraws everything.
//
// A draft is for a moving view: one-pixel lines, fewer points, and guides as outlines.
class SceneRenderer {
public:
    void update(const Session& session, Canvas& canvas, bool draft = false);

private:
    void drawGuide(const Session& session, Canvas& canvas);
    void drawDraft(const Session& session, Canvas& canvas);
    void drawNewStrokes(const Session& session, Canvas& canvas);
    void drawNewGuideLine(const Session& session, Canvas& canvas);

    uint64_t revision_ = 0;
    bool draft_ = false;
    // How far drawing has got. Strokes are numbered through the document and on
    // into the live ones; committing a live stroke keeps its number.
    size_t stroke_ = 0, point_ = 0, guidePoint_ = 0;
};
