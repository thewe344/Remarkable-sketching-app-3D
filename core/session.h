#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "core/camera.h"
#include "core/document.h"
#include "core/eraser.h"
#include "core/selection.h"

// The interaction, independent of platform: feed it pen and view input in pixels,
// call tick() while animating(), and draw it with SceneRenderer.
class Session {
public:
    // Guide: the next pen line makes a new guide. Draw: ink. Erase: rubs ink out, or a tap
    // removes a shape. Fill: a tap fills a closed line or sets a shape's grey, and a line
    // fills what it goes round. Extrude: pulls a line out into a solid or a wall. Select: a
    // tap or a loop picks things, which can then be dragged about, turned and resized.
    enum class Mode { Guide, Draw, Erase, Fill, Extrude, Select };

    struct Look {
        bool perspective = false, depthCue = true, light = true, grid = false;
    };

    Session(int width, int height) : camera_(width, height) {}

    // `eraser` erases whatever the mode, for a pen with an eraser at its other end.
    void penDown(Vec2 pixel, float pressure, bool eraser = false);
    void penMove(Vec2 pixel, float pressure);
    void penUp();
    // Replaces the line being drawn by the exact figure it resembles, if any. The rest of
    // the pen's movement is then ignored.
    bool correct();

    // Replaces the sketch and the view.
    void open(Document document, const Camera& camera);

    // View and edit commands are ignored while the pen is down.
    void orbit(Vec2 deltaPixels);
    void pan(Vec2 deltaPixels);
    void zoomAt(float factor, Vec2 pixel);
    void resetView();
    void fitView();  // brings the whole sketch, or the selection, onto the screen
    // Squares up a view that is within a few degrees of a front, side, top or back view.
    void snapView();
    // To the side of the sketch that lies in this direction on the screen (x right, y up).
    // Always ends upright, looking along an axis.
    void turn(int x, int y);
    // Looks at the sketch from a direction, and brings all of it onto the screen if it
    // would not be.
    void lookFrom(Vec3 eye);
    void newGuide();     // the next pen line makes a new guide
    void cancelGuide();  // back to drawing
    void setMode(Mode mode);
    void setBrush(Brush brush) { brush_ = brush; }
    void setBrushSize(int size) { brushSizes_[int(brush_)] = size; }  // of this brush; index into kBrushSizes
    void setEraserSize(int size) { eraserSize_ = size; }  // index into kEraserRadii
    void toggleEraseWhole() { eraseWhole_ = !eraseWhole_; }  // takes away every line it touches
    void setTone(int tone) { tone_ = tone; }
    void toggleMirror();      // new ink and shapes appear on both sides of x = 0
    // Perspective: far things look smaller. Depth cue: ink fades with distance. Light:
    // shapes are shaded. Grid: dots to draw on, on the floor, or facing a straight view.
    void setLook(Look look);
    void toggleSnap();        // straight ink is made exact and attaches to other ink
    void toggleGuideVisible();  // a hidden guide takes no ink
    void undo();
    void redo();

    // What the Select mode has picked, and what can be done with it.
    const Selection& selection() const { return selection_; }
    void tapSelect(Vec2 pixel);  // adds or removes what is there
    void selectAll();
    void clearSelection();
    void deleteSelection();
    void copySelection();     // selects the copy, a little to the side
    void turnSelection();     // a quarter, in the plane that faces the viewer most
    void flipSelection();     // left to right
    // The selection's frame on the screen, with the places of its handles.
    struct Box {
        Vec2 low, high, resize, rotate;
    };
    const std::optional<Box>& selectionBox() const { return box_; }
    // The change being made by dragging, not yet in the document.
    const std::optional<Transform>& liveTransform() const { return transform_; }
    const std::vector<Vec2>& lasso() const { return lasso_; }

    bool animating() const { return animating_; }
    void tick(float seconds);

