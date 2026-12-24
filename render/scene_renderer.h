#pragma once
#include <vector>

#include "core/session.h"
#include "render/canvas.h"

// Keeps a canvas showing a session. Strokes that only grew since the last call are
// extended in place, so the canvas's dirty area stays small while drawing; any
// other change redraws everything.
//
// Shapes hide what is behind them, with a depth buffer. A draft, for a moving view, does
// without: one-pixel lines, fewer points, and guides and shapes as outlines.
class SceneRenderer {
public:
    void update(const Session& session, Canvas& canvas, bool draft = false);

    void invalidate() { revision_ = 0; }  // the canvas was used for something else

private:
    void drawMirror(const Session& session, Canvas& canvas);
    void drawShapes(const Session& session, Canvas& canvas);
    void drawContours(const Session& session, Canvas& canvas, const Shape& shape, bool corners);
    void drawGrid(const Session& session, Canvas& canvas);
    void drawSelection(const Session& session, Canvas& canvas);
    void drawEraser(const Session& session, Canvas& canvas);
    void drawSnapMarks(const Session& session, Canvas& canvas);
    void drawGuide(const Session& session, Canvas& canvas);
    void drawDraft(const Session& session, Canvas& canvas);
    void drawNewStrokes(const Session& session, Canvas& canvas);
    void drawNewGuideLine(const Session& session, Canvas& canvas);

    uint64_t revision_ = 0;
    bool draft_ = false;
    // How far drawing has got. Strokes are numbered through the document and on
    // into the live ones; committing a live stroke keeps its number.
    size_t stroke_ = 0, point_ = 0, guidePoint_ = 0, eraserPoint_ = 0, mark_ = 0, lasso_ = 0;
    std::vector<float> depth_;  // of the nearest face at each pixel; empty without shapes
};