    Mode mode() const { return mode_; }
    Brush brush() const { return brush_; }
    int brushSize() const { return brushSizes_[int(brush_)]; }
    int brushSize(Brush brush) const { return brushSizes_[int(brush)]; }
    int eraserSize() const { return eraserSize_; }
    float eraserRadius() const { return kEraserRadii[penEraser_ && mode_ != Mode::Erase ? 1 : eraserSize_]; }
    bool eraseWhole() const { return eraseWhole_; }
    int tone() const { return tone_; }
    bool mirror() const { return mirror_; }
    const Look& look() const { return look_; }
    // The grid, on the floor that the sketch stands on: its plane as a face, and the distance between its dots. Nothing if it is off.
    struct Grid {
        Vec3 centre, right, down;
        float step;
        static constexpr int kHalf = 20;  // steps from the centre to each side
    };
    std::optional<Grid> grid() const;
    bool snap() const { return snap_; }
    // Why the last pen action did nothing, or empty.
    const char* note() const { return note_; }
    const Camera& camera() const { return camera_; }
    const Document& document() const { return document_; }
    bool guideVisible() const { return guideVisible_; }
    bool penIsDown() const { return penDown_; }
    // Input in progress, not yet in the document.
    const std::vector<Stroke>& liveStrokes() const { return builder_.pieces(); }
    const std::vector<Vec2>& liveGuideLine() const { return guideLine_; }
    const std::vector<Vec2>& eraserPath() const { return eraserPath_; }
    // Corners that the line in progress has come near.
    const std::vector<Vec3>& snapMarks() const { return marks_; }
    const std::optional<Shape>& livePull() const { return pull_; }

    // Depths of the nearest and farthest thing in the sketch, as of the last revision.
    float nearDepth() const { return near_; }
    float farDepth() const { return far_; }

    // Changes whenever the picture changes other than by strokes or the live guide
    // line growing at their end.
    uint64_t revision() const { return revision_; }

private:
    void finishGuide();
    void joinInk();
    bool snapInk();
    void markSnap(Vec2 pixel);
    void updateSnapPoints();
    void animateTo(ViewAngles to, Vec3 target, float scale);
    void startLine(const std::vector<Vec2>& path);
    void changed();  // the picture must be drawn anew
    void fill();
    void startPull(Vec2 pixel);
    void finishPull();
    void updateBox();
    void startSelecting(Vec2 pixel);
    void dragSelection(Vec2 pixel);
    void finishSelecting();
    void applyToSelection(const Transform& transform);
    Vec3 selectionCentre() const;
    Camera fitted(Camera camera, bool selectionOnly) const;
    void addWithMirror(std::vector<Stroke> strokes, std::vector<Shape> shapes);
    const ExtrudedGuide* activeGuide() const;

    Camera camera_;
    Document document_;
    Mode mode_ = Mode::Draw;
    Mode action_ = Mode::Draw;  // of the pen line in progress
    Brush brush_ = Brush::Pen;
    int brushSizes_[kBrushes] = {1, 1, 1, 1, 1, 1};
    int tone_ = 0, eraserSize_ = 1;
    bool eraseWhole_ = false, penEraser_ = false;
    bool mirror_ = false, snap_ = true;
    Look look_;
    const char* note_ = "";
    float near_ = 0, far_ = 0;
    float floor_ = 0;  // the lowest height in the sketch
    bool guideVisible_ = true;
    bool penDown_ = false;
    StrokeBuilder builder_;
    Vec2 penStart_, penLast_;
    std::optional<float> startDepth_;  // of the ink that the pen line began on
    float sheetDepth_ = 0;             // of that ink, or of the face under it
    std::vector<Vec2> guideLine_;  // pixels
    std::vector<Vec2> penPath_, eraserPath_;
    float pressure_ = 0;
    bool corrected_ = false;
    std::vector<Face> faces_;  // while the pen is down
    std::optional<Face> wall_;  // the closed line that the pen started inside
    std::vector<Vec3> snapPoints_, marks_;
    uint64_t snapPointsOf_ = ~uint64_t{0};  // the document's change count they are for
    std::optional<Shape> pull_;
    Stroke pullInk_;     // looks of the ink it was pulled from
    Vec3 pullDirection_, pullFrom_;

    Selection selection_;
    std::optional<Box> box_;
    std::optional<Transform> transform_;
    std::vector<Vec2> lasso_;
    enum class Grip { None, Lasso, Move, Resize, Rotate } grip_ = Grip::None;
    float gripDepth_ = 0;
    std::vector<Vec3> gripPoints_, otherPoints_;  // corners in and outside the selection

    bool animating_ = false;
    float animationTime_ = 0;
    ViewAngles from_, to_;
    Vec3 fromTarget_, toTarget_;
    float fromScale_ = 1, toScale_ = 1;

    uint64_t revision_ = 1;
};
